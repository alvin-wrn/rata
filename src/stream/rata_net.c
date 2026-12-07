#define SECURITY_WIN32
#include "stream/rata_net.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <security.h>
#include <schannel.h>
#include <sspi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* TCP with optional TLS through Schannel (the TLS stack of Windows): the certificate chain
   and the host name are validated by Windows (SCH_CRED_AUTO_CRED_VALIDATION), SNI carries
   the host name. One thread uses a connection at a time. */

#define NET_IN_CAP  (64 * 1024)   /* encrypted bytes waiting to be decrypted */
#define NET_OUT_CAP (64 * 1024)   /* decrypted bytes not yet returned */

struct RataNet {
    SOCKET     sock;
    volatile long* abort;
    bool       tls;
    bool       closed;
    uint64_t   sent;
    /* TLS */
    CredHandle cred;
    CtxtHandle ctx;
    bool       have_cred, have_ctx;
    SecPkgContext_StreamSizes sizes;
    BYTE*      in;  size_t in_len;
    BYTE*      out; size_t out_pos, out_len;
    BYTE*      enc;                  /* header + message + trailer for EncryptMessage */
};

static volatile LONG g_wsa = 0;

static bool wsa_init(void) {
    if (InterlockedCompareExchange(&g_wsa, 1, 0) == 0) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) != 0) { InterlockedExchange(&g_wsa, 0); return false; }
        InterlockedExchange(&g_wsa, 2);
    }
    while (g_wsa == 1) Sleep(0);
    return g_wsa == 2;
}

/* Waits until the socket is readable (or writable) in 100 ms slices, so an abort is seen
   quickly; 1 ready, 0 timeout, -1 error, -2 aborted (the connection itself is still fine,
   so a last message such as an unpublish can still be sent) */
static int sock_wait_ex(SOCKET s, bool write, int timeout_ms, volatile long* abort) {
    ULONGLONG end = timeout_ms >= 0 ? GetTickCount64() + (ULONGLONG)timeout_ms : 0;
    for (;;) {
        if (abort && *abort) return -2;
        int slice = 100;
        if (timeout_ms >= 0) {
            ULONGLONG now = GetTickCount64();
            if (now >= end) slice = 0;
            else if (end - now < 100) slice = (int)(end - now);
        }
        fd_set fs, es;
        FD_ZERO(&fs); FD_SET(s, &fs);
        FD_ZERO(&es); FD_SET(s, &es);
        struct timeval tv = { 0, slice * 1000 };
        int r = select(0, write ? NULL : &fs, write ? &fs : NULL, &es, &tv);
        if (r < 0) return -1;
        if (r > 0) return FD_ISSET(s, &es) ? -1 : 1;
        if (timeout_ms >= 0 && slice == 0) return 0;
        if (timeout_ms >= 0 && GetTickCount64() >= end) return 0;
    }
}
#define sock_wait(n, write, ms) sock_wait_ex((n)->sock, write, ms, (n)->abort)

static bool raw_send(RataNet* n, const void* data, size_t len) {
    const char* p = (const char*)data;
    while (len > 0) {
        int chunk = len > 1 << 20 ? 1 << 20 : (int)len;
        int r = send(n->sock, p, chunk, 0);
        if (r == SOCKET_ERROR) {
            /* a link that takes no data for 10 s is treated as lost */
            if (WSAGetLastError() == WSAEWOULDBLOCK) {
                int w = sock_wait(n, true, 10000);
                if (w == -2) return false;
                if (w <= 0) { n->closed = true; return false; }
                continue;
            }
            n->closed = true;
            return false;
        }
        p += r;
        len -= (size_t)r;
    }
    return true;
}

/* >0 bytes, 0 timeout, -1 closed */
static int raw_recv(RataNet* n, void* buf, size_t cap, int timeout_ms) {
    int w = sock_wait(n, false, timeout_ms);
    if (w == 0) return 0;
    if (w == -2) return -1;
    if (w < 0) { n->closed = true; return -1; }
    int r = recv(n->sock, (char*)buf, (int)(cap > 1 << 20 ? 1 << 20 : cap), 0);
    if (r <= 0) {
        if (r < 0 && WSAGetLastError() == WSAEWOULDBLOCK) return 0;
        n->closed = true;
        return -1;
    }
    return r;
}

static void set_err(char* err, size_t cap, const char* fmt, unsigned long code) {
    if (err && cap) snprintf(err, cap, fmt, code);
}
static void set_msg(char* err, size_t cap, const char* msg) {
    if (err && cap) snprintf(err, cap, "%s", msg);
}

