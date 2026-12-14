#ifndef HP_SWD_H
#define HP_SWD_H
#include <stdint.h>

/* Bitbang debug transports (ADIv5): SWD on HP_SWD_CLK/IO/nRESET and
 * JTAG-DP on HP_JTAG_TCK/TMS/TDI/TDO (shared nRESET). 3.3V logic.
 * One transport is active at a time; DP/AP access below dispatches to it. */
void swd_gpio_init(void);
void swd_gpio_release(void);
void swd_target_reset(int asserted);

void swd_set_transport_jtag(int use_jtag);
int  swd_transport_is_jtag(void);

/* Transport connect: reset pulse, IDCODE read (SWD: line reset + SWJ
 * activation + DPIDR; JTAG: TAP reset + IDCODE scan), DP power-up. 0 = ok. */
int  swd_connect(uint32_t *dpidr_out);

uint32_t swd_last_ack_get(void);

/* Transaction statistics (both transports), snapshot order:
 * [0]=ok [1]=wait [2]=fault [3]=parity/invalid [4]=retries. */
void swd_stats_snapshot(uint32_t out[5]);
void swd_stats_reset(void);
void swd_stats_note_jtag_ack(uint32_t ack); /* called by JTAG layer */

/* Runtime bitbang half-cycle delay (loop iterations), 2..80. */
int  swd_delay_get(void);
void swd_delay_set(int n);

/* DP/AP register access. addr/offset are byte offsets. 0 on success, <0 on error. */
int  swd_dp_read(uint8_t addr, uint32_t *val);
int  swd_dp_write(uint8_t addr, uint32_t val);
int  swd_ap_write(uint8_t apsel, uint8_t offset, uint32_t val);
/* Single AP read transaction (pipelined: returns previous request's data). */
int  swd_ap_read_raw(uint8_t apsel, uint8_t offset, uint32_t *val);
/* Posted-read-correct AP read (performs the dummy read internally). */
int  swd_ap_read(uint8_t apsel, uint8_t offset, uint32_t *val);

#endif
