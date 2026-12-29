/* Known-answer functional test of the Luos node: runs on the host (STUB HAL) with the project's
 * normal flags. Delivers real Robus frames through Recep_data and asserts what the services receive. */
#include <stdio.h>
#include <string.h>
#include "luos_ctx.h"
#include "_routing_table.h"
#include "robus_network.h"
#include "transmission.h"

static int passed, failed;
#define DUMP_UNUSED(i) printf("  app%d: count=%u cmd=%u size=%u src=%u\n", i, (unsigned)ctx_apps[i].rx_count, ctx_apps[i].last_rx_msg.header.cmd, ctx_apps[i].last_rx_msg.header.size, ctx_apps[i].last_rx_msg.header.source)
#define CHECK(name, cond)                                      \
    do                                                         \
    {                                                          \
        if (cond)                                              \
        {                                                      \
            passed++;                                          \
            printf("PASS %s\n", name);                         \
        }                                                      \
        else                                                   \
        {                                                      \
            failed++;                                          \
            printf("FAIL %s (line %d)\n", name, __LINE__);     \
        }                                                      \
    } while (0)

static void make_frame(uint8_t *buf, uint16_t target, target_mode_t mode, uint16_t source, uint8_t cmd, const char *payload, uint16_t size)
{
    header_t h;
    memset(&h, 0, sizeof(h));
    h.config      = 0;
    h.target      = target;
    h.target_mode = mode;
    h.source      = source;
    h.cmd         = cmd;
    h.size        = size;
    memcpy(buf, h.unmap, sizeof(header_t));
    memcpy(buf + sizeof(header_t), payload, size);
}

int main(void)
{
    uint8_t frame[sizeof(header_t) + 16];

    CHECK("detection completes", Ctx_Init());
    search_result_t result;
    RTFilter_Reset(&result);
    CHECK("three services detected", result.result_nbr == 3);
    uint16_t id1 = ctx_apps[0].app->id;
    uint16_t id2 = ctx_apps[1].app->id;
    uint16_t id3 = ctx_apps[2].app->id;
    CHECK("service ids are 1,2,3", id1 == 1 && id2 == 2 && id3 == 3);

    // Detection traffic was delivered to the services too: start counting from here.
    for (int i = 0; i < 3; i++)
    {
        ctx_apps[i].rx_count = 0;
        memset(&ctx_apps[i].last_rx_msg, 0, sizeof(msg_t));
    }
    // A unicast from a source that is not a known remote service is not kept by the Robus phy.
    make_frame(frame, id2, SERVICEID, 100, 128, "LUOS", 4);
    Ctx_SendFrame(frame, sizeof(header_t) + 4, true);
    Luos_Loop();
    CHECK("unicast from unknown source is dropped", ctx_apps[0].rx_count == 0 && ctx_apps[1].rx_count == 0 && ctx_apps[2].rx_count == 0);

    // Broadcast reaches every service, with the exact header and payload.
    make_frame(frame, BROADCAST_VAL, BROADCAST, 100, 129, "ALL", 3);
    Ctx_SendFrame(frame, sizeof(header_t) + 3, true);
    Luos_Loop();
    CHECK("broadcast reaches all services", ctx_apps[0].rx_count == 1 && ctx_apps[1].rx_count == 1 && ctx_apps[2].rx_count == 1);
    CHECK("broadcast size", ctx_apps[1].last_rx_msg.header.size == 3);
    CHECK("broadcast cmd", ctx_apps[1].last_rx_msg.header.cmd == 129);
    CHECK("broadcast source", ctx_apps[1].last_rx_msg.header.source == 100);
    CHECK("broadcast payload", memcmp(ctx_apps[2].last_rx_msg.data, "ALL", 3) == 0);

    // A frame whose CRC is missing/wrong is dropped.
    make_frame(frame, BROADCAST_VAL, BROADCAST, 100, 130, "BAD", 3);
    Ctx_SendFrame(frame, sizeof(header_t) + 3, false);
    Luos_Loop();
    CHECK("frame without valid CRC is dropped", ctx_apps[0].rx_count == 1 && ctx_apps[0].last_rx_msg.header.cmd == 129);

    // Type targeting reaches the services of that type only.
    make_frame(frame, VOID_TYPE, TYPE, 100, 131, "TY", 2);
    Ctx_SendFrame(frame, sizeof(header_t) + 2, true);
    Luos_Loop();
    CHECK("type message reaches services of the type", ctx_apps[0].rx_count == 2 && ctx_apps[1].rx_count == 2 && ctx_apps[2].rx_count == 2);
    CHECK("type message payload", memcmp(ctx_apps[0].last_rx_msg.data, "TY", 2) == 0 && ctx_apps[0].last_rx_msg.header.cmd == 131);
    make_frame(frame, VOID_TYPE + 1, TYPE, 100, 132, "NO", 2);
    Ctx_SendFrame(frame, sizeof(header_t) + 2, true);
    Luos_Loop();
    CHECK("type message of another type is not delivered", ctx_apps[0].rx_count == 2 && ctx_apps[1].rx_count == 2 && ctx_apps[2].rx_count == 2);

    // CRC known answer (Luos CRC16, seed 0xFFFF, poly 0x0007).
    CHECK("crc known answer", ll_crc_compute((const uint8_t *)"123456789", 9, 0xFFFF) == 0x329c);

    printf("SUMMARY passed=%d failed=%d\n", passed, failed);
    return failed ? 1 : 0;
}
