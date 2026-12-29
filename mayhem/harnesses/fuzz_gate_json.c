/* Gate service: the JSON commands a host sends to a Luos gate over its serial/USB pipe, through the
 * gate's own entry point Convert_DataToMsg (JSON -> Luos messages for the named services).
 * The input is the JSON text as the gate's receive buffer holds it: a NUL-terminated string. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "luos_ctx.h"
#include "convert.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size == 0)
    {
        return -1;
    }
    if (!Ctx_InitGate())
    {
        return -1;
    }
    // Exact-size heap copy (+ NUL) so ASan sees any read past the string.
    char *json = (char *)malloc(size + 1);
    memcpy(json, data, size);
    json[size] = '\0';
    Convert_DataToMsg(ctx_gate, json);
    Luos_Loop();
    free(json);
    return 0;
}
