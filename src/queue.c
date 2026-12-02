/* queue.c — YOUR bounded blocking queue. Contract: include/exchange/queue.h.
 *
 * The classic recipe: a ring buffer, one mutex, two condition variables
 * ("not empty" and "not full"). Always wait in a while loop, never an if:
 * a woken thread must re-check, because another thread may have got there first.
 */
#include "exchange/queue.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct Queue {
    int todo; /* TODO: replace with your representation */
};

Queue *queue_create(size_t capacity, size_t item_size)
{
    /* TODO */
    (void)capacity; (void)item_size;
    return NULL;
}

void queue_destroy(Queue *q)
{
    /* TODO */
    (void)q;
}

int queue_push(Queue *q, const void *item)
{
    /* TODO */
    (void)q; (void)item;
    return -1;
}

int queue_pop(Queue *q, void *out)
{
    /* TODO */
    (void)q; (void)out;
    return -1;
}

void queue_close(Queue *q)
{
    /* TODO */
    (void)q;
}

size_t queue_size(Queue *q)
{
    /* TODO */
    (void)q;
    return 0;
}
