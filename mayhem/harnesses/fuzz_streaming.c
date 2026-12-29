/* Streaming ring buffer: received streaming messages (Luos_ReceiveStreaming, the network side) and
 * the application reading samples back out (Streaming_GetSample, ...).
 *
 * Input: <data_size:1><ring size in samples:1> then ops, each <op:1><arg:1><payload...>:
 *   op even: Luos_ReceiveStreaming of a message of `arg` data bytes taken from the input (size field = arg)
 *   op%4==1: Streaming_GetSample of 1 + arg%available samples (what a profile reads back, never more than
 *            is available)
 *   op%4==3: arg&1: Streaming_ResetChannel + Streaming_GetAvailableSampleNBUntilEndBuffer; otherwise
 *            Luos_SendStreamingSize of the ring's content to a service of the node (the send side a
 *            profile uses), with the node built once, then Luos_Loop to deliver it.
 * Only the entry point a profile uses (Luos_ReceiveStreaming) and the read side drive the channel; the
 * low-level ring-buffer helpers (Put/Add/Rmv) have LUOS_ASSERT preconditions and are not called directly. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "luos_engine.h"
#include "streaming.h"
#include "luos_ctx.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 4)
    {
        return -1;
    }
    uint8_t data_size = data[0];
    uint32_t nb       = data[1];
    if (data_size == 0 || nb == 0)
    {
        return -1; // Streaming_CreateChannel contract: sizes > 0
    }
    static service_t service;
    static int node_ok = -1;
    if (node_ok < 0)
    {
        node_ok = Ctx_Init() ? 1 : 0; // built once: the send side only needs a node to transmit on
    }
    // Exact-size buffer on the heap-like stack frame: ASan checks the ring buffer bounds.
    uint8_t *ring = (uint8_t *)__builtin_alloca((size_t)data_size * nb);
    uint8_t out[MAX_DATA_MSG_SIZE + 256 * 8];
    streaming_channel_t stream = Streaming_CreateChannel(ring, nb, data_size);
    size_t pos                 = 2;
    while (pos + 2 <= size)
    {
        uint8_t op  = data[pos++];
        uint8_t arg = data[pos++];
        if ((op & 1) == 0)
        {
            msg_t msg;
            memset(&msg, 0, sizeof(msg));
            msg.header.size = arg;
            size_t n        = size - pos < arg ? size - pos : arg;
            memcpy(msg.data, data + pos, n < MAX_DATA_MSG_SIZE ? n : MAX_DATA_MSG_SIZE);
            pos += n;
            Luos_ReceiveStreaming(&service, &msg, &stream);
        }
        else if ((op & 3) == 3)
        {
            if (arg & 1)
            {
                Streaming_ResetChannel(&stream);
                Streaming_GetAvailableSampleNBUntilEndBuffer(&stream);
            }
            else if (node_ok == 1)
            {
                msg_t out_msg;
                memset(&out_msg, 0, sizeof(out_msg));
                out_msg.header.target_mode = SERVICEID;
                out_msg.header.target      = ctx_apps[1].app->id;
                out_msg.header.cmd         = 1;
                Luos_SendStreamingSize(ctx_apps[0].app, &out_msg, &stream, 1 + arg % 64);
                Luos_Loop();
            }
        }
        else
        {
            uint32_t avail = Streaming_GetAvailableSampleNB(&stream);
            if (avail > 0)
            {
                uint32_t want = 1 + arg % avail;
                if (want * data_size <= sizeof(out))
                {
                    Streaming_GetSample(&stream, out, want);
                }
            }
        }
    }
    return 0;
}
