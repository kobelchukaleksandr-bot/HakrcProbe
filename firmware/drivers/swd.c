/*
 * Bitbang SWD master (ADIv5 SWJ-DP) for HakrcProbe.
 * Pins (servo pads): SWCLK=S1 (PB7), SWDIO=S2 (PB6), nRESET=S3 (PB0).
 * Written from the SWD protocol specification (request/turnaround/ACK/data
 * phases, JTAG-to-SWD activation 0xE79E LSB-first, line reset >=50 cycles).
 */
#include "swd.h"
#include "jtag.h"
#include "stm32f405.h"
#include "board.h"
#include "gpio.h"
#include "hp_os.h"

static int swd_delay_val = 8;
int swd_delay_get(void) { return swd_delay_val; }
void swd_delay_set(int n)
{
    if (n < 2) n = 2;
    if (n > 80) n = 80;
    swd_delay_val = n;
}
#define ACK_OK    1U
#define ACK_WAIT  2U
#define ACK_FAULT 4U
#define ACK_PARITY_ERR 8U

/* Transport selection: 0 = SWD, 1 = JTAG-DP (shared DP/AP API below). */
static int transport_jtag;
void swd_set_transport_jtag(int use_jtag) { transport_jtag = use_jtag ? 1 : 0; }
int  swd_transport_is_jtag(void) { return transport_jtag; }

/* Transaction statistics: [ok, wait, fault, parity/invalid, retries]. */
static uint32_t swd_stat[5];
void swd_stats_snapshot(uint32_t out[5])
{
    for (int i = 0; i < 5; i++) out[i] = swd_stat[i];
}
void swd_stats_reset(void)
{
    for (int i = 0; i < 5; i++) swd_stat[i] = 0;
}
void swd_stats_note_jtag_ack(uint32_t ack)
{
    if (ack == 4U) swd_stat[0]++;
    else if (ack == 1U) { swd_stat[1]++; swd_stat[4]++; }
    else if (ack == 2U) { swd_stat[2]++; swd_stat[4]++; }
    else swd_stat[3]++;
}

static void swd_delay(void)
{
    for (volatile int i = 0; i < swd_delay_val; i++) {}
}

/* Fast pin handles (resolved once; per-bit access is direct BSRR/IDR). */
static hp_pin_t pin_clk, pin_io, pin_nreset;

static void dio_output(void) { hp_pin_dir(&pin_io, 1); }
static void dio_input(void)  { hp_pin_dir(&pin_io, 0); }

