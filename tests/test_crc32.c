/* Host unit test for firmware/core/crc32.h (IEEE CRC-32). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../firmware/core/crc32.h"

int main(void)
{
    const char *digits = "123456789";
    uint32_t crc = hp_crc32_update(0, (const uint8_t *)digits, 0);
    if (crc != 0U) { printf("empty: got %08x want 00000000\n", crc); return 1; }
    crc = hp_crc32_update(0, (const uint8_t *)digits, 9);
    if (crc != 0xCBF43926UL) { printf("123456789: got %08x want cbf43926\n", crc); return 1; }
    /* Chunked update must match one-shot. */
    uint32_t c2 = hp_crc32_update(0, (const uint8_t *)digits, 4);
    c2 = hp_crc32_update(c2, (const uint8_t *)digits + 4, 5);
    if (c2 != crc) { printf("chunked: got %08x want %08x\n", c2, crc); return 1; }
    printf("crc32 OK\n");
    return 0;
}
