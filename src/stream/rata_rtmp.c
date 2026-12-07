#include "stream/rata_rtmp.h"
#include "stream/rata_net.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* RTMP publisher (Adobe RTMP 1.0 specification): simple handshake, chunk streams, AMF0
   commands and FLV audio/video payloads. */

#define OUT_CHUNK   4096u
#define CS_CONTROL  2
#define CS_COMMAND  3
#define CS_STREAM   4     /* publish / unpublish on the stream */
#define CS_DATA     5
#define CS_VIDEO    6
#define CS_AUDIO    7
#define IN_SLOTS    64
#define IN_MSG_MAX  (16u * 1024u * 1024u)   /* a message length has 24 bits */

#define MSG_SET_CHUNK  1
#define MSG_ABORT      2
#define MSG_ACK        3
#define MSG_USER       4
#define MSG_WIN_ACK    5
#define MSG_PEER_BW    6
#define MSG_AUDIO      8
#define MSG_VIDEO      9
#define MSG_DATA_AMF3  15
#define MSG_CMD_AMF3   17
#define MSG_DATA_AMF0  18
#define MSG_CMD_AMF0   20

typedef struct Buf { uint8_t* p; size_t n, cap; } Buf;

typedef struct InChunk {
    uint32_t csid;        /* chunk stream of this slot, 0 = free */
    uint32_t ts, ts_delta, len, sid, got;
    uint8_t  type;
    bool     ext;
    uint8_t* buf;
    uint32_t buf_cap;
} InChunk;

/* What the last command from the server said */
typedef struct Reply {
    char   name[32];      /* _result, _error, onStatus... */
    double txn;
    double number;        /* first number after the command object (createStream: stream id) */
    char   code[96];
    char   level[24];
    char   desc[160];
} Reply;

struct RataRtmp {
    RataNet*    net;
    RataRtmpUrl url;
    uint32_t    in_chunk;
    uint32_t    stream_id;
    InChunk     in[IN_SLOTS];
    uint64_t    in_bytes, in_acked;
    uint32_t    win_ack;
    uint8_t     rb[16384];
    size_t      rb_pos, rb_len;
    Buf         msg, out;
    Reply       reply;
    bool        got_reply;
    bool        stopped;          /* the server unpublished us */
    char        stop_reason[200];
};

