/* Shared host context for the harnesses and the selftest: a Luos node (STUB HAL) with three services
 * that has run its detection, the same scenario upstream's unit tests build (test/_resources/Scenarios). */
#ifndef LUOS_CTX_H
#define LUOS_CTX_H

#include <stdint.h>
#include <stdbool.h>
#include "luos_engine.h"

typedef struct
{
    service_t *app;
    msg_t last_rx_msg;
    uint32_t rx_count;
} ctx_app_t;

extern ctx_app_t ctx_apps[3];

// Reset and rebuild the node. Returns false when the detection did not complete.
bool Ctx_Init(void);
// Same, plus a pipe-type service and the gate service next to the three apps, with the gate connected to
// the pipe (what the gate does once the network is detected). The gate is returned in ctx_gate.
bool Ctx_InitGate(void);
extern service_t *ctx_gate;
// Same as Ctx_Init, with the serial network phy created next to Robus (its HAL is stubbed in luos_ctx.c).
bool Ctx_InitSerial(void);
// Same, with the WebSocket network phy next to Robus (HAL stubbed in luos_ctx.c).
bool Ctx_InitWs(void);
// Feed one Robus frame (header + data, CRC appended when with_crc) through the reception state machine
// byte by byte, then signal the end of the reception like the line timeout does.
void Ctx_SendFrame(const uint8_t *frame, uint16_t len, bool with_crc);

#endif