void swd_gpio_init(void)
{
    pin_clk = hp_gpio_pin_fast(HP_SWD_CLK);
    pin_io = hp_gpio_pin_fast(HP_SWD_IO);
    pin_nreset = hp_gpio_pin_fast(HP_SWD_nRESET);
    hp_gpio_init_pin(HP_SWD_CLK, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_pin_write(&pin_clk, 1); /* idle high (CMSIS macro convention) */
    hp_gpio_init_pin(HP_SWD_IO, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_pin_write(&pin_io, 1);
    hp_gpio_init_pin(HP_SWD_nRESET, HP_GPIO_OUT, HP_PUPD_NONE, 0);
    hp_pin_write(&pin_nreset, 1); /* deasserted */
    /* Tri-state JTAG pins: their jumpers may still be attached to the same
     * target pads (PA14/PA13) and must not fight the SWD lines. */
    {
        hp_pin_t jt[5];
        jt[0] = hp_gpio_pin_fast(HP_JTAG_TCK);
        jt[1] = hp_gpio_pin_fast(HP_JTAG_TMS);
        jt[2] = hp_gpio_pin_fast(HP_JTAG_TDI);
        jt[3] = hp_gpio_pin_fast(HP_JTAG_TDO);
        jt[4] = hp_gpio_pin_fast(HP_JTAG_nTRST);
        for (int i = 0; i < 5; i++) hp_pin_dir(&jt[i], 0);
    }
}

void swd_gpio_release(void)
{
    /* Release SWD bus: inputs, no pull (external target owns lines). */
    hp_pin_t p;
    p = hp_gpio_pin_fast(HP_SWD_CLK);    hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_SWD_IO);     hp_pin_dir(&p, 0);
    p = hp_gpio_pin_fast(HP_SWD_nRESET); hp_pin_dir(&p, 0);
}

void swd_target_reset(int asserted)
{
    hp_pin_write(&pin_nreset, asserted ? 0 : 1);
}

/* Bitbang primitives follow the CMSIS-DAP reference macro semantics:
 * clock idles HIGH between macros, read bits are sampled in the low phase
 * (target changes SWDIO on the falling edge), write bits are set up while
 * the clock is high then clocked low->high (target samples on rising). */
static void clock_cycle(void)
{
    hp_pin_write(&pin_clk, 0);
    swd_delay();
    hp_pin_write(&pin_clk, 1);
    swd_delay();
}

static void write_bit(uint32_t bit)
{
    hp_pin_write(&pin_io, bit ? 1 : 0);
    hp_pin_write(&pin_clk, 0);
    swd_delay();
    hp_pin_write(&pin_clk, 1);
    swd_delay();
}

static uint32_t read_bit(void)
{
    hp_pin_write(&pin_clk, 0);
    swd_delay();
    uint32_t bit = (uint32_t)hp_pin_read(&pin_io);
    hp_pin_write(&pin_clk, 1);
    swd_delay();
    return bit;
}

static void line_idle(uint32_t cycles)
{
    dio_output();
    hp_pin_write(&pin_io, 0);
    for (uint32_t i = 0; i < cycles; i++) clock_cycle();
    hp_pin_write(&pin_io, 1);
}

static void line_reset_swd(void)
{
    dio_output();
    hp_pin_write(&pin_io, 1);
    for (uint32_t i = 0; i < 64U; i++) clock_cycle();
}

static uint32_t parity_bit(uint32_t v)
{
    v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v &= 0xFU;
    return (uint32_t)((0x6996U >> v) & 1U); /* odd parity of low 4 bits */
}

/* One SWD transaction. Returns ACK code (OK/WAIT/FAULT/PARITY_ERR/other). */
static uint32_t swd_transfer_once(uint32_t apndp, uint32_t rnw,
                                  uint32_t addr_nibble, uint32_t *data)
{
    uint32_t a2 = (addr_nibble >> 0) & 1U; /* A[2] */
    uint32_t a3 = (addr_nibble >> 1) & 1U; /* A[3] */
    uint32_t par = parity_bit((apndp << 3) | (rnw << 2) |
                              (a3 << 1) | a2); /* bits 1..4 of request */
    uint32_t req = 1U | (apndp << 1) | (rnw << 2) | (a2 << 3) | (a3 << 4) |
                   (par << 5) | (1U << 7); /* start, stop=0, park=1 */

    dio_output();
    for (uint32_t i = 0; i < 8U; i++) write_bit((req >> i) & 1U);

    /* Turnaround (1 cycle) with SWDIO released, then ACK bits. */
    dio_input();
    clock_cycle();
    uint32_t ack = 0;
    for (uint32_t i = 0; i < 3U; i++) ack |= read_bit() << i;

    if (ack != ACK_OK) {
        clock_cycle(); /* turnaround back */
        line_idle(4);
        return ack;
    }

    if (rnw) {
        uint32_t v = 0;
        for (uint32_t i = 0; i < 32U; i++) v |= read_bit() << i;
        uint32_t pbit = read_bit();
        clock_cycle(); /* turnaround */
        dio_output();
        line_idle(4);
        if (parity_bit(v) != pbit) return ACK_PARITY_ERR;
        *data = v;
        return ACK_OK;
    }

    /* Write: turnaround cycle (still released), enable output, send data. */
    clock_cycle();
    dio_output();
    uint32_t v = *data;
    for (uint32_t i = 0; i < 32U; i++) write_bit((v >> i) & 1U);
    write_bit(parity_bit(v));
    line_idle(4);
    return ACK_OK;
}

static uint32_t swd_last_ack;
static int swd_trace;
uint32_t swd_last_ack_get(void) { return swd_last_ack; }

static int swd_transfer(uint32_t apndp, uint32_t rnw,
                        uint32_t addr_nibble, uint32_t *data)
{
    int fault_retried = 0;
    for (uint32_t attempt = 0; attempt < 100U; attempt++) {
        uint32_t ack = swd_transfer_once(apndp, rnw, addr_nibble, data);
        swd_last_ack = ack;
        if (ack == ACK_OK) { swd_stat[0]++; return 0; }
        if (ack == ACK_WAIT) { swd_stat[1]++; swd_stat[4]++; continue; }
        if (ack == ACK_FAULT) {
            swd_stat[2]++; swd_stat[4]++;
            /* Clear sticky errors: ABORT (DP addr 0, write 0x1E), retry once. */
            uint32_t dummy = 0x1EU;
            (void)swd_transfer_once(0, 0, 0, &dummy);
            if (!fault_retried) { fault_retried = 1; continue; }
            return -1;
        }
        swd_stat[3]++; swd_stat[4]++; /* parity error or invalid ACK */
        /* Too fast for this target/wiring: back off and retry (capped). */
        if (swd_delay_val < 40) swd_delay_val += 2;
    }
    return -1;
}

int swd_dp_read(uint8_t addr, uint32_t *val)
{
    if (transport_jtag) return jtag_dp_read(addr, val);
    return swd_transfer(0, 1, (uint32_t)((addr >> 2) & 3U), val);
}
int swd_dp_write(uint8_t addr, uint32_t val)
{
    if (transport_jtag) return jtag_dp_write(addr, val);
    uint32_t v = val;
    return swd_transfer(0, 0, (uint32_t)((addr >> 2) & 3U), &v);
}

static uint32_t select_cache = 0xFFFFFFFFUL;

static int swd_ap_select(uint8_t apsel, uint8_t offset)
{
    uint32_t sel = ((uint32_t)apsel << 24) | (((uint32_t)(offset >> 4) & 0xFU) << 4);
    if (sel == select_cache) return 0;
    int r = swd_dp_write(0x08, sel);
    if (r == 0) select_cache = sel;
    return r;
}

int swd_ap_write(uint8_t apsel, uint8_t offset, uint32_t val)
{
    if (swd_ap_select(apsel, offset) != 0) return -1;
    if (transport_jtag) return jtag_ap_write(offset, val);
    uint32_t v = val;
    return swd_transfer(1, 0, (uint32_t)((offset >> 2) & 3U), &v);
}

int swd_ap_read_raw(uint8_t apsel, uint8_t offset, uint32_t *val)
{
    if (swd_ap_select(apsel, offset) != 0) return -1;
    if (transport_jtag) return jtag_ap_read_raw(offset, val);
    return swd_transfer(1, 1, (uint32_t)((offset >> 2) & 3U), val);
}

int swd_ap_read(uint8_t apsel, uint8_t offset, uint32_t *val)
{
    uint32_t dummy = 0;
    if (swd_ap_read_raw(apsel, offset, &dummy) != 0) return -1;
    return swd_ap_read_raw(apsel, offset, val);
}

int swd_connect(uint32_t *dpidr_out)
{
    /* Reset target, then activate the selected transport and read IDCODE. */
    swd_target_reset(1);
    hp_delay_ms(10);
    swd_target_reset(0);
    hp_delay_ms(20);

    select_cache = 0xFFFFFFFFUL;
    uint32_t idcode = 0;
    if (transport_jtag) {
        jtag_tap_reset();
        if (jtag_read_idcode(&idcode) != 0 || idcode == 0 || idcode == 0xFFFFFFFFUL) {
            hp_log("[jtag] IDCODE try1=%08x\n", (unsigned)idcode);
            /* DP may still be in SWD mode (previous SWD session): switch
             * it to JTAG via the switch sequence and retry once. */
            jtag_switch_from_swd();
            jtag_tap_reset();
            if (jtag_read_idcode(&idcode) != 0 || idcode == 0 || idcode == 0xFFFFFFFFUL) {
                hp_log("[jtag] IDCODE try2=%08x\n", (unsigned)idcode);
                return -1;
            }
        }
    } else {
        /* SWJ-DP activation into SWD mode; first transaction is DPIDR read. */
        line_reset_swd();
        dio_output();
        uint32_t seq = 0xE79EU;
        for (uint32_t i = 0; i < 16U; i++) write_bit((seq >> i) & 1U);
        line_reset_swd();
        line_idle(4);
        dio_input();
        swd_trace = 1;
        int rd = swd_dp_read(0x00, &idcode);
        swd_trace = 0;
        if (rd != 0 || idcode == 0) return -1;
    }
    if (dpidr_out != 0) *dpidr_out = idcode;

    /* Power cycle DP domains (BMP-style): requests off, wait acks low,
     * then requests on. This also resets AP internal state. */
    (void)swd_dp_write(0x00, 0x1EU); /* ABORT: clear sticky errors */
    if (swd_dp_write(0x04, 0) != 0) return -1;
    for (uint32_t i = 0; i < 1000U; i++) {
        uint32_t cs = 0;
        if (swd_dp_read(0x04, &cs) != 0) return -1;
        if ((cs & 0xA0000000UL) == 0) break;
    }
    if (swd_dp_write(0x04, (1UL << 30) | (1UL << 28)) != 0) return -1;
    uint32_t cs_last = 0;
    for (uint32_t i = 0; i < 5000U; i++) {
        uint32_t cs = 0;
        if (swd_dp_read(0x04, &cs) != 0) return -1;
        cs_last = cs;
        if ((cs & 0xA0000000UL) == 0xA0000000UL) return 0;
    }
    (void)cs_last;
    return -1;
}
