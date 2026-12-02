/* exchange — the server.
 *
 *   ./exchange [--port 9000] [--md-port 9001] [--trades trades.csv]
 *
 *   bots --TCP--> client threads (1 per bot) --+
 *                                              +--> inbound queue --> engine thread --> replies (TCP)
 *   bots --UDP SUBSCRIBE--> market-data thread -+                         |--> trades.csv
 *                                                                       +--> market data (UDP)
 *
 * The one rule that keeps this sane: ONLY the engine thread touches the
 * order books and the subscriber list, and ONLY the engine thread writes to
 * any socket. Every other thread reads and pushes onto the queue; nothing
 * else. Real exchanges are built the same way ("single writer").
 *
 * Everything marked TODO is yours. Split it into more .c files as it grows
 * (engine.c, risk.c, marketdata.c...) and add them to CMakeLists.txt.
 */
#include "exchange/book.h"
#include "exchange/log.h"
#include "exchange/net.h"
#include "exchange/protocol.h"
#include "exchange/queue.h"

#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_CLIENTS 64

typedef struct {
    uint16_t    port;
    uint16_t    md_port;
    const char *trades_path;
} Config;

typedef struct {
    int       fd;        /* -1 when the slot is free */
    int       trader_id; /* index in Exchange.clients */
    char      name[SYMBOL_LEN + 1];
    pthread_t thread;
} Client;

/* What the client threads and the market-data thread hand to the engine. */
typedef struct {
    int     trader_id;
    Message msg; /* TODO: how will you tell the engine "this trader disconnected",
                  * or "this UDP address subscribed"? */
} Inbound;

typedef struct {
    Config          cfg;
    Queue          *inbound;
    Client          clients[MAX_CLIENTS];
    pthread_mutex_t clients_lock; /* protects the slots: accept loop vs. engine */
    /* TODO: one OrderBook per symbol, the trade log FILE *, the UDP socket,
     * the market-data thread and the subscribers, per-trader accounts, the
     * next exchange OrderId... */
} Exchange;

static volatile sig_atomic_t g_stop = 0;

static void on_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

/* One per connection. Not static only so the compiler does not warn that it
 * is unused before you call it. */
void *client_thread(void *arg)
{
    Client *c = arg;
    /* TODO (C2): loop on recv_msg(c->fd, ...) and push an Inbound for each
     * message. Never send() from here: replies are the engine's job.
     * When recv_msg returns 0 or -1, the trader is gone: push a "disconnected"
     * Inbound and return. The ENGINE cancels their orders, closes the socket
     * and frees the slot. Close it here and the engine may later write to a
     * new connection that the OS gave the same fd number. */
    (void)c;
    return NULL;
}

static void *engine_thread(void *arg)
{
    Exchange *ex = arg;
    Inbound   in;

    while (queue_pop(ex->inbound, &in) == 0) {
        switch (in.msg.type) {
        case MSG_LOGIN:
            /* TODO (C2): remember the name, reply ACK */
            break;
        case MSG_NEW_ORDER:
            /* TODO (C2): validate -> REJECT, or ACK -> book_submit -> FILL to
             * BOTH sides of every trade -> trades.csv (C5) -> market data (S1) */
            break;
        case MSG_CANCEL:
            /* TODO (C2): book_cancel -> CANCELLED, or REJECT REJ_NOT_FOUND */
            break;
        default:
            /* TODO (C2): REJECT REJ_INVALID */
            break;
        }
    }
    return NULL; /* the queue was closed and drained: shutdown */
}

static int parse_port(const char *s, uint16_t *out)
{
    char *end;
    long  v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < 1 || v > 65535) return -1;
    *out = (uint16_t)v;
    return 0;
}

static int parse_args(int argc, char **argv, Config *cfg)
{
    for (int i = 1; i < argc; i++) {
        if (i + 1 >= argc) return -1;
        if (strcmp(argv[i], "--port") == 0) {
            if (parse_port(argv[++i], &cfg->port) != 0) return -1;
        } else if (strcmp(argv[i], "--md-port") == 0) {
            if (parse_port(argv[++i], &cfg->md_port) != 0) return -1;
        } else if (strcmp(argv[i], "--trades") == 0) {
            cfg->trades_path = argv[++i];
        } else {
            return -1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    Config cfg = {.port = 9000, .md_port = 9001, .trades_path = "trades.csv"};
    if (parse_args(argc, argv, &cfg) != 0) {
        fprintf(stderr, "usage: %s [--port N] [--md-port N] [--trades FILE]\n", argv[0]);
        return 2;
    }

    /* Writing to a socket whose peer has gone raises SIGPIPE, and its default
     * action kills the whole exchange. Ignored, send() just fails with EPIPE. */
    signal(SIGPIPE, SIG_IGN);

    /* Ctrl-C only sets a flag. With several threads it may be delivered to
     * ANY of them, so the accept loop below polls the flag instead of hoping
     * that accept() itself gets interrupted. */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);

    static Exchange ex; /* static: zeroed, and too big to want on the stack */
    ex.cfg = cfg;
    pthread_mutex_init(&ex.clients_lock, NULL);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        ex.clients[i].fd        = -1;
        ex.clients[i].trader_id = i;
    }

    ex.inbound = queue_create(1024, sizeof(Inbound));
    if (ex.inbound == NULL) {
        fprintf(stderr, "queue_create failed (not implemented yet?)\n");
        return 1;
    }

    int lfd = tcp_listen(cfg.port, 16);
    if (lfd < 0) {
        fprintf(stderr, "tcp_listen(%u) failed (not implemented yet?)\n", cfg.port);
        queue_destroy(ex.inbound);
        return 1;
    }

    pthread_t engine;
    pthread_create(&engine, NULL, engine_thread, &ex);
    /* TODO (S1): open the UDP socket on cfg.md_port and start the market-data
     * thread: recvfrom() SUBSCRIBE datagrams and push the sender's address. */
    LOG("exchange listening on TCP %u, market data on UDP %u", cfg.port, cfg.md_port);

    while (!g_stop) {
        struct pollfd pfd = {.fd = lfd, .events = POLLIN};
        int           ready = poll(&pfd, 1, 250); /* wake 4x a second to check g_stop */
        if (ready <= 0) continue;                  /* timeout, or EINTR */
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }
        /* TODO (C2): under clients_lock, find a free slot, fill it in and
         * pthread_create(client_thread). No free slot: close(fd). */
        close(fd);
    }

    /* Shutdown, in this order (C4):
     *   1. stop accepting
     *   2. shutdown(fd, SHUT_RDWR) every client, so its recv_msg returns,
     *      then join every client thread and the market-data thread
     *   3. queue_close: the engine drains what is left and returns; join it
     *   4. end-of-day report (S4), destroy the books, close files and sockets
     * Run under ASan: a clean exit prints nothing. */
    LOG("shutting down");
    close(lfd);
    /* TODO (C4): step 2 */
    queue_close(ex.inbound);
    pthread_join(engine, NULL);
    /* TODO (C4): step 4 */
    queue_destroy(ex.inbound);
    pthread_mutex_destroy(&ex.clients_lock);
    return 0;
}
