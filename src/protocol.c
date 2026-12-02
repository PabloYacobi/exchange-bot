/* protocol.c — YOUR encoder/decoder. Byte layout: README.md, section 5.
 *
 * Write two small helpers first and use them everywhere:
 *     static void     put_u32(uint8_t *p, uint32_t v);  // big-endian
 *     static uint32_t get_u32(const uint8_t *p);
 * Shifts and masks (Session 12), not htonl + memcpy of a struct.
 */
#include "exchange/protocol.h"

#include <string.h>

int msg_encode(const Message *m, uint8_t out[MSG_SIZE])
{
    /* TODO */
    (void)m; (void)out;
    return -1;
}

int msg_decode(const uint8_t in[MSG_SIZE], Message *m)
{
    /* TODO */
    (void)in; (void)m;
    return -1;
}
