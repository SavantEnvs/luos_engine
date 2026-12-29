/* WebSocket network PHY: the decoder of the messages a Luos node receives from the broker, through the
 * layer's own receive entry Ws_Reception (what the HAL calls for every websocket message, with the
 * message's pointer and length: topology ping/end/ok/nok bytes, or a Luos message), then Luos_Loop.
 *
 * Messages that break the HAL contract are skipped (Msg_IsValid).
 *
 * Input: a sequence of websocket messages, each <len:1><len bytes>. Every message is an exact-size heap
 * copy, as the HAL's buffer holds exactly the websocket message. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "luos_ctx.h"
#include "ws_network.h"
#include "_ws_network.h"

/* ping_status (ws_network.c, wait_ack_t): WAITING is 1. */
extern volatile int ping_status;

/* The contract of Ws_Reception's caller (the HAL, one call per websocket message): a message is at most
 * sizeof(msg_t) bytes, and is either a Luos message (header_t or more) or a 1-byte topology code. The
 * broker only sends OK/NOK as the answer to a ping this node sent, and only PING/END/OK/NOK exist.
 * Anything else makes Ws_Reception abort with LUOS_ASSERT (ws_network.c:150,173,193,202), which libFuzzer
 * finds in the first few mutations and Mayhem's 5-iteration smoke test then rejects the whole target. Such
 * messages are skipped here, so the Luos message path and the topology state machine are what is fuzzed. */
static int Msg_IsValid(const uint8_t *buf, size_t len)
{
    if (len > sizeof(msg_t))
    {
        return 0;
    }
    if (len >= sizeof(header_t))
    {
        return 1;
    }
    if (len != 1 || buf[0] > 3)
    {
        return 0;
    }
    return (buf[0] < 2) || (ping_status == 1);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 2)
    {
        return -1;
    }
    if (!Ctx_InitWs())
    {
        return -1;
    }
    size_t pos = 0;
    int msgs   = 0;
    while (pos < size && msgs < 16)
    {
        size_t len = data[pos++];
        if (len > size - pos)
        {
            len = size - pos;
        }
        uint8_t *buf = (uint8_t *)malloc(len ? len : 1);
        memcpy(buf, data + pos, len);
        if (Msg_IsValid(buf, len))
        {
            Ws_Reception(buf, (uint32_t)len);
        }
        free(buf);
        pos += len;
        msgs++;
        Luos_Loop();
    }
    return 0;
}
