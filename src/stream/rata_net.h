#ifndef RATA_NET_H
#define RATA_NET_H

/* Blocking TCP connection, plain or TLS (Schannel, certificate and host name validated by
   Windows). Used by the RTMP client: rtmp:// is plain, rtmps:// is TLS. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RataNet RataNet;

/* Connects to host:port (timeout in ms for the TCP connect and the TLS handshake). Every
   wait, now and later on this connection, gives up within ~100 ms once *abort becomes
   nonzero (abort may be NULL). */
RataNet* rata_net_connect(const char* host, uint16_t port, bool tls, int timeout_ms, volatile long* abort,
                          char* err, size_t err_cap);

/* Bytes Windows holds back for this connection: what is in there is already late for the
   viewer, and a slow link only shows once it is full */
void rata_net_send_buffer(RataNet* n, uint32_t bytes);

/* Sends everything or fails (false: the connection is gone). */
bool rata_net_send(RataNet* n, const void* data, size_t len);

/* Reads up to cap bytes, waiting at most timeout_ms (-1: forever). Returns the number of
   bytes, 0 on timeout, -1 when the connection closed or failed. */
int  rata_net_recv(RataNet* n, void* buf, size_t cap, int timeout_ms);

/* Reads exactly len bytes (or fails) within timeout_ms per read */
bool rata_net_recv_all(RataNet* n, void* buf, size_t len, int timeout_ms);

uint64_t rata_net_bytes_sent(const RataNet* n);
void     rata_net_close(RataNet* n);

#endif
