/* net.c — YOUR socket helpers (Sessions 19–20). Contract: include/exchange/net.h.
 *
 * Remember:
 *   - send()/recv() can be interrupted by a signal: -1 with errno == EINTR
 *     means "try again", not "fail".
 *   - recv() returning 0 means the peer closed the connection.
 */
#include "exchange/net.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int send_all(int fd, const void *buf, size_t len)
{
    /* TODO */
    (void)fd; (void)buf; (void)len;
    return -1;
}

int recv_all(int fd, void *buf, size_t len)
{
    /* TODO */
    (void)fd; (void)buf; (void)len;
    return -1;
}

int send_msg(int fd, const Message *m)
{
    /* TODO: msg_encode, then send_all */
    (void)fd; (void)m;
    return -1;
}

int recv_msg(int fd, Message *m)
{
    /* TODO: recv_all MSG_SIZE bytes, then msg_decode */
    (void)fd; (void)m;
    return -1;
}

int tcp_listen(uint16_t port, int backlog)
{
    /* TODO: socket, setsockopt(SO_REUSEADDR), bind, listen */
    (void)port; (void)backlog;
    return -1;
}

int tcp_connect(const char *host, uint16_t port)
{
    /* TODO: getaddrinfo, socket, connect */
    (void)host; (void)port;
    return -1;
}
