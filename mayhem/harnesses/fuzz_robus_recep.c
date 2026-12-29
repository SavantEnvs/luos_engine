/* Robus reception: the bytes a Luos node receives on its UART, through the real entry point
 * (Recep_data, what the HAL calls for every received byte), then Luos_Loop to dispatch the messages.
 *
 * Input: byte 0 = flags (bit0: append the correct CRC, as a well-behaved sender does; clear: raw bytes,
 * exercises the CRC-failure path). The rest is a sequence of frames: <len:1><len bytes of header+data>.
 * Each frame is delivered byte by byte, followed by the line timeout. */
#include <stdint.h>
#include <stddef.h>
#include "luos_ctx.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 2)
    {
        return -1;
    }
    if (!Ctx_Init())
    {
        return -1;
    }
    bool with_crc = data[0] & 1;
    size_t pos    = 1;
    int frames    = 0;
    while (pos < size && frames < 16)
    {
        size_t len = data[pos++];
        if (len > size - pos)
        {
            len = size - pos;
        }
        Ctx_SendFrame(data + pos, (uint16_t)len, with_crc);
        pos += len;
        frames++;
        Luos_Loop();
    }
    return 0;
}