/* ---- Buffers and AMF0 ----------------------------------------------------------------- */
static bool buf_reserve(Buf* b, size_t more) {
    if (b->n + more <= b->cap) return true;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->n + more) cap *= 2;
    uint8_t* p = (uint8_t*)realloc(b->p, cap);
    if (!p) return false;
    b->p = p;
    b->cap = cap;
    return true;
}
static void buf_put(Buf* b, const void* d, size_t n) { if (buf_reserve(b, n)) { memcpy(b->p + b->n, d, n); b->n += n; } }
static void buf_u8(Buf* b, uint8_t v) { buf_put(b, &v, 1); }
static void buf_be16(Buf* b, uint32_t v) { uint8_t x[2] = { (uint8_t)(v >> 8), (uint8_t)v }; buf_put(b, x, 2); }
static void buf_be24(Buf* b, uint32_t v) { uint8_t x[3] = { (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; buf_put(b, x, 3); }
static void buf_be32(Buf* b, uint32_t v) { uint8_t x[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; buf_put(b, x, 4); }

static void amf_num(Buf* b, double d) {
    uint64_t u;
    memcpy(&u, &d, 8);
    buf_u8(b, 0x00);
    for (int i = 7; i >= 0; --i) buf_u8(b, (uint8_t)(u >> (i * 8)));
}
static void amf_bool(Buf* b, bool v) { buf_u8(b, 0x01); buf_u8(b, v ? 1 : 0); }
static void amf_str_raw(Buf* b, const char* s) { size_t n = strlen(s); if (n > 0xFFFF) n = 0xFFFF; buf_be16(b, (uint32_t)n); buf_put(b, s, n); }
static void amf_str(Buf* b, const char* s) { buf_u8(b, 0x02); amf_str_raw(b, s); }
static void amf_null(Buf* b) { buf_u8(b, 0x05); }
static void amf_obj_begin(Buf* b) { buf_u8(b, 0x03); }
static void amf_obj_end(Buf* b) { buf_be16(b, 0); buf_u8(b, 0x09); }
static void amf_prop_str(Buf* b, const char* k, const char* v) { amf_str_raw(b, k); amf_str(b, v); }
static void amf_prop_num(Buf* b, const char* k, double v) { amf_str_raw(b, k); amf_num(b, v); }
static void amf_prop_bool(Buf* b, const char* k, bool v) { amf_str_raw(b, k); amf_bool(b, v); }

/* Reading: a cursor over one message */
typedef struct Rd { const uint8_t* p; size_t n, i; } Rd;

static bool rd_be16(Rd* r, uint32_t* v) { if (r->i + 2 > r->n) return false; *v = ((uint32_t)r->p[r->i] << 8) | r->p[r->i + 1]; r->i += 2; return true; }
static bool rd_be32(Rd* r, uint32_t* v) {
    if (r->i + 4 > r->n) return false;
    *v = ((uint32_t)r->p[r->i] << 24) | ((uint32_t)r->p[r->i + 1] << 16) | ((uint32_t)r->p[r->i + 2] << 8) | r->p[r->i + 3];
    r->i += 4;
    return true;
}
static bool rd_strraw(Rd* r, char* out, size_t cap) {
    uint32_t n;
    if (!rd_be16(r, &n) || r->i + n > r->n) return false;
    if (out && cap) { size_t k = n < cap - 1 ? n : cap - 1; memcpy(out, r->p + r->i, k); out[k] = '\0'; }
    r->i += n;
    return true;
}

/* Reads one AMF0 value; strings/numbers are returned when asked; objects are walked and
   the properties code/level/description copied into `rep` */
static bool amf_read(Rd* r, int depth, char* str, size_t str_cap, double* num, Reply* rep) {
    if (r->i >= r->n || depth > 16) return false;
    uint8_t t = r->p[r->i++];
    switch (t) {
    case 0x00: {   /* number */
        if (r->i + 8 > r->n) return false;
        uint64_t u = 0;
        for (int k = 0; k < 8; ++k) u = (u << 8) | r->p[r->i + k];
        r->i += 8;
        if (num) memcpy(num, &u, 8);
        return true;
    }
    case 0x01: if (r->i + 1 > r->n) return false; r->i += 1; return true;   /* boolean */
    case 0x02: return rd_strraw(r, str, str_cap);                            /* string */
    case 0x0C: {   /* long string */
        uint32_t n;
        if (!rd_be32(r, &n) || r->i + n > r->n) return false;
        r->i += n;
        return true;
    }
    case 0x05: case 0x06: return true;                                       /* null, undefined */
    case 0x08:     /* ECMA array: count then like an object */
        if (r->i + 4 > r->n) return false;
        r->i += 4;
        /* fall through */
    case 0x03: {   /* object */
        for (;;) {
            char key[64];
            if (!rd_strraw(r, key, sizeof(key))) return false;
            if (key[0] == '\0') {
                if (r->i >= r->n) return false;
                if (r->p[r->i] == 0x09) { r->i++; return true; }
            }
            char sv[192] = "";
            bool is_str = r->i < r->n && r->p[r->i] == 0x02;
            if (!amf_read(r, depth + 1, sv, sizeof(sv), NULL, rep)) return false;
            if (rep && is_str) {
                if (strcmp(key, "code") == 0)        snprintf(rep->code, sizeof(rep->code), "%.*s", (int)sizeof(rep->code) - 1, sv);
                else if (strcmp(key, "level") == 0)  snprintf(rep->level, sizeof(rep->level), "%.*s", (int)sizeof(rep->level) - 1, sv);
                else if (strcmp(key, "description") == 0) snprintf(rep->desc, sizeof(rep->desc), "%.*s", (int)sizeof(rep->desc) - 1, sv);
            }
        }
    }
    case 0x0A: {   /* strict array */
        uint32_t n;
        if (!rd_be32(r, &n)) return false;
        for (uint32_t k = 0; k < n; ++k) if (!amf_read(r, depth + 1, NULL, 0, NULL, rep)) return false;
        return true;
    }
    case 0x0B: if (r->i + 10 > r->n) return false; r->i += 10; return true; /* date */
    default: return false;
    }
}

/* ---- Sending -------------------------------------------------------------------------- */
static bool send_msg(RataRtmp* r, int csid, uint8_t type, uint32_t sid, uint32_t ts, const uint8_t* data, size_t len) {
    Buf* o = &r->out;
    o->n = 0;
    bool ext = ts >= 0xFFFFFFu;
    buf_u8(o, (uint8_t)(csid & 0x3F));            /* fmt 0 */
    buf_be24(o, ext ? 0xFFFFFFu : ts);
    buf_be24(o, (uint32_t)len);
    buf_u8(o, type);
    uint8_t sl[4] = { (uint8_t)sid, (uint8_t)(sid >> 8), (uint8_t)(sid >> 16), (uint8_t)(sid >> 24) };
    buf_put(o, sl, 4);
    if (ext) buf_be32(o, ts);
    size_t pos = 0;
    for (;;) {
        size_t k = len - pos > OUT_CHUNK ? OUT_CHUNK : len - pos;
        buf_put(o, data + pos, k);
        pos += k;
        if (pos >= len) break;
        buf_u8(o, (uint8_t)(0xC0 | (csid & 0x3F)));   /* fmt 3 continuation */
        if (ext) buf_be32(o, ts);
    }
    if (o->n == 0 || !o->p) return false;
    return rata_net_send(r->net, o->p, o->n);
}

static bool send_control(RataRtmp* r, uint8_t type, uint32_t v) {
    uint8_t d[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    return send_msg(r, CS_CONTROL, type, 0, 0, d, 4);
}

/* AMF0 command: name, transaction, null, then up to two strings / a number */
static bool send_cmd(RataRtmp* r, int csid, uint32_t sid, const char* name, double txn,
                     const char* s1, const char* s2, const double* n1) {
    Buf* m = &r->msg;
    m->n = 0;
    amf_str(m, name);
    amf_num(m, txn);
    amf_null(m);
    if (s1) amf_str(m, s1);
    if (s2) amf_str(m, s2);
    if (n1) amf_num(m, *n1);
    return m->p && send_msg(r, csid, MSG_CMD_AMF0, sid, 0, m->p, m->n);
}

/* ---- Receiving ------------------------------------------------------------------------ */
/* Reads exactly n bytes: buffered first, then from the connection */
static bool rd_bytes(RataRtmp* r, void* dst, size_t n, int timeout_ms) {
    uint8_t* d = (uint8_t*)dst;
    while (n > 0) {
        if (r->rb_pos < r->rb_len) {
            size_t k = r->rb_len - r->rb_pos;
            if (k > n) k = n;
            if (d) { memcpy(d, r->rb + r->rb_pos, k); d += k; }
            r->rb_pos += k;
            n -= k;
            r->in_bytes += k;
            continue;
        }
        int got = rata_net_recv(r->net, r->rb, sizeof(r->rb), timeout_ms);
        if (got <= 0) return false;
        r->rb_pos = 0;
        r->rb_len = (size_t)got;
    }
    return true;
}

static void handle_command(RataRtmp* r, const uint8_t* p, size_t n) {
    Rd rd = { p, n, 0 };
    Reply rep;
    memset(&rep, 0, sizeof(rep));
    if (!amf_read(&rd, 0, rep.name, sizeof(rep.name), NULL, NULL)) return;
    amf_read(&rd, 0, NULL, 0, &rep.txn, NULL);
    amf_read(&rd, 0, NULL, 0, NULL, &rep);         /* command object (null or properties) */
    while (rd.i < rd.n) {
        double num = 0.0;
        bool is_num = rd.p[rd.i] == 0x00;
        if (!amf_read(&rd, 0, NULL, 0, &num, &rep)) break;
        if (is_num && rep.number == 0.0) rep.number = num;
    }
    if (strcmp(rep.name, "onStatus") == 0) {
        if (strcmp(rep.code, "NetStream.Publish.Stop") == 0 || strcmp(rep.code, "NetStream.Unpublish.Success") == 0 ||
            (strcmp(rep.level, "error") == 0 && r->stream_id)) {
            r->stopped = true;
            snprintf(r->stop_reason, sizeof(r->stop_reason), "Server: %s", rep.desc[0] ? rep.desc : rep.code);
        }
    }
    r->reply = rep;
    r->got_reply = true;
}

static void handle_message(RataRtmp* r, uint8_t type, const uint8_t* p, uint32_t n, uint32_t ts) {
    (void)ts;
    switch (type) {
    case MSG_SET_CHUNK:
        if (n >= 4) {
            uint32_t c = (((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]) & 0x7FFFFFFFu;
            if (c >= 1) r->in_chunk = c > IN_MSG_MAX ? IN_MSG_MAX : c;
        }
        break;
    case MSG_ABORT:          /* the rest of a half sent message never comes */
        if (n >= 4) {
            uint32_t id = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
            for (int i = 0; i < IN_SLOTS; ++i) if (id && r->in[i].csid == id) r->in[i].got = 0;
        }
        break;
    case MSG_WIN_ACK:
        if (n >= 4) r->win_ack = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        break;
    case MSG_PEER_BW:
        send_control(r, MSG_WIN_ACK, 2500000u);
        break;
    case MSG_USER:
        if (n >= 6 && p[0] == 0 && p[1] == 6) {     /* PingRequest -> PingResponse */
            uint8_t d[6] = { 0, 7, p[2], p[3], p[4], p[5] };
            send_msg(r, CS_CONTROL, MSG_USER, 0, 0, d, 6);
        }
        break;
    case MSG_CMD_AMF0:
        handle_command(r, p, n);
        break;
    case MSG_CMD_AMF3:
        if (n > 1) handle_command(r, p + 1, n - 1);
        break;
    default:
        break;
    }
}

/* State of a chunk stream. The ids go up to 65599: each one takes a slot of its own, and when
   all are taken one that is not in the middle of a message is given away. */
static InChunk* in_slot(RataRtmp* r, uint32_t csid, bool full_header) {
    InChunk* idle = NULL;
    for (int i = 0; i < IN_SLOTS; ++i) {
        InChunk* c = &r->in[i];
        if (c->csid == csid) return c;
        if (c->got == 0 && (!idle || (idle->csid && !c->csid))) idle = c;
    }
    if (!idle || !full_header) return NULL;     /* a new stream starts with a full header */
    idle->csid = csid;
    idle->ts = idle->ts_delta = idle->len = idle->sid = 0;
    idle->type = 0;
    idle->ext  = false;
    return idle;
}

/* Reads one chunk; 1 when it completed a message (handled), 0 when more chunks are needed,
   -1 on error */
static int read_chunk(RataRtmp* r, int timeout_ms) {
    uint8_t b0;
    if (!rd_bytes(r, &b0, 1, timeout_ms)) return -1;
    int fmt = b0 >> 6;
    uint32_t csid = b0 & 0x3F;
    if (csid == 0) { uint8_t x; if (!rd_bytes(r, &x, 1, timeout_ms)) return -1; csid = 64u + x; }
    else if (csid == 1) { uint8_t x[2]; if (!rd_bytes(r, x, 2, timeout_ms)) return -1; csid = 64u + x[0] + 256u * x[1]; }
    InChunk* c = in_slot(r, csid, fmt <= 1);    /* some servers open with the short header */
    if (!c) return -1;

    uint8_t h[11];
    uint32_t tsf = 0;
    if (fmt <= 2) {
        size_t hl = fmt == 0 ? 11 : (fmt == 1 ? 7 : 3);
        if (!rd_bytes(r, h, hl, timeout_ms)) return -1;
        tsf = ((uint32_t)h[0] << 16) | ((uint32_t)h[1] << 8) | h[2];
        if (fmt <= 1) {
            uint32_t len = ((uint32_t)h[3] << 16) | ((uint32_t)h[4] << 8) | h[5];
            if (c->got && len != c->len) c->got = 0;     /* another message: the unfinished one is dropped */
            c->len  = len;
            c->type = h[6];
        }
        if (fmt == 0) c->sid = (uint32_t)h[7] | ((uint32_t)h[8] << 8) | ((uint32_t)h[9] << 16) | ((uint32_t)h[10] << 24);
        c->ext = tsf == 0xFFFFFFu;
    }
    if (c->ext) {
        uint8_t x[4];
        if (!rd_bytes(r, x, 4, timeout_ms)) return -1;
        if (fmt <= 2) tsf = ((uint32_t)x[0] << 24) | ((uint32_t)x[1] << 16) | ((uint32_t)x[2] << 8) | x[3];
    }
    if (c->got == 0) {
        if (fmt == 0)      { c->ts = tsf; c->ts_delta = 0; }
        else if (fmt <= 2) { c->ts_delta = tsf; c->ts += tsf; }
        else               { c->ts += c->ts_delta; }
    }
    if (c->len > IN_MSG_MAX || c->got > c->len) return -1;
    if (c->buf_cap < c->len) {
        uint8_t* nb = (uint8_t*)realloc(c->buf, c->len ? c->len : 1);
        if (!nb) return -1;
        c->buf = nb;
        c->buf_cap = c->len;
    }
    uint32_t k = c->len - c->got;
    if (k > r->in_chunk) k = r->in_chunk;
    if (k && !rd_bytes(r, c->buf + c->got, k, timeout_ms)) return -1;
    c->got += k;

    /* Acknowledge what we received once the window is used up */
    if (r->win_ack && r->in_bytes - r->in_acked >= r->win_ack) {
        r->in_acked = r->in_bytes;
        send_control(r, MSG_ACK, (uint32_t)r->in_bytes);
    }
    if (c->got < c->len) return 0;
    c->got = 0;
    handle_message(r, c->type, c->buf, c->len, c->ts);
    return 1;
}

/* Waits for a command reply named `name` (or _error) for transaction `txn` (any when < 0)
   or, with `status_code` set, for an onStatus */
static bool wait_reply(RataRtmp* r, const char* name, double txn, int timeout_ms, char* err, size_t err_cap) {
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)timeout_ms;
    for (;;) {
        r->got_reply = false;
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) { snprintf(err, err_cap, "The server did not answer (%s)", name); return false; }
        int c = read_chunk(r, (int)(deadline - now));
        if (c < 0) {
            snprintf(err, err_cap, "The server closed the connection (%s)", name);
            return false;
        }
        if (!r->got_reply) continue;
        Reply* p = &r->reply;
        if (strcmp(p->name, "_error") == 0 && (txn < 0 || p->txn == txn)) {
            snprintf(err, err_cap, "Server refused: %s", p->desc[0] ? p->desc : (p->code[0] ? p->code : name));
            return false;
        }
        if (strcmp(name, "onStatus") == 0 && strcmp(p->name, "onStatus") == 0) {
            if (strcmp(p->level, "error") == 0) {
                snprintf(err, err_cap, "Server refused: %s", p->desc[0] ? p->desc : p->code);
                return false;
            }
            if (strstr(p->code, "Publish.Start")) return true;
            continue;
        }
        if (strcmp(p->name, name) == 0 && (txn < 0 || p->txn == txn)) return true;
    }
}

/* ---- URL ------------------------------------------------------------------------------ */
bool rata_rtmp_parse_url(const char* url, const char* key, RataRtmpUrl* out, char* err, size_t err_cap) {
    memset(out, 0, sizeof(*out));
    if (err && err_cap) err[0] = '\0';
    if (!url) url = "";
    while (*url == ' ') url++;
    const char* p;
    if (_strnicmp(url, "rtmps://", 8) == 0)     { out->tls = true;  p = url + 8; out->port = 443; }
    else if (_strnicmp(url, "rtmp://", 7) == 0) { out->tls = false; p = url + 7; out->port = 1935; }
    else { snprintf(err, err_cap, "The server URL must start with rtmp:// or rtmps://"); return false; }

    const char* slash = strchr(p, '/');
    size_t hl = slash ? (size_t)(slash - p) : strlen(p);
    char hostport[256];
    if (hl == 0 || hl >= sizeof(hostport)) { snprintf(err, err_cap, "The server URL has no host"); return false; }
    memcpy(hostport, p, hl);
    hostport[hl] = '\0';
    if (strchr(hostport, '@')) { snprintf(err, err_cap, "A user and password in the server URL are not supported"); return false; }
    /* [IPv6]:port or host:port */
    char* name  = hostport;
    char* colon = strrchr(hostport, ':');
    bool  v6    = hostport[0] == '[';
    if (v6) {
        char* end = strchr(hostport, ']');
        if (!end || end == hostport + 1 || (end[1] && end[1] != ':')) { snprintf(err, err_cap, "The server address is not valid"); return false; }
        colon = end[1] ? end + 1 : NULL;
        *end  = '\0';
        name  = hostport + 1;
    }
    if (colon) {
        long pv = strtol(colon + 1, NULL, 10);
        if (pv <= 0 || pv > 65535) { snprintf(err, err_cap, "The server port is not valid"); return false; }
        out->port = (uint16_t)pv;
        *colon = '\0';
    }
    if (!name[0]) { snprintf(err, err_cap, "The server URL has no host"); return false; }
    snprintf(out->host, sizeof(out->host), "%s", name);

    /* Path: with a separate key all of it is the application (some servers use several levels);
       without one, the application is the first segment and the rest is the key */
    char path[900] = "";
    if (slash && strlen(slash + 1) >= sizeof(path)) { snprintf(err, err_cap, "The server URL is too long"); return false; }
    if (slash) snprintf(path, sizeof(path), "%s", slash + 1);
    size_t pl = strlen(path);
    while (pl > 0 && (path[pl - 1] == ' ' || path[pl - 1] == '\r' || path[pl - 1] == '\n')) path[--pl] = '\0';
    while (key && *key == ' ') key++;
    char* rest = NULL;
    if (key && key[0]) while (pl > 0 && path[pl - 1] == '/') path[--pl] = '\0';
    else if ((rest = strchr(path, '/')) != NULL) *rest++ = '\0';
    if (!path[0]) { snprintf(err, err_cap, "The server URL has no application (rtmp://host/app)"); return false; }
    if (strlen(path) >= sizeof(out->app)) { snprintf(err, err_cap, "The application in the server URL is too long"); return false; }
    memcpy(out->app, path, strlen(path) + 1);
    const char* k = (key && key[0]) ? key : (rest && rest[0] ? rest : "");
    while (*k == ' ') k++;
    if (strlen(k) >= sizeof(out->key)) { snprintf(err, err_cap, "The stream key is too long"); return false; }
    snprintf(out->key, sizeof(out->key), "%s", k);
    size_t kl = strlen(out->key);
    while (kl > 0 && (out->key[kl - 1] == ' ' || out->key[kl - 1] == '\r' || out->key[kl - 1] == '\n')) out->key[--kl] = '\0';
    if (!out->key[0]) { snprintf(err, err_cap, "Set the stream key"); return false; }

    bool def_port = out->port == (out->tls ? 443 : 1935);
    const char *b0 = v6 ? "[" : "", *b1 = v6 ? "]" : "";
    if (def_port) snprintf(out->tc_url, sizeof(out->tc_url), "%s://%s%s%s/%s", out->tls ? "rtmps" : "rtmp", b0, out->host, b1, out->app);
    else          snprintf(out->tc_url, sizeof(out->tc_url), "%s://%s%s%s:%u/%s", out->tls ? "rtmps" : "rtmp", b0, out->host, b1, (unsigned)out->port, out->app);
    return true;
}

/* ---- Session -------------------------------------------------------------------------- */
static bool handshake(RataRtmp* r, int timeout_ms, char* err, size_t err_cap) {
    uint8_t c01[1537], s01[1537], s2[1536];
    c01[0] = 3;
    DWORD t = GetTickCount();
    c01[1] = (uint8_t)(t >> 24); c01[2] = (uint8_t)(t >> 16); c01[3] = (uint8_t)(t >> 8); c01[4] = (uint8_t)t;
    memset(c01 + 5, 0, 4);
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    uint32_t x = (uint32_t)q.QuadPart ^ 0x9E3779B9u;
    for (int i = 9; i < 1537; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; c01[i] = (uint8_t)x; }
    if (!rata_net_send(r->net, c01, sizeof(c01))) { snprintf(err, err_cap, "The server closed the connection (handshake)"); return false; }
    if (!rata_net_recv_all(r->net, s01, sizeof(s01), timeout_ms)) { snprintf(err, err_cap, "The server did not answer the RTMP handshake"); return false; }
    if (s01[0] != 3) { snprintf(err, err_cap, "The server does not speak RTMP (version %u)", (unsigned)s01[0]); return false; }
    /* C2 echoes S1 */
    if (!rata_net_send(r->net, s01 + 1, 1536)) { snprintf(err, err_cap, "The server closed the connection (handshake)"); return false; }
    if (!rata_net_recv_all(r->net, s2, sizeof(s2), timeout_ms)) { snprintf(err, err_cap, "The server did not finish the RTMP handshake"); return false; }
    return true;
}

RataRtmp* rata_rtmp_connect(const RataRtmpUrl* url, int timeout_ms, volatile long* abort, char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    RataRtmp* r = (RataRtmp*)calloc(1, sizeof(RataRtmp));
    if (!r) return NULL;
    r->url      = *url;
    r->in_chunk = 128;
    r->net = rata_net_connect(url->host, url->port, url->tls, timeout_ms, abort, err, err_cap);
    if (!r->net) { free(r); return NULL; }
    if (!handshake(r, timeout_ms, err, err_cap)) { rata_rtmp_close(r); return NULL; }

    send_control(r, MSG_SET_CHUNK, OUT_CHUNK);

    Buf* m = &r->msg;
    m->n = 0;
    amf_str(m, "connect");
    amf_num(m, 1.0);
    amf_obj_begin(m);
    amf_prop_str(m, "app", url->app);
    amf_prop_str(m, "type", "nonprivate");
    amf_prop_str(m, "flashVer", "FMLE/3.0 (compatible; RATA)");
    amf_prop_str(m, "swfUrl", url->tc_url);
    amf_prop_str(m, "tcUrl", url->tc_url);
    amf_obj_end(m);
    if (!m->p || !send_msg(r, CS_COMMAND, MSG_CMD_AMF0, 0, 0, m->p, m->n)) {
        snprintf(err, err_cap, "The server closed the connection (connect)");
        rata_rtmp_close(r);
        return NULL;
    }
    if (!wait_reply(r, "_result", 1.0, timeout_ms, err, err_cap)) { rata_rtmp_close(r); return NULL; }

    send_cmd(r, CS_COMMAND, 0, "releaseStream", 2.0, url->key, NULL, NULL);
    send_cmd(r, CS_COMMAND, 0, "FCPublish", 3.0, url->key, NULL, NULL);
    if (!send_cmd(r, CS_COMMAND, 0, "createStream", 4.0, NULL, NULL, NULL) ||
        !wait_reply(r, "_result", 4.0, timeout_ms, err, err_cap)) {
        if (!err[0]) snprintf(err, err_cap, "The server did not create the stream");
        rata_rtmp_close(r);
        return NULL;
    }
    r->stream_id = r->reply.number > 0.0 ? (uint32_t)r->reply.number : 1u;

    if (!send_cmd(r, CS_STREAM, r->stream_id, "publish", 5.0, url->key, "live", NULL) ||
        !wait_reply(r, "onStatus", -1.0, timeout_ms, err, err_cap)) {
        if (!err[0]) snprintf(err, err_cap, "The server did not accept the stream");
        r->stream_id = 0;
        rata_rtmp_close(r);
        return NULL;
    }
    return r;
}

bool rata_rtmp_send_metadata(RataRtmp* r, const RataRtmpMeta* md) {
    if (!r || !md) return false;
    Buf* m = &r->msg;
    m->n = 0;
    amf_str(m, "@setDataFrame");
    amf_str(m, "onMetaData");
    buf_u8(m, 0x08);
    buf_be32(m, md->has_audio ? 13u : 7u);
    amf_prop_num(m, "duration", 0.0);
    amf_prop_num(m, "width", (double)md->width);
    amf_prop_num(m, "height", (double)md->height);
    amf_prop_num(m, "videodatarate", (double)md->video_kbps);
    amf_prop_num(m, "framerate", md->fps);
    amf_prop_num(m, "videocodecid", 7.0);
    if (md->has_audio) {
        amf_prop_num(m, "audiodatarate", (double)md->audio_kbps);
        amf_prop_num(m, "audiosamplerate", (double)md->audio_rate);
        amf_prop_num(m, "audiosamplesize", 16.0);
        amf_prop_num(m, "audiochannels", (double)md->audio_channels);
        amf_prop_bool(m, "stereo", md->audio_channels >= 2);
        amf_prop_num(m, "audiocodecid", 10.0);
    }
    amf_prop_str(m, "encoder", "RATA");
    amf_obj_end(m);
    return m->p && send_msg(r, CS_DATA, MSG_DATA_AMF0, r->stream_id, 0, m->p, m->n);
}

bool rata_rtmp_send_video(RataRtmp* r, uint32_t dts_ms, int32_t cts_ms, bool keyframe, bool seq_header,
                          const uint8_t* data, size_t len) {
    if (!r || !data) return false;
    Buf* m = &r->msg;
    m->n = 0;
    buf_u8(m, (uint8_t)((keyframe || seq_header ? 0x10 : 0x20) | 7));
    buf_u8(m, seq_header ? 0 : 1);
    buf_be24(m, (uint32_t)(seq_header ? 0 : cts_ms) & 0xFFFFFFu);
    buf_put(m, data, len);
    return m->p && m->n == len + 5 && send_msg(r, CS_VIDEO, MSG_VIDEO, r->stream_id, dts_ms, m->p, m->n);
}

bool rata_rtmp_send_audio(RataRtmp* r, uint32_t ts_ms, bool seq_header, const uint8_t* data, size_t len) {
    if (!r || !data) return false;
    Buf* m = &r->msg;
    m->n = 0;
    buf_u8(m, 0xAF);          /* AAC, 44 kHz flag, 16-bit, stereo (fixed for AAC) */
    buf_u8(m, seq_header ? 0 : 1);
    buf_put(m, data, len);
    return m->p && m->n == len + 2 && send_msg(r, CS_AUDIO, MSG_AUDIO, r->stream_id, ts_ms, m->p, m->n);
}

bool rata_rtmp_poll(RataRtmp* r, char* err, size_t err_cap) {
    if (!r) return false;
    for (int guard = 0; guard < 64; ++guard) {
        if (r->rb_pos >= r->rb_len) {
            int got = rata_net_recv(r->net, r->rb, sizeof(r->rb), 0);
            if (got < 0) { snprintf(err, err_cap, "The server closed the connection"); return false; }
            if (got == 0) break;
            r->rb_pos = 0;
            r->rb_len = (size_t)got;
        }
        /* The rest of a chunk follows right behind its first bytes */
        if (read_chunk(r, 3000) < 0) { snprintf(err, err_cap, "The server closed the connection"); return false; }
        if (r->stopped) { snprintf(err, err_cap, "%s", r->stop_reason); return false; }
    }
    return true;
}

uint64_t rata_rtmp_bytes_sent(const RataRtmp* r) { return r ? rata_net_bytes_sent(r->net) : 0; }

void rata_rtmp_set_rate(RataRtmp* r, uint32_t kbps) {
    uint32_t b = kbps * 1000u / 16u;
    if (r) rata_net_send_buffer(r->net, b < 131072u ? 131072u : (b > 4194304u ? 4194304u : b));
}

void rata_rtmp_close(RataRtmp* r) {
    if (!r) return;
    if (r->net && r->stream_id && !r->stopped) {
        double sid = (double)r->stream_id;
        send_cmd(r, CS_COMMAND, 0, "FCUnpublish", 6.0, r->url.key, NULL, NULL);
        send_cmd(r, CS_COMMAND, 0, "deleteStream", 7.0, NULL, NULL, &sid);
    }
    rata_net_close(r->net);
    for (int i = 0; i < IN_SLOTS; ++i) free(r->in[i].buf);
    free(r->msg.p);
    free(r->out.p);
    SecureZeroMemory(r->url.key, sizeof(r->url.key));
    free(r);
}
