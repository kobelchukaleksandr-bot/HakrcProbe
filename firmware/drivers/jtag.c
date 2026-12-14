/*
 * Bitbang JTAG master (ARM JTAG-DP per ADIv5) for HakrcProbe.
 * Pins (servo pads): TCK=S4 (PB1), TMS=S5 (PC8), TDI=S6 (PC9), TDO=S7 (PB10).
 * Target debug pins on STM32F4: TCK=PA14, TMS/SWDIO=PA13, TDI=PA15, TDO/SWO=PB3.
 * Written from the JTAG (IEEE 1149.1 TAP) and ADIv5 JTAG-DP specifications:
 *   IR: DPACC=0xA, APACC=0xB, ABORT=0x8, IDCODE=0xE (4-bit, LSB first)
 *   DR (DPACC/APACC): 35 bits -- TDI: RnW, A[3:2], data[31:0];
 *                     TDO: ACK[2:0] (WAIT=1, FAULT=2, OK=4), data[31:0]
 *   DR (IDCODE): 32 bits.
 * TCK idles low; TDI/TMS are set up while TCK is low, TDO is sampled in the
 * low phase before the rising edge (target shifts TDO out on falling edges).
 */
#include "jtag.h"
#include "swd.h" /* swd_target_reset, shared nRESET */
#include "stm32f405.h"
#include "board.h"
#include "gpio.h"
#include "hp_os.h"

static int jtag_delay_val = 8;
int jtag_delay_get(void) { return jtag_delay_val; }
void jtag_delay_set(int n)
{
    if (n < 2) n = 2;
    if (n > 80) n = 80;
    jtag_delay_val = n;
}

#define JTAG_ACK_WAIT  1U
#define JTAG_ACK_FAULT 2U
#define JTAG_ACK_OK    4U

#define IR_DPACC  0xAU
#define IR_APACC  0xBU
#define IR_ABORT  0x8U
#define IR_IDCODE 0xEU

static hp_pin_t pin_tck, pin_tms, pin_tdi, pin_tdo, pin_ntrst;

void jtag_gpio_init(void)
{
    pin_tck = hp_gpio_pin_fast(HP_JTAG_TCK);
    pin_tms = hp_gpio_pin_fast(HP_JTAG_TMS);
    pin_tdi = hp_gpio_pin_fast(HP_JTAG_TDI);
    pin_tdo = hp_gpio_pin_fast(HP_JTAG_TDO);
    pin_ntrst = hp_gpio_pin_fast(HP_JTAG_nTRST);
    hp_gpio_init_pin(HP_JTAG_TCK, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_gpio_init_pin(HP_JTAG_TMS, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_gpio_init_pin(HP_JTAG_TDI, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_gpio_init_pin(HP_JTAG_TDO, HP_GPIO_IN, HP_PUPD_UP, 0); /* pull-up: idle reads 1 */
    hp_gpio_init_pin(HP_JTAG_nTRST, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_pin_write(&pin_ntrst, 1); /* NJTRST inactive (high) */
    hp_pin_write(&pin_tck, 0); /* idle low */
    hp_pin_write(&pin_tms, 1);
    hp_pin_write(&pin_tdi, 1);
    /* Tri-state the SWD pins so they cannot fight the shared target
     * PA13/PA14 pads while JTAG drives them as TMS/TCK from S5/S4. */
    {
        hp_pin_t swd_clk = hp_gpio_pin_fast(HP_SWD_CLK);
        hp_pin_t swd_io = hp_gpio_pin_fast(HP_SWD_IO);
        hp_pin_dir(&swd_clk, 0);
        hp_pin_dir(&swd_io, 0);
    }
}

void jtag_gpio_release(void)
{
    hp_pin_t p;
    p = hp_gpio_pin_fast(HP_JTAG_TCK);   hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_JTAG_TMS);   hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_JTAG_TDI);   hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_JTAG_TDO);   hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_JTAG_nTRST); hp_pin_dir(&p, 0);
}

static void jtag_delay(void)
{
    for (volatile int i = 0; i < jtag_delay_val; i++) {}
}

/* One TCK cycle: set TMS/TDI with TCK low, sample TDO, pulse TCK high->low. */
static void jtag_clock(int tms, int tdi, int *tdo_out)
{
    hp_pin_write(&pin_tms, tms);
    hp_pin_write(&pin_tdi, tdi);
    jtag_delay();
    if (tdo_out != 0) *tdo_out = hp_pin_read(&pin_tdo);
    hp_pin_write(&pin_tck, 1);
    jtag_delay();
    hp_pin_write(&pin_tck, 0);
    jtag_delay();
}

static void jtag_tms(int tms)
{
    int dummy = 0;
    jtag_clock(tms, 1, &dummy);
}

void jtag_tap_reset(void)
{
    /* Optional async TAP reset via NJTRST (some targets need it high to
     * leave reset at all; a short low pulse guarantees TLR). */
    hp_pin_write(&pin_ntrst, 0);
    hp_delay_ms(1);
    hp_pin_write(&pin_ntrst, 1);
    /* TMS=1 for >=5 clocks forces Test-Logic-Reset from any state. */
    for (int i = 0; i < 6; i++) jtag_tms(1);
    jtag_tms(0); /* -> Run-Test/Idle */
}