/* ---- TLS handshake -------------------------------------------------------------------- */
static bool tls_handshake(RataNet* n, const char* host, int timeout_ms, char* err, size_t err_cap) {
    SCHANNEL_CRED sc;
    memset(&sc, 0, sizeof(sc));
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.dwFlags   = SCH_CRED_AUTO_CRED_VALIDATION | SCH_USE_STRONG_CRYPTO | SCH_CRED_NO_DEFAULT_CREDS;
    TimeStamp ts;
    SECURITY_STATUS ss = AcquireCredentialsHandleW(NULL, (SEC_WCHAR*)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &sc,
                                                   NULL, NULL, &n->cred, &ts);
    if (ss != SEC_E_OK) { set_err(err, err_cap, "TLS is not available (0x%08lX)", (unsigned long)ss); return false; }
    n->have_cred = true;

    wchar_t whost[256];
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 256);
    const DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                      ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_EXTENDED_ERROR;
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)(timeout_ms > 0 ? timeout_ms : 15000);
    bool first = true;
    n->in_len = 0;
    for (;;) {
        SecBuffer ib[2], ob[1];
        SecBufferDesc ibd = { SECBUFFER_VERSION, 2, ib }, obd = { SECBUFFER_VERSION, 1, ob };
        ib[0].BufferType = SECBUFFER_TOKEN; ib[0].pvBuffer = n->in; ib[0].cbBuffer = (unsigned long)n->in_len;
        ib[1].BufferType = SECBUFFER_EMPTY; ib[1].pvBuffer = NULL;  ib[1].cbBuffer = 0;
        ob[0].BufferType = SECBUFFER_TOKEN; ob[0].pvBuffer = NULL;  ob[0].cbBuffer = 0;
        DWORD attrs = 0;
        ss = InitializeSecurityContextW(&n->cred, first ? NULL : &n->ctx, first ? whost : NULL, req, 0, 0,
                                        first ? NULL : &ibd, 0, first ? &n->ctx : NULL, &obd, &attrs, &ts);
        if (first) { n->have_ctx = (ss == SEC_E_OK || ss == SEC_I_CONTINUE_NEEDED || ss == SEC_I_INCOMPLETE_CREDENTIALS); first = false; }
        if (ob[0].pvBuffer && ob[0].cbBuffer) {
            bool ok = raw_send(n, ob[0].pvBuffer, ob[0].cbBuffer);
            FreeContextBuffer(ob[0].pvBuffer);
            if (!ok) { set_msg(err, err_cap, "The server closed the connection during TLS"); return false; }
        }
        if (ss == SEC_E_INCOMPLETE_MESSAGE) {
            /* need more bytes: keep what we have */
        } else if (ss == SEC_E_OK || ss == SEC_I_CONTINUE_NEEDED) {
            if (ib[1].BufferType == SECBUFFER_EXTRA && ib[1].cbBuffer > 0) {
                memmove(n->in, n->in + (n->in_len - ib[1].cbBuffer), ib[1].cbBuffer);
                n->in_len = ib[1].cbBuffer;
            } else {
                n->in_len = 0;
            }
            if (ss == SEC_E_OK) break;
        } else if (ss == SEC_I_INCOMPLETE_CREDENTIALS) {
            set_msg(err, err_cap, "The server asks for a client certificate");
            return false;
        } else {
            if (ss == (SECURITY_STATUS)SEC_E_UNTRUSTED_ROOT || ss == (SECURITY_STATUS)SEC_E_CERT_EXPIRED ||
                ss == (SECURITY_STATUS)SEC_E_WRONG_PRINCIPAL || ss == (SECURITY_STATUS)CERT_E_CN_NO_MATCH)
                set_err(err, err_cap, "The server certificate is not valid (0x%08lX)", (unsigned long)ss);
            else
                set_err(err, err_cap, "TLS handshake failed (0x%08lX)", (unsigned long)ss);
            return false;
        }
        /* read more */
        if (ss == SEC_E_INCOMPLETE_MESSAGE || ss == SEC_I_CONTINUE_NEEDED) {
            if (n->in_len >= NET_IN_CAP) { set_msg(err, err_cap, "TLS handshake too large"); return false; }
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) { set_msg(err, err_cap, "The server did not answer the TLS handshake"); return false; }
            int r = raw_recv(n, n->in + n->in_len, NET_IN_CAP - n->in_len, (int)(deadline - now));
            if (r <= 0) { set_msg(err, err_cap, r == 0 ? "The server did not answer the TLS handshake" : "The server closed the connection during TLS"); return false; }
            n->in_len += (size_t)r;
        }
    }
    ss = QueryContextAttributesW(&n->ctx, SECPKG_ATTR_STREAM_SIZES, &n->sizes);
    if (ss != SEC_E_OK) { set_err(err, err_cap, "TLS setup failed (0x%08lX)", (unsigned long)ss); return false; }
    n->enc = (BYTE*)malloc(n->sizes.cbHeader + n->sizes.cbMaximumMessage + n->sizes.cbTrailer);
    return n->enc != NULL;
}

