#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "luos_ctx.h"
#include "luos_utils.h"
#include "robus_network.h"
#include "reception.h"
#include "transmission.h"
#include "_routing_table.h"
#include "gate.h"
#include "pipe_link.h"
#include "data_manager.h"
#include "service.h"
#include "serial_network.h"
#include "_serial_network.h"
#include "serial_network_hal.h"
#include "ws_network.h"
#include "_ws_network.h"
#include "ws_hal.h"

ctx_app_t ctx_apps[3];
extern uint16_t pipe_id;                          // gate/pipe_link.c, no header declares these
extern streaming_channel_t *PipeDirectPutSample;
extern uint32_t LastReceptionDate;
service_t *ctx_gate;

/* Luos_assert is excluded from the library by -DUNIT_TEST (upstream: "can be redefined only for mock
 * testing purpose"). The stock one tries to re-init the node and transmit an assert message, then waits
 * for the hardware: here an assertion is a defect, so abort and let the fuzzer report it. */
void Luos_assert(char *file, uint32_t line)
{
    fprintf(stderr, "Luos_assert: %s:%u\n", file, (unsigned)line);
    abort();
}

static void App_Handler(service_t *service, const msg_t *msg)
{
    for (int i = 0; i < 3; i++)
    {
        if (ctx_apps[i].app == service)
        {
            memcpy(&ctx_apps[i].last_rx_msg, msg, sizeof(header_t) + (msg->header.size > MAX_DATA_MSG_SIZE ? MAX_DATA_MSG_SIZE : msg->header.size));
            ctx_apps[i].rx_count++;
        }
    }
}

typedef enum
{
    PHY_ROBUS_ONLY,
    PHY_SERIAL,
    PHY_WS
} ctx_phy_t;

static bool Ctx_Setup(bool gate, ctx_phy_t phy)
{
    memset(ctx_apps, 0, sizeof(ctx_apps));
    ctx_gate = NULL;
    // Gate state kept in globals across iterations: reset it, each input starts from a fresh gate.
    pipe_id             = 0;
    PipeDirectPutSample = NULL;
    gate_running        = NOT_RUNNING;
    first_conversion    = false;
    LastReceptionDate   = 0;
    Luos_ServicesClear();
    RoutingTB_Erase();
    Luos_Init();
    Robus_Init();
    // Second phy next to Robus: its own state (rx buffer, flags) is reset by its init function.
    if (phy == PHY_SERIAL)
    {
        Serial_Init();
    }
    else if (phy == PHY_WS)
    {
        Ws_Init();
    }
    revision_t revision = {.major = 1, .minor = 0, .build = 0};
    static const char *names[3] = {"Dummy_App_1", "Dummy_App_2", "Dummy_App_3"};
    if (gate)
    {
        // A gate node with one more service. Not more: RTFilter_Alias and RTFilter_Type remove entries with
        // memcpy() on overlapping ranges (routing_table.c:999,1071), hit by any filter that drops an entry
        // having two or more after it, so every JSON command naming a service would abort on a 3-service node.
        Gate_Init(); // creates the gate service and starts the detection, like a gate firmware does
        ctx_gate        = &Service_GetTable()[Service_GetNumber() - 1];
        ctx_apps[0].app = Luos_CreateService(App_Handler, VOID_TYPE, names[0], revision);
    }
    else
    {
        for (int i = 0; i < 3; i++)
        {
            ctx_apps[i].app = Luos_CreateService(App_Handler, VOID_TYPE, names[i], revision);
        }
        Luos_Detect(ctx_apps[0].app);
    }
    uint32_t started = Luos_GetSystick();
    do
    {
        Luos_Loop();
        if (Luos_GetSystick() - started > 10000)
        {
            return false;
        }
    } while (!Luos_IsDetected());
    Luos_Loop();
    if (gate)
    {
        // The gate's pipe lives on another node of the network: the gate only knows its id.
        pipe_id = 99;
    }
    return true;
}

bool Ctx_Init(void)
{
    return Ctx_Setup(false, PHY_ROBUS_ONLY);
}

bool Ctx_InitGate(void)
{
    return Ctx_Setup(true, PHY_ROBUS_ONLY);
}

void Ctx_SendFrame(const uint8_t *frame, uint16_t len, bool with_crc)
{
    for (uint16_t i = 0; i < len; i++)
    {
        volatile uint8_t b = frame[i];
        Recep_data(&b);
    }
    if (with_crc)
    {
        uint16_t crc = ll_crc_compute(frame, len, 0xFFFF);
        volatile uint8_t lo = crc & 0xFF, hi = crc >> 8;
        Recep_data(&lo);
        Recep_data(&hi);
    }
    // End of the frame: the line stays idle, the HAL timeout fires.
    Recep_Timeout();
}

bool Ctx_InitSerial(void)
{
    return Ctx_Setup(false, PHY_SERIAL);
}

bool Ctx_InitWs(void)
{
    return Ctx_Setup(false, PHY_WS);
}

/* The WebSocket HAL is a client of a broker (mongoose, a network library not in the tree): the network
 * layer's own decoder Ws_Reception is what is fuzzed. A HAL's contract: Send transmits the message. */
void WsHAL_Init(void)
{
}
void WsHAL_Loop(void)
{
}
void WsHAL_Send(const uint8_t *data, uint16_t size)
{
    (void)data;
    (void)size;
}

/* The serial HAL is hardware (UART + DMA); the network layer's own decoder is what is fuzzed. The
 * contract the layer expects from a HAL: Send transmits and then calls Serial_TransmissionEnd (TX
 * complete interrupt), the port number identifies the physical port. Nothing is received here: the
 * harness plays the DMA by calling Serial_ReceptionWrite. */
void SerialHAL_Init(uint8_t *rx_buffer, uint32_t buffer_size)
{
    (void)rx_buffer;
    (void)buffer_size;
}
void SerialHAL_Loop(void)
{
}
void SerialHAL_Send(uint8_t *data, uint16_t size)
{
    (void)data;
    (void)size;
    Serial_TransmissionEnd();
}
uint8_t SerialHAL_GetPort(void)
{
    return 0;
}