/* From Run-Test/Idle: enter Shift-IR, scan len bits LSB-first, land back in RTI. */
static void jtag_scan_ir(uint32_t value, int len)
{
    jtag_tms(1); /* Select-DR */
    jtag_tms(1); /* Select-IR */
    jtag_tms(0); /* Capture-IR */
    jtag_tms(0); /* Shift-IR */
    for (int i = 0; i < len; i++) {
        int bit = (int)((value >> i) & 1U);
        int tms = (i == len - 1) ? 1 : 0; /* last bit -> Exit1-IR */
        int dummy = 0;
        jtag_clock(tms, bit, &dummy);
    }
    jtag_tms(1); /* Update-IR */
    jtag_tms(0); /* RTI */
}

/* From Run-Test/Idle: enter Shift-DR, scan len bits LSB-first (tx bit i in,
 * rx bit i out simultaneously), land back in RTI. */
static void jtag_scan_dr(uint64_t tx, int len, uint64_t *rx_out)
{
    uint64_t rx = 0;
    jtag_tms(0); /* Capture-DR */
    jtag_tms(0); /* Shift-DR */
    for (int i = 0; i < len; i++) {
        int bit = (int)((tx >> i) & 1ULL);
        int tms = (i == len - 1) ? 1 : 0; /* last bit -> Exit1-DR */
        int tdo = 0;
        jtag_clock(tms, bit, &tdo);
        if (tdo) rx |= (1ULL << i);
    }
    jtag_tms(1); /* Update-DR */
    jtag_tms(0); /* RTI */
    if (rx_out != 0) *rx_out = rx;
}

void jtag_switch_from_swd(void)
{
    int dummy = 0;
    /* Line reset: TMS=1 for >=50 TCK cycles (SWDIO/SWCLK interpretation). */
    for (int i = 0; i < 64; i++) jtag_clock(1, 1, &dummy);
    /* Switch sequence 0xE79E, LSB first, on TMS. */
    uint32_t seq = 0xE79EU;
    for (int i = 0; i < 16; i++) jtag_clock((int)((seq >> i) & 1U), 1, &dummy);
    for (int i = 0; i < 64; i++) jtag_clock(1, 1, &dummy);
}

int jtag_read_idcode(uint32_t *idcode_out)
{
    uint64_t rx = 0;
    jtag_scan_ir(IR_IDCODE, 4);
    jtag_scan_dr(0, 32, &rx);
    if (idcode_out != 0) *idcode_out = (uint32_t)rx;
    return 0;
}

/* One DPACC/APACC transaction, no retry. Returns JTAG ACK value. */
static uint32_t jtag_transfer_once(uint32_t apndp, uint32_t rnw,
                                   uint32_t addr_nibble, uint32_t *data)
{
    uint64_t tx = (uint64_t)(rnw & 1U) |
                  ((uint64_t)(addr_nibble & 3U) << 1) |
                  ((uint64_t)(rnw ? 0U : *data) << 3);
    uint64_t rx = 0;
    jtag_scan_ir(apndp ? IR_APACC : IR_DPACC, 4);
    jtag_scan_dr(tx, 35, &rx);
    uint32_t ack = (uint32_t)(rx & 7ULL);
    if (ack == JTAG_ACK_OK && rnw) *data = (uint32_t)(rx >> 3);
    return ack;
}

static int jtag_transfer(uint32_t apndp, uint32_t rnw,
                         uint32_t addr_nibble, uint32_t *data)
{
    int fault_retried = 0;
    for (uint32_t attempt = 0; attempt < 100U; attempt++) {
        uint32_t ack = jtag_transfer_once(apndp, rnw, addr_nibble, data);
        swd_stats_note_jtag_ack(ack);
        if (ack == JTAG_ACK_OK) return 0;
        if (ack == JTAG_ACK_WAIT) continue;
        if (ack == JTAG_ACK_FAULT) {
            /* Clear sticky errors: ABORT (DP addr 0, write 0x1E), retry once. */
            uint32_t dummy = 0x1EU;
            (void)jtag_transfer_once(0, 0, 0, &dummy);
            if (!fault_retried) { fault_retried = 1; continue; }
            return -1;
        }
        /* Invalid ACK: likely too-fast bitbang for this target/wiring --
         * back the delay off and retry (capped). */
        if (jtag_delay_val < 40) jtag_delay_val += 2;
    }
    return -1;
}

int jtag_dp_read(uint8_t addr, uint32_t *val)
{
    return jtag_transfer(0, 1, (uint32_t)((addr >> 2) & 3U), val);
}
int jtag_dp_write(uint8_t addr, uint32_t val)
{
    uint32_t v = val;
    return jtag_transfer(0, 0, (uint32_t)((addr >> 2) & 3U), &v);
}
int jtag_ap_write(uint8_t offset, uint32_t val)
{
    uint32_t v = val;
    return jtag_transfer(1, 0, (uint32_t)((offset >> 2) & 3U), &v);
}
int jtag_ap_read_raw(uint8_t offset, uint32_t *val)
{
    return jtag_transfer(1, 1, (uint32_t)((offset >> 2) & 3U), val);
}