/* ---- Name lookup ---------------------------------------------------------------------- */
typedef INT (WSAAPI *AddrCancelFn)(LPHANDLE);
typedef INT (WSAAPI *AddrResultFn)(LPOVERLAPPED);

/* Finds the addresses of a host; gives up on the timeout or as soon as *abort is set (a plain
   lookup can block for many seconds without a network). The caller frees *res. */
static int lookup(const char* host, uint16_t port, int timeout_ms, volatile long* abort, ADDRINFOEXW** res) {
    wchar_t wh[256], wp[8];
    *res = NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, host, -1, wh, 256)) return WSAHOST_NOT_FOUND;
    swprintf(wp, 8, L"%u", (unsigned)port);
    HMODULE m = GetModuleHandleW(L"ws2_32.dll");
    FARPROC fp = m ? GetProcAddress(m, "GetAddrInfoExCancel") : NULL;
    AddrCancelFn cancel = NULL;
    if (fp) memcpy(&cancel, &fp, sizeof(cancel));
    fp = m ? GetProcAddress(m, "GetAddrInfoExOverlappedResult") : NULL;
    AddrResultFn result = NULL;
    if (fp) memcpy(&result, &fp, sizeof(result));
    ADDRINFOEXW hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return WSA_NOT_ENOUGH_MEMORY;
    HANDLE op = NULL;
    int r = GetAddrInfoExW(wh, wp, NS_DNS, NULL, &hints, res, NULL, &ov, NULL, &op);
    if (r == WSA_IO_PENDING) {
        ULONGLONG t0 = GetTickCount64();
        bool gave_up = false;
        while (WaitForSingleObject(ov.hEvent, 50) == WAIT_TIMEOUT) {
            if (!gave_up && cancel && ((abort && *abort) || GetTickCount64() - t0 > (ULONGLONG)timeout_ms)) {
                cancel(&op);        /* completes the lookup: the event is still waited for */
                gave_up = true;
            }
        }
        r = result ? result(&ov) : NO_ERROR;
        if (r == NO_ERROR && !*res) r = WSAHOST_NOT_FOUND;
    }
    CloseHandle(ov.hEvent);
    return r;
}

/* ---- Public --------------------------------------------------------------------------- */
RataNet* rata_net_connect(const char* host, uint16_t port, bool tls, int timeout_ms, volatile long* abort,
                          char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!host || !host[0] || !wsa_init()) { set_msg(err, err_cap, "Network is not available"); return NULL; }
    RataNet* n = (RataNet*)calloc(1, sizeof(RataNet));
    if (!n) return NULL;
    n->sock  = INVALID_SOCKET;
    n->tls   = tls;
    n->abort = abort;
    if (tls) {
        n->in  = (BYTE*)malloc(NET_IN_CAP);
        n->out = (BYTE*)malloc(NET_OUT_CAP);
        if (!n->in || !n->out) { rata_net_close(n); return NULL; }
    }

    ADDRINFOEXW* res = NULL;
    int gr = lookup(host, port, timeout_ms, abort, &res);
    if (gr != 0 || !res) { set_err(err, err_cap, "Cannot find the server (error %lu)", (unsigned long)gr); rata_net_close(n); return NULL; }

    unsigned long last = 0;
    for (ADDRINFOEXW* a = res; a && n->sock == INVALID_SOCKET && !(abort && *abort); a = a->ai_next) {
        SOCKET s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        int cr = connect(s, a->ai_addr, (int)a->ai_addrlen);
        bool ok = (cr == 0);
        if (!ok && WSAGetLastError() == WSAEWOULDBLOCK) {
            if (sock_wait_ex(s, true, timeout_ms, abort) > 0) ok = true;
            else {
                int so = 0, sl = sizeof(so);
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&so, &sl);
                last = so ? (unsigned long)so : WSAETIMEDOUT;
            }
        } else if (!ok) {
            last = (unsigned long)WSAGetLastError();
        }
        if (!ok) { closesocket(s); continue; }
        /* stays non-blocking: every wait goes through sock_wait (timeouts, abort) */
        BOOL nd = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof(nd));
        int sb = 1 << 20;            /* until the bitrate is known: rata_net_send_buffer */
        setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&sb, sizeof(sb));
        n->sock = s;
    }
    FreeAddrInfoExW(res);
    if (n->sock == INVALID_SOCKET) {
        if (last == WSAETIMEDOUT) set_msg(err, err_cap, "The server did not answer (timeout)");
        else                      set_err(err, err_cap, "Cannot connect to the server (error %lu)", last);
        rata_net_close(n);
        return NULL;
    }
    if (tls && !tls_handshake(n, host, timeout_ms, err, err_cap)) {
        rata_net_close(n);
        return NULL;
    }
    return n;
}

