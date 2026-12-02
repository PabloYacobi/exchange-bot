/* bot — an automated trader.
 *
 *   ./bot --name alice [--host 127.0.0.1] [--port 9000] [--md-port 9001] [--symbol ACME]
 *
 * Two things arrive at the same time: replies on the TCP order connection,
 * and market data on UDP. Either give each socket its own thread, or use one
 * thread with poll(). Both are fine — say which you chose, and why, in
 * REPORT.md.
 *
 * Keep the accounting (position, cash) in the bot core, NOT in a strategy:
 * it must be right whatever strategy runs.
 */
#include "exchange/log.h"
#include "exchange/net.h"
#include "exchange/protocol.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct Bot Bot;

/* A strategy is a table of callbacks (Session 13: function pointers).
 * Swap strategies without touching the networking code. */
typedef struct {
    const char *name;
    void (*on_start)(Bot *bot);
    void (*on_quote)(Bot *bot, const Message *quote);
    void (*on_trade)(Bot *bot, const Message *trade);
    void (*on_fill)(Bot *bot, const Message *fill);
    void (*on_reject)(Bot *bot, const Message *reject);
} Strategy;

struct Bot {
    int             fd;    /* TCP order entry */
    int             md_fd; /* UDP market data (S1); -1 until you open it */
    char            symbol[SYMBOL_LEN + 1];
    uint32_t        next_order_id;
    long long       position; /* shares: > 0 long, < 0 short */
    long long       cash;     /* ticks: buying makes it go down */
    const Strategy *strategy;
};

static int bot_send_order(Bot *b, char side, Qty qty, Price price, uint8_t flags)
{
    Message m;
    memset(&m, 0, sizeof m);
    m.type  = MSG_NEW_ORDER;
    m.side  = side;
    m.flags = flags;
    m.id    = b->next_order_id++;
    m.qty   = qty;
    m.price = price;
    snprintf(m.symbol, sizeof m.symbol, "%s", b->symbol);
    return send_msg(b->fd, &m) == 0 ? (int)m.id : -1;
}

/* Return the client order id used, or -1. */
int bot_buy(Bot *b, Qty qty, Price price, uint8_t flags)  { return bot_send_order(b, SIDE_BUY, qty, price, flags); }
int bot_sell(Bot *b, Qty qty, Price price, uint8_t flags) { return bot_send_order(b, SIDE_SELL, qty, price, flags); }

int bot_cancel(Bot *b, uint32_t client_order_id)
{
    Message m;
    memset(&m, 0, sizeof m);
    m.type = MSG_CANCEL;
    m.id   = client_order_id;
    snprintf(m.symbol, sizeof m.symbol, "%s", b->symbol);
    return send_msg(b->fd, &m);
}

/* ---- Example strategy: one bid at $100.00, then nothing. Replace it (C3, S6). ---- */

static void demo_start(Bot *b) { bot_buy(b, 10, 100 * PRICE_SCALE, 0); }
static void demo_quote(Bot *b, const Message *q) { (void)b; (void)q; }
static void demo_trade(Bot *b, const Message *t) { (void)b; (void)t; }
static void demo_fill(Bot *b, const Message *f) { (void)b; (void)f; }
static void demo_reject(Bot *b, const Message *r) { (void)b; (void)r; }

static const Strategy DEMO = {"demo", demo_start, demo_quote, demo_trade, demo_fill, demo_reject};

/* ---------------------------------------------------------------------------------- */

typedef struct {
    const char *name, *host, *symbol;
    uint16_t    port, md_port;
} Args;

static int parse_args(int argc, char **argv, Args *a)
{
    for (int i = 1; i + 1 < argc; i += 2) {
        const char *k = argv[i], *v = argv[i + 1];
        if (strcmp(k, "--name") == 0) a->name = v;
        else if (strcmp(k, "--host") == 0) a->host = v;
        else if (strcmp(k, "--symbol") == 0) a->symbol = v;
        else if (strcmp(k, "--port") == 0) a->port = (uint16_t)atoi(v);
        else if (strcmp(k, "--md-port") == 0) a->md_port = (uint16_t)atoi(v);
        else return -1;
    }
    if (argc % 2 == 0) return -1; /* a flag without a value */
    if (a->name == NULL || strlen(a->name) > SYMBOL_LEN) return -1;
    if (strlen(a->symbol) > SYMBOL_LEN || a->port == 0) return -1;
    return 0;
}

int main(int argc, char **argv)
{
    Args a = {.name = NULL, .host = "127.0.0.1", .symbol = "ACME", .port = 9000, .md_port = 9001};
    if (parse_args(argc, argv, &a) != 0) {
        fprintf(stderr, "usage: %s --name NAME(<=8 chars) [--host H] [--port N] [--md-port N] [--symbol S]\n",
                argv[0]);
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);

    Bot bot = {.fd = -1, .md_fd = -1, .next_order_id = 1, .strategy = &DEMO};
    snprintf(bot.symbol, sizeof bot.symbol, "%s", a.symbol);

    bot.fd = tcp_connect(a.host, a.port);
    if (bot.fd < 0) {
        fprintf(stderr, "cannot connect to %s:%u (tcp_connect not implemented yet?)\n", a.host, a.port);
        return 1;
    }

    Message login;
    memset(&login, 0, sizeof login);
    login.type = MSG_LOGIN;
    snprintf(login.symbol, sizeof login.symbol, "%s", a.name);
    if (send_msg(bot.fd, &login) != 0) {
        fprintf(stderr, "LOGIN failed\n");
        close(bot.fd);
        return 1;
    }
    /* TODO (C3): wait for the ACK (or REJECT) to the LOGIN */
    /* TODO (S1): open the UDP socket, send SUBSCRIBE to a.md_port, and read
     * QUOTE / TRADE messages — in a second thread, or with poll() */

    bot.strategy->on_start(&bot);

    Message m;
    int     r;
    while ((r = recv_msg(bot.fd, &m)) == 1) {
        switch (m.type) {
        case MSG_FILL:
            /* TODO (C3): update bot.position and bot.cash BEFORE the strategy sees it */
            bot.strategy->on_fill(&bot, &m);
            break;
        case MSG_REJECT:
            bot.strategy->on_reject(&bot, &m);
            break;
        case MSG_ACK:
        case MSG_CANCELLED:
            /* TODO (C3): track which of your orders are live */
            break;
        default:
            LOG("unexpected message type '%c' on the order connection", (char)m.type);
            break;
        }
    }
    if (r < 0) fprintf(stderr, "connection error\n");

    /* TODO (C3): print a final summary: position, cash, and P&L marked at the last trade price */
    printf("%s: position %lld, cash %lld ticks\n", a.name, bot.position, bot.cash);
    close(bot.fd);
    return 0;
}
