#ifndef HP_JTAG_H
#define HP_JTAG_H
#include <stdint.h>

/* Bitbang JTAG master (ARM JTAG-DP, ADIv5) on HP_JTAG_TCK/TMS/TDI/TDO.
 * nRESET is shared with the SWD transport (HP_SWD_nRESET, S3).
 * Transport primitives (tap reset / IR / DR scans) are exposed so a
 * generic TAP-scan module can be added later without touching this layer. */
void jtag_gpio_init(void);
void jtag_gpio_release(void);
int  jtag_delay_get(void);
void jtag_delay_set(int n);
void jtag_tap_reset(void);
int  jtag_read_idcode(uint32_t *idcode_out);
/* SWD->JTAG switch sequence on the TMS/TCK pads (line reset, 0xE79E,
 * line reset). Only valid when the DP is currently in SWD mode. */
void jtag_switch_from_swd(void);

/* DP/AP access over JTAG-DP. addr/offset are byte offsets. 0 on success. */
int  jtag_dp_read(uint8_t addr, uint32_t *val);
int  jtag_dp_write(uint8_t addr, uint32_t val);
int  jtag_ap_write(uint8_t offset, uint32_t val);
int  jtag_ap_read_raw(uint8_t offset, uint32_t *val);

#endif