void rata_net_send_buffer(RataNet* n, uint32_t bytes) {
    int sb = (int)bytes;
    if (n && n->sock != INVALID_SOCKET) setsockopt(n->sock, SOL_SOCKET, SO_SNDBUF, (const char*)&sb, sizeof(sb));
}

bool rata_net_send(RataNet* n, const void* data, size_t len) {
    if (!n || n->closed) return false;
    if (!n->tls) {
        if (!raw_send(n, data, len)) return false;
        n->sent += len;
        return true;
    }
    const BYTE* p = (const BYTE*)data;
    while (len > 0) {
        size_t chunk = len > n->sizes.cbMaximumMessage ? n->sizes.cbMaximumMessage : len;
        BYTE* msg = n->enc + n->sizes.cbHeader;
        memcpy(msg, p, chunk);
        SecBuffer b[4];
        b[0].BufferType = SECBUFFER_STREAM_HEADER;  b[0].pvBuffer = n->enc;      b[0].cbBuffer = n->sizes.cbHeader;
        b[1].BufferType = SECBUFFER_DATA;           b[1].pvBuffer = msg;         b[1].cbBuffer = (unsigned long)chunk;
        b[2].BufferType = SECBUFFER_STREAM_TRAILER; b[2].pvBuffer = msg + chunk; b[2].cbBuffer = n->sizes.cbTrailer;
        b[3].BufferType = SECBUFFER_EMPTY;          b[3].pvBuffer = NULL;        b[3].cbBuffer = 0;
        SecBufferDesc bd = { SECBUFFER_VERSION, 4, b };
        if (EncryptMessage(&n->ctx, 0, &bd, 0) != SEC_E_OK) { n->closed = true; return false; }
        if (!raw_send(n, n->enc, b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer)) return false;
        n->sent += chunk;
        p += chunk;
        len -= chunk;
    }
    return true;
}

