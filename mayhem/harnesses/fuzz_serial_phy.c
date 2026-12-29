/* Serial network PHY: the decoder of the bytes a Luos node receives on its serial link (framing
 * header/size/footer, ping/de-ping, ring buffer wrap, hand-over to the phy layer). The HAL is hardware, so
 * the harness plays the DMA: it hands the bytes to Serial_ReceptionWrite (the layer's own receive entry)
 * in chunks, runs Serial_Loop (what the application's main loop calls), then Luos_Loop.
 *
 * Input: byte 0 = chunk size (1 + b % 64), the rest is the byte stream. */
#include <stdint.h>
#include <stddef.h>
#include "luos_ctx.h"
#include "serial_network.h"
#include "_serial_network.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // Serial_ReceptionWrite asserts rx_size < 512 (the DMA buffer): a HAL never hands over more than it
    // holds, so a stream longer than 400 bytes is not a HAL-valid delivery.
    if (size < 2 || size > 400)
    {
        return -1;
    }
    if (!Ctx_InitSerial())
    {
        return -1;
    }
    size_t chunk = 1 + data[0] % 64;
    size_t pos   = 1;
    while (pos < size)
    {
        size_t n = size - pos < chunk ? size - pos : chunk;
        Serial_ReceptionWrite((uint8_t *)(data + pos), (uint32_t)n);
        pos += n;
        Serial_Loop();
        Luos_Loop();
    }
    return 0;
}
