/* book.c — YOUR order book. See include/exchange/book.h for the rules.
 *
 * Design it before you code it. Questions to answer in REPORT.md:
 *   - How do you find the best price quickly?      (sorted array of levels?)
 *   - How do you keep FIFO order within a price?   (a queue per level?)
 *   - How do you find an order to cancel by id?    (scan? hash map?)
 *   - Who owns each piece of memory, and who frees it?
 */
#include "exchange/book.h"

#include <stdlib.h>

struct OrderBook {
    int todo; /* TODO: replace with your representation */
};

OrderBook *book_create(void)
{
    /* TODO */
    return NULL;
}

void book_destroy(OrderBook *book)
{
    /* TODO */
    (void)book;
}

BookStatus book_submit(OrderBook *book, const Order *order,
                       TradeCallback on_trade, void *ctx, Qty *rested)
{
    /* TODO */
    (void)book; (void)order; (void)on_trade; (void)ctx; (void)rested;
    return BOOK_INVALID;
}

BookStatus book_cancel(OrderBook *book, OrderId id, Qty *cancelled)
{
    /* TODO */
    (void)book; (void)id; (void)cancelled;
    return BOOK_NOT_FOUND;
}

int book_best_bid(const OrderBook *book, Price *price, Qty *qty)
{
    /* TODO */
    (void)book; (void)price; (void)qty;
    return 0;
}

int book_best_ask(const OrderBook *book, Price *price, Qty *qty)
{
    /* TODO */
    (void)book; (void)price; (void)qty;
    return 0;
}

size_t book_order_count(const OrderBook *book)
{
    /* TODO */
    (void)book;
    return 0;
}