/* Decrypts what is buffered into n->out; true when plaintext is available */
static int tls_fill(RataNet* n, int timeout_ms) {
    ULONGLONG deadline = timeout_ms >= 0 ? GetTickCount64() + (ULONGLONG)timeout_ms : 0;
    for (;;) {
        if (n->in_len > 0) {
            SecBuffer b[4];
            b[0].BufferType = SECBUFFER_DATA;  b[0].pvBuffer = n->in; b[0].cbBuffer = (unsigned long)n->in_len;
            b[1].BufferType = SECBUFFER_EMPTY; b[2].BufferType = SECBUFFER_EMPTY; b[3].BufferType = SECBUFFER_EMPTY;
            b[1].pvBuffer = b[2].pvBuffer = b[3].pvBuffer = NULL;
            b[1].cbBuffer = b[2].cbBuffer = b[3].cbBuffer = 0;
            SecBufferDesc bd = { SECBUFFER_VERSION, 4, b };
            SECURITY_STATUS ss = DecryptMessage(&n->ctx, &bd, 0, NULL);
            if (ss == SEC_E_OK || ss == SEC_I_RENEGOTIATE) {
                SecBuffer *data = NULL, *extra = NULL;
                for (int i = 1; i < 4; ++i) {
                    if (b[i].BufferType == SECBUFFER_DATA)  data  = &b[i];
                    if (b[i].BufferType == SECBUFFER_EXTRA) extra = &b[i];
                }
                size_t got = 0;
                if (data && data->cbBuffer) {
                    got = data->cbBuffer > NET_OUT_CAP ? NET_OUT_CAP : data->cbBuffer;
                    memcpy(n->out, data->pvBuffer, got);
                }
                if (extra && extra->cbBuffer) {
                    memmove(n->in, n->in + (n->in_len - extra->cbBuffer), extra->cbBuffer);
                    n->in_len = extra->cbBuffer;
                } else {
                    n->in_len = 0;
                }
                if (ss == SEC_I_RENEGOTIATE) {
                    /* Post-handshake message (e.g. a TLS 1.3 session ticket): feed it back */
                    SecBuffer ib[2], ob[1];
                    SecBufferDesc ibd = { SECBUFFER_VERSION, 2, ib }, obd = { SECBUFFER_VERSION, 1, ob };
                    ib[0].BufferType = SECBUFFER_TOKEN; ib[0].pvBuffer = n->in; ib[0].cbBuffer = (unsigned long)n->in_len;
                    ib[1].BufferType = SECBUFFER_EMPTY; ib[1].pvBuffer = NULL;  ib[1].cbBuffer = 0;
                    ob[0].BufferType = SECBUFFER_TOKEN; ob[0].pvBuffer = NULL;  ob[0].cbBuffer = 0;
                    DWORD attrs = 0;
                    TimeStamp ts;
                    SECURITY_STATUS rs = InitializeSecurityContextW(&n->cred, &n->ctx, NULL,
                        ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                        ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_EXTENDED_ERROR,
                        0, 0, &ibd, 0, NULL, &obd, &attrs, &ts);
                    if (ob[0].pvBuffer) {
                        if (ob[0].cbBuffer) raw_send(n, ob[0].pvBuffer, ob[0].cbBuffer);
                        FreeContextBuffer(ob[0].pvBuffer);
                    }
                    if (ib[1].BufferType == SECBUFFER_EXTRA && ib[1].cbBuffer) {
                        memmove(n->in, n->in + (n->in_len - ib[1].cbBuffer), ib[1].cbBuffer);
                        n->in_len = ib[1].cbBuffer;
                    } else if (rs != SEC_E_INCOMPLETE_MESSAGE) {
                        n->in_len = 0;
                    }
                }
                if (got) { n->out_pos = 0; n->out_len = got; return 1; }
                continue;
            }
            if (ss == SEC_I_CONTEXT_EXPIRED) { n->closed = true; return -1; }
            if (ss != SEC_E_INCOMPLETE_MESSAGE) { n->closed = true; return -1; }
        }
        if (n->in_len >= NET_IN_CAP) { n->closed = true; return -1; }
        int wait = -1;
        if (timeout_ms >= 0) {
            ULONGLONG now = GetTickCount64();
            wait = now >= deadline ? 0 : (int)(deadline - now);
        }
        int r = raw_recv(n, n->in + n->in_len, NET_IN_CAP - n->in_len, wait);
        if (r < 0) return -1;
        if (r == 0) return 0;
        n->in_len += (size_t)r;
    }
}

int rata_net_recv(RataNet* n, void* buf, size_t cap, int timeout_ms) {
    if (!n || n->closed || cap == 0) return -1;
    if (!n->tls) return raw_recv(n, buf, cap, timeout_ms);
    if (n->out_pos >= n->out_len) {
        int r = tls_fill(n, timeout_ms);
        if (r <= 0) return r;
    }
    size_t k = n->out_len - n->out_pos;
    if (k > cap) k = cap;
    memcpy(buf, n->out + n->out_pos, k);
    n->out_pos += k;
    return (int)k;
}

bool rata_net_recv_all(RataNet* n, void* buf, size_t len, int timeout_ms) {
    BYTE* p = (BYTE*)buf;
    while (len > 0) {
        int r = rata_net_recv(n, p, len, timeout_ms);
        if (r <= 0) return false;
        p += r;
        len -= (size_t)r;
    }
    return true;
}

uint64_t rata_net_bytes_sent(const RataNet* n) { return n ? n->sent : 0; }

void rata_net_close(RataNet* n) {
    if (!n) return;
    if (n->have_ctx) DeleteSecurityContext(&n->ctx);
    if (n->have_cred) FreeCredentialsHandle(&n->cred);
    if (n->sock != INVALID_SOCKET) {
        /* Graceful close: what was sent last (unpublish) must still reach the server, so no
           reset: stop sending, read until the server closes too (300 ms at most) */
        if (!n->closed) {
            shutdown(n->sock, SD_SEND);
            char junk[2048];
            ULONGLONG end = GetTickCount64() + 300;
            for (;;) {
                ULONGLONG now = GetTickCount64();
                if (now >= end || sock_wait_ex(n->sock, false, (int)(end - now), NULL) <= 0) break;
                if (recv(n->sock, junk, sizeof(junk), 0) <= 0) break;
            }
        }
        closesocket(n->sock);
    }
    free(n->in);
    free(n->out);
    free(n->enc);
    free(n);
}
