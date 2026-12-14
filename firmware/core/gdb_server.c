/*
 * Minimal GDB RSP server over USB CDC (GDB port). BMP-like split:
 * USB CDC = GDB RSP, UART1 = console shell.
 *
 * Stage A: SWD/JTAG scan+attach, halt/run/step/reset, reg/mem read-write.
 * Written from scratch.
 */
#include "gdb_server.h"
#include "hp_os.h"
#include "board.h"
#include "drivers/usb_cdc.h"
#include "drivers/swd.h"
#include "drivers/jtag.h"
#include <string.h>

#define PKT_MAX 512

static uint8_t pkt[PKT_MAX];
static uint32_t pkt_len;
static uint8_t pkt_sum;
static uint8_t pkt_state; /* 0 idle, 1 body, 2 csum1, 3 csum2 */
static uint8_t csum_hi;

/* Target state */
static int target_attached;
static uint32_t target_idcode;
static uint32_t halt_reason = 5; /* SIGTRAP */
static int running;

/* Cortex-M debug regs (DP/AP). apsel 0 default. */
#define DHCSR 0xE000EDF0UL
#define DCRSR 0xE000EDF4UL
#define DCRDR 0xE000EDF8UL
#define DEMCR 0xE000EDFCUL

static void tx(const uint8_t *b, uint32_t n) { hp_usb_cdc_write(b, n); }

static void send_packet(const char *payload)
{
    uint8_t sum = 0;
    const uint8_t *p = (const uint8_t *)payload;
    for (const uint8_t *q = p; *q; q++) sum = (uint8_t)(sum + *q);
    char tail[3];
    static const char hex[] = "0123456789abcdef";
    tail[0] = '#';
    tail[1] = hex[(sum >> 4) & 0xF];
    tail[2] = hex[sum & 0xF];
    tx((const uint8_t *)"$", 1);
    tx(p, (uint32_t)strlen(payload));
    tx((const uint8_t *)tail, 3);
}

static void send_ok(void) { send_packet("OK"); }
static void send_empty(void) { send_packet(""); }
static void send_err(int e)
{
    char b[4] = { 'E', "0123456789abcdef"[(e >> 4) & 0xF], "0123456789abcdef"[e & 0xF], 0 };
    send_packet(b);
}

static int hexv(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static uint32_t parse_hex(const char **pp)
{
    uint32_t v = 0;
    while (hexv(**pp) >= 0) { v = (v << 4) | (uint32_t)hexv(**pp); (*pp)++; }
    return v;
}

static void hex2(char *out, uint8_t v)
{
    static const char h[] = "0123456789abcdef";
    out[0] = h[(v >> 4) & 0xF];
    out[1] = h[v & 0xF];
}

static void hex_encode(const char *s, char *out)
{
    while (*s) { hex2(out, (uint8_t)*s++); out += 2; }
    *out = 0;
}

static void hex32le(char *out, uint32_t v)
{
    hex2(out + 0, (uint8_t)(v & 0xFF));
    hex2(out + 2, (uint8_t)((v >> 8) & 0xFF));
    hex2(out + 4, (uint8_t)((v >> 16) & 0xFF));
    hex2(out + 6, (uint8_t)((v >> 24) & 0xFF));
}

/* --- MEM-AP helpers (APSEL 0) --- */
#define MEM_AP_CSW 0x00
#define MEM_AP_TAR 0x04
#define MEM_AP_DRW 0x0C
#define MEM_AP_IDR 0xFC
#define DP_SELECT  0x08
#define DP_CTRL    0x04
#define DP_RDBUFF  0x0C

static int memap_init(void)
{
    /* Select AP0 bank 0 */
    if (swd_dp_write(DP_SELECT, 0x00000000UL) < 0) return -1;
    /* CSW: 32-bit, addr inc off, debug enabled */
    if (swd_ap_write(0, MEM_AP_CSW, 0x23000002UL) < 0) return -2;
    return 0;
}

static int target_read_u32(uint32_t addr, uint32_t *val)
{
    if (!target_attached) return -1;
    if (swd_ap_write(0, MEM_AP_TAR, addr) < 0) return -2;
    if (swd_ap_read(0, MEM_AP_DRW, val) < 0) return -3;
    return 0;
}

static int target_write_u32(uint32_t addr, uint32_t val)
{
    if (!target_attached) return -1;
    if (swd_ap_write(0, MEM_AP_TAR, addr) < 0) return -2;
    if (swd_ap_write(0, MEM_AP_DRW, val) < 0) return -3;
    return 0;
}

static int target_read_mem(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i = 0;
    /* head: handle unaligned start */
    while (i < len && ((addr + i) & 3U)) {
        uint32_t a = addr + i;
        uint32_t w = 0;
        if (target_read_u32(a & ~3UL, &w) < 0) return -1;
        buf[i++] = (uint8_t)((w >> ((a & 3UL) * 8U)) & 0xFFU);
    }
    /* aligned word reads with auto-increment when possible */
    while (i + 4 <= len) {
        uint32_t cur = addr + i;
        /* don't cross 1KB boundary */
        uint32_t chunk = len - i;
        uint32_t max_chunk = 0x400U - (cur & 0x3FFU);
        if (chunk > max_chunk) chunk = max_chunk;
        chunk &= ~3UL;
        if (chunk < 8) {
            /* small/non-ideal: single word */
            uint32_t w = 0;
            if (target_read_u32(cur, &w) < 0) return -2;
            buf[i++] = (uint8_t)(w & 0xFF);
            buf[i++] = (uint8_t)((w >> 8) & 0xFF);
            buf[i++] = (uint8_t)((w >> 16) & 0xFF);
            buf[i++] = (uint8_t)((w >> 24) & 0xFF);
            continue;
        }
        /* CSW: word size, addrinc=single */
        if (swd_ap_write(0, MEM_AP_CSW, 0x23000012UL) < 0) return -3;
        if (swd_ap_write(0, MEM_AP_TAR, cur) < 0) return -4;
        uint32_t words = chunk / 4U;
        uint32_t v = 0;
        /* first posted read */
        if (swd_ap_read_raw(0, MEM_AP_DRW, &v) < 0) return -5;
        for (uint32_t widx = 1; widx < words; widx++) {
            if (swd_ap_read_raw(0, MEM_AP_DRW, &v) < 0) return -6;
            buf[i++] = (uint8_t)(v & 0xFF);
            buf[i++] = (uint8_t)((v >> 8) & 0xFF);
            buf[i++] = (uint8_t)((v >> 16) & 0xFF);
            buf[i++] = (uint8_t)((v >> 24) & 0xFF);
        }
        /* final value via RDBUFF */
        if (swd_dp_read(DP_RDBUFF, &v) < 0) return -7;
        buf[i++] = (uint8_t)(v & 0xFF);
        buf[i++] = (uint8_t)((v >> 8) & 0xFF);
        buf[i++] = (uint8_t)((v >> 16) & 0xFF);
        buf[i++] = (uint8_t)((v >> 24) & 0xFF);
        /* restore CSW (no auto-inc) */
        (void)swd_ap_write(0, MEM_AP_CSW, 0x23000002UL);
    }
    /* tail */
    if (i < len) {
        uint32_t w = 0;
        if (target_read_u32((addr + i) & ~3UL, &w) < 0) return -8;
        while (i < len) {
            uint32_t a = addr + i;
            buf[i++] = (uint8_t)((w >> ((a & 3UL) * 8U)) & 0xFFU);
        }
    }
    return 0;
}

static int target_write_mem(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    uint32_t i = 0;
    while (i < len && ((addr + i) & 3U)) {
        uint32_t a = addr + i;
        uint32_t base = a & ~3UL;
        uint32_t w = 0;
        if (target_read_u32(base, &w) < 0) return -1;
        uint32_t shift = (a & 3UL) * 8U;
        w = (w & ~(0xFFUL << shift)) | ((uint32_t)buf[i] << shift);
        if (target_write_u32(base, w) < 0) return -2;
        i++;
    }
    while (i + 4 <= len) {
        uint32_t w = (uint32_t)buf[i] | ((uint32_t)buf[i+1] << 8) |
                     ((uint32_t)buf[i+2] << 16) | ((uint32_t)buf[i+3] << 24);
        if (target_write_u32(addr + i, w) < 0) return -3;
        i += 4;
    }
    while (i < len) {
        uint32_t a = addr + i;
        uint32_t base = a & ~3UL;
        uint32_t w = 0;
        if (target_read_u32(base, &w) < 0) return -4;
        uint32_t shift = (a & 3UL) * 8U;
        w = (w & ~(0xFFUL << shift)) | ((uint32_t)buf[i] << shift);
        if (target_write_u32(base, w) < 0) return -5;
        i++;
    }
    return 0;
}

static int cortex_halt(void)
{
    /* DBGKEY | C_DEBUGEN | C_HALT */
    return target_write_u32(DHCSR, 0xA05F0003UL);
}

static int cortex_is_halted(int *halted)
{
    uint32_t v = 0;
    if (target_read_u32(DHCSR, &v) < 0) return -1;
    *halted = (v & (1UL << 17)) ? 1 : 0; /* S_HALT */
    return 0;
}

static int cortex_wait_halt(uint32_t timeout_ms)
{
    uint32_t t0 = hp_ticks_ms();
    while ((uint32_t)(hp_ticks_ms() - t0) < timeout_ms) {
        int h = 0;
        if (cortex_is_halted(&h) == 0 && h) return 0;
    }
    return -1;
}

static int cortex_read_reg(uint32_t regno, uint32_t *val)
{
    /* DCRSR: REGWnR=0 (read), REGSEL=regno */
    if (target_write_u32(DCRSR, regno & 0x7FUL) < 0) return -1;
    /* wait S_REGRDY */
    for (int i = 0; i < 1000; i++) {
        uint32_t dh = 0;
        if (target_read_u32(DHCSR, &dh) < 0) return -2;
        if (dh & (1UL << 16)) break; /* S_REGRDY */
    }
    return target_read_u32(DCRDR, val);
}

static int cortex_write_reg(uint32_t regno, uint32_t val)
{
    if (target_write_u32(DCRDR, val) < 0) return -1;
    /* DCRSR: REGWnR=1, REGSEL=regno */
    if (target_write_u32(DCRSR, 0x10000UL | (regno & 0x7FUL)) < 0) return -2;
    for (int i = 0; i < 1000; i++) {
        uint32_t dh = 0;
        if (target_read_u32(DHCSR, &dh) < 0) return -3;
        if (dh & (1UL << 16)) break;
    }
    return 0;
}

static int cortex_continue(void)
{
    /* clear C_HALT, keep DEBUGEN */
    return target_write_u32(DHCSR, 0xA05F0001UL);
}

static int cortex_step(void)
{
    /* C_DEBUGEN | C_HALT | C_STEP */
    return target_write_u32(DHCSR, 0xA05F0007UL);
}

static int cortex_reset_halt(void)
{
    /* Enable debug + halt, then assert reset via AIRCR/VECTRESET is harsh; use nRESET line. */
    swd_target_reset(1);
    hp_delay_ms(10);
    /* Halt in debug */
    (void)target_write_u32(DHCSR, 0xA05F0003UL);
    swd_target_reset(0);
    hp_delay_ms(10);
    /* catch on reset: DEMCR VC_CORERESET */
    (void)target_write_u32(DEMCR, 0x01000001UL); /* VC_CORERESET | TRCENA */
    /* reset again */
    swd_target_reset(1);
    hp_delay_ms(10);
    swd_target_reset(0);
    hp_delay_ms(20);
    (void)cortex_halt();
    return cortex_wait_halt(500);
}

static int do_attach_swd(void)
{
    swd_set_transport_jtag(0);
    swd_gpio_init();
    target_attached = 0;
    uint32_t id = 0;
    int r = swd_connect(&id);
    if (r != 0) return r;
    target_idcode = id;
    if (memap_init() < 0) return -10;
    /* enable debug */
    (void)target_write_u32(DEMCR, 0x01000001UL); /* VC_CORERESET|TRCENA */
    (void)cortex_halt();
    (void)cortex_wait_halt(200);
    target_attached = 1;
    return 0;
}

static int do_attach_jtag(void)
{
    swd_gpio_init();
    jtag_gpio_init();
    swd_set_transport_jtag(1);
    target_attached = 0;
    uint32_t id = 0;
    int r = swd_connect(&id);
    if (r != 0) return r;
    target_idcode = id;
    if (memap_init() < 0) return -10;
    (void)target_write_u32(DEMCR, 0x01000001UL);
    (void)cortex_halt();
    (void)cortex_wait_halt(200);
    target_attached = 1;
    return 0;
}

/* --- Breakpoints (FPB/DWT) stage C --- */
#define FP_CTRL  0xE0002000UL
#define FP_COMP0 0xE0002008UL
#define DWT_CTRL 0xE0001000UL
#define DWT_COMP0 0xE0001020UL
#define DWT_FUNC0 0xE0001028UL

typedef struct { uint32_t addr; uint8_t used; uint8_t type; } bp_t; /* type 1=hw bkpt,2=watch w,3=r,4=a */
static bp_t bps[8];

static int fpb_set(uint32_t addr, int slot)
{
    uint32_t comp = (addr & 0x1FFFFFFCUL) | 1UL; /* ENABLE */
    if (target_write_u32(FP_CTRL, 0x00000003UL) < 0) return -1; /* KEY|ENABLE */
    return target_write_u32(FP_COMP0 + (uint32_t)slot*4UL, comp);
}
static int fpb_clear(int slot)
{
    return target_write_u32(FP_COMP0 + (uint32_t)slot*4UL, 0);
}
static int dwt_set_watch(uint32_t addr, int slot, int wtype)
{
    /* wtype: 2=write,3=read,4=access */
    uint32_t func = (wtype==2)?5UL:(wtype==3)?6UL:7UL; /* write/read/access */
    if (target_write_u32(0xE000EDFCUL, 0x01000001UL) < 0) return -1; /* DEMCR TRCENA */
    if (target_write_u32(DWT_COMP0 + (uint32_t)slot*16UL, addr) < 0) return -2;
    if (target_write_u32(DWT_COMP0 + (uint32_t)slot*16UL + 8UL, func) < 0) return -3; /* FUNCTIONn */
    (void)target_write_u32(DWT_CTRL, 0); /* clear */
    return 0;
}
static int dwt_clear_watch(int slot)
{
    return target_write_u32(DWT_COMP0 + (uint32_t)slot*16UL + 8UL, 0);
}

static int bp_add(uint32_t addr, uint8_t type)
{
    for(int i=0;i<8;i++) if(bps[i].used && bps[i].addr==addr && bps[i].type==type) return 0;
    for(int i=0;i<4;i++) {
        if(!bps[i].used && type==1) {
            if (fpb_set(addr, i) < 0) return -1;
            bps[i].used=1; bps[i].addr=addr; bps[i].type=type; return 0;
        }
    }
    for(int i=4;i<8;i++) {
        if(!bps[i].used && type>=2) {
            if (dwt_set_watch(addr, i-4, type) < 0) return -1;
            bps[i].used=1; bps[i].addr=addr; bps[i].type=type; return 0;
        }
    }
    return -2;
}
static int bp_del(uint32_t addr, uint8_t type)
{
    for(int i=0;i<8;i++) {
        if(bps[i].used && bps[i].addr==addr && bps[i].type==type) {
            if (type==1) (void)fpb_clear(i);
            else (void)dwt_clear_watch(i-4);
            bps[i].used=0; return 0;
        }
    }
    return 0;
}

static void target_detach(void)
{
    if (target_attached) {
        (void)cortex_continue();
    }
    for (int i=0;i<8;i++) bps[i].used=0;
    target_attached = 0;
    swd_gpio_release();
    jtag_gpio_release();
}

/* --- STM32F4 flash (FPEC) --- */
#define FLASH_BASE_REG 0x40023C00UL
#define FLASH_KEYR  (FLASH_BASE_REG + 0x04UL)
#define FLASH_SR    (FLASH_BASE_REG + 0x0CUL)
#define FLASH_CR    (FLASH_BASE_REG + 0x10UL)
#define FLASH_KEY1  0x45670123UL
#define FLASH_KEY2  0xCDEF89ABUL
#define FLASH_CR_PG    (1UL<<0)
#define FLASH_CR_SER   (1UL<<1)
#define FLASH_CR_STRT  (1UL<<16)
#define FLASH_CR_LOCK  (1UL<<31)
#define FLASH_SR_BSY   (1UL<<16)
#define FLASH_SR_EOP   (1UL<<0)
#define FLASH_SR_ERR_MASK 0x000000F2UL /* PGSERR|PGPERR|PGAERR|WRPERR|OPERR */

static int flash_unlocked;

static int flash_wait(void)
{
    for (uint32_t i=0;i<2000000UL;i++) {
        uint32_t sr=0;
        if (target_read_u32(FLASH_SR, &sr) < 0) return -1;
        if (sr & FLASH_SR_BSY) continue;
        if (sr & FLASH_SR_ERR_MASK) {
            (void)target_write_u32(FLASH_SR, sr & FLASH_SR_ERR_MASK);
            return -2;
        }
        if (sr & FLASH_SR_EOP) (void)target_write_u32(FLASH_SR, FLASH_SR_EOP);
        return 0;
    }
    return -3;
}

static int flash_unlock(void)
{
    if (flash_unlocked) return 0;
    uint32_t cr=0;
    if (target_read_u32(FLASH_CR, &cr) < 0) return -1;
    if ((cr & FLASH_CR_LOCK) == 0) { flash_unlocked = 1; return 0; }
    if (target_write_u32(FLASH_KEYR, FLASH_KEY1) < 0) return -2;
    if (target_write_u32(FLASH_KEYR, FLASH_KEY2) < 0) return -3;
    flash_unlocked = 1;
    return 0;
}

static int flash_lock(void)
{
    uint32_t cr=0;
    if (target_read_u32(FLASH_CR, &cr) < 0) return -1;
    cr |= FLASH_CR_LOCK;
    if (target_write_u32(FLASH_CR, cr) < 0) return -2;
    flash_unlocked = 0;
    return 0;
}

/* STM32F4 sector map (up to 1MB, sectors 0-11). */
static int stm32f4_sector_for_addr(uint32_t addr, uint32_t *sector_out, uint32_t *size_out)
{
    struct { uint32_t base; uint32_t size; uint32_t sec; } m[] = {
        {0x08000000UL, 16*1024, 0}, {0x08004000UL,16*1024,1}, {0x08008000UL,16*1024,2}, {0x0800C000UL,16*1024,3},
        {0x08010000UL, 64*1024, 4}, {0x08020000UL,128*1024,5}, {0x08040000UL,128*1024,6}, {0x08060000UL,128*1024,7},
        {0x08080000UL,128*1024,8}, {0x080A0000UL,128*1024,9}, {0x080C0000UL,128*1024,10},{0x080E0000UL,128*1024,11},
    };
    for (int i=0;i<12;i++) {
        if (addr >= m[i].base && addr < m[i].base + m[i].size) { *sector_out=m[i].sec; *size_out=m[i].size; return 0; }
    }
    return -1;
}

static int flash_erase_range(uint32_t addr, uint32_t len)
{
    if (flash_unlock() < 0) return -1;
    uint32_t end = addr + len;
    uint32_t a = addr;
    while (a < end) {
        uint32_t sec=0, sz=0;
        if (stm32f4_sector_for_addr(a, &sec, &sz) < 0) return -2;
        if (flash_wait() < 0) return -3;
        /* CR: PSIZE=x32 (10), SER, SNB */
        uint32_t cr = (2UL<<8) | FLASH_CR_SER | ((sec & 0xFUL) << 3);
        if (target_write_u32(FLASH_CR, cr) < 0) return -4;
        if (target_write_u32(FLASH_CR, cr | FLASH_CR_STRT) < 0) return -5;
        if (flash_wait() < 0) return -6;
        (void)target_write_u32(FLASH_CR, (2UL<<8));
        a = (a & ~(sz-1)) + sz;
    }
    return 0;
}

static int flash_write(uint32_t addr, const uint8_t *data, uint32_t len)
{
    if (flash_unlock() < 0) return -1;
    /* program word by word */
    for (uint32_t i=0;i<len;i+=4) {
        uint32_t w = 0xFFFFFFFFUL;
        for (uint32_t j=0;j<4 && (i+j)<len;j++) {
            w &= ~ (0xFFUL << (j*8));
            w |= ((uint32_t)data[i+j]) << (j*8);
        }
        if (flash_wait() < 0) return -2;
        uint32_t cr = (2UL<<8) | FLASH_CR_PG; /* PSIZE=x32, PG */
        if (target_write_u32(FLASH_CR, cr) < 0) return -3;
        if (target_write_u32(addr+i, w) < 0) return -4;
        if (flash_wait() < 0) return -5;
    }
    (void)target_write_u32(FLASH_CR, (2UL<<8));
    return 0;
}

static char *append_hex32(char *out, uint32_t v)
{
    hex32le(out, v);
    return out + 8;
}

static void handle_monitor(const char *cmd)
{
    char out[256];
    if (strcmp(cmd, "version") == 0) {
        const char *m = "HakrcProbe_OS " HAKRCPROBE_OS_VERSION "\n";
        hex_encode(m, out);
        send_packet(out);
        return;
    }
    if (strcmp(cmd, "swdp_scan") == 0 || strcmp(cmd, "swd_scan") == 0) {
        int r = do_attach_swd();
        if (r == 0) {
            char msg[64];
            /* format idcode manually */
            static const char h[]="0123456789abcdef";
            char *p = msg;
            const char *s = "SWD: target found 0x";
            while (*s) *p++ = *s++;
            for (int i = 7; i >= 0; i--) *p++ = h[(target_idcode >> (i*4)) & 0xF];
            *p++ = '\n'; *p = 0;
            hex_encode(msg, out);
        } else {
            char msg[64];
            strcpy(msg, "SWD: no target\n");
            hex_encode(msg, out);
        }
        send_packet(out);
        return;
    }
    if (strcmp(cmd, "jtag_scan") == 0) {
        int r = do_attach_jtag();
        if (r == 0) {
            char msg[64];
            static const char h[]="0123456789abcdef";
            char *p = msg;
            const char *s = "JTAG: target found 0x";
            while (*s) *p++ = *s++;
            for (int i = 7; i >= 0; i--) *p++ = h[(target_idcode >> (i*4)) & 0xF];
            *p++ = '\n'; *p = 0;
            hex_encode(msg, out);
        } else {
            hex_encode("JTAG: no target\n", out);
        }
        send_packet(out);
        return;
    }
    if (strcmp(cmd, "halt") == 0) {
        if (!target_attached) { hex_encode("not attached\n", out); send_packet(out); return; }
        if (cortex_halt() == 0 && cortex_wait_halt(500) == 0) hex_encode("halted\n", out);
        else hex_encode("halt failed\n", out);
        send_packet(out);
        return;
    }
    if (strcmp(cmd, "reset_target") == 0 || strcmp(cmd, "reset halt") == 0) {
        if (!target_attached) { hex_encode("not attached\n", out); send_packet(out); return; }
        if (cortex_reset_halt() == 0) hex_encode("reset+halt ok\n", out);
        else hex_encode("reset+halt failed\n", out);
        send_packet(out);
        return;
    }
    if (strcmp(cmd, "reset") == 0) {
        hex_encode("Rebooting...\n", out);
        send_packet(out);
        hp_delay_ms(50);
        *(volatile uint32_t *)0xE000ED0CUL = 0x05FA0004UL;
        while (1) {}
    }
    if (strcmp(cmd, "dfu") == 0) {
        hex_encode("Entering ROM DFU...\n", out);
        send_packet(out);
        hp_delay_ms(100);
        __asm volatile("cpsid i");
        {
            uint32_t addr = 0x1FFF0000UL;
            uint32_t sp = *(volatile uint32_t *)addr;
            uint32_t rh = *(volatile uint32_t *)(addr + 4UL);
            __asm volatile("msr msp, %0" :: "r"(sp));
            ((void (*)(void))rh)();
        }
        while (1) {}
    }
    hex_encode("unknown monitor command\n", out);
    send_packet(out);
}

static void send_stop_reply(int sig)
{
    char b[16];
    /* T aa thread:01; */
    static const char h[] = "0123456789abcdef";
    b[0]='T'; b[1]=h[(sig>>4)&0xF]; b[2]=h[sig&0xF];
    b[3]='t'; b[4]='h'; b[5]='r'; b[6]='e'; b[7]='a'; b[8]='d';
    b[9]=':'; b[10]='0'; b[11]='1'; b[12]=';'; b[13]=0;
    send_packet(b);
}

static void handle_packet(char *p, uint32_t plen)
{
    if (strcmp(p, "qSupported") == 0 || strncmp(p, "qSupported:", 11) == 0) {
        send_packet("PacketSize=400;qRcmd+;qXfer:memory-map:read+");
        return;
    }
    if (strcmp(p, "qAttached") == 0) { send_packet("1"); return; }
    if (strncmp(p, "vAttach", 7) == 0) {
        /* Attach to target: if not attached, try SWD scan first. */
        if (!target_attached) (void)do_attach_swd();
        if (target_attached) send_stop_reply((int)halt_reason);
        else send_err(1);
        return;
    }
    if (strcmp(p, "qC") == 0) { send_packet("QC01"); return; }
    if (strcmp(p, "qfThreadInfo") == 0) { send_packet("m01"); return; }
    if (strcmp(p, "qsThreadInfo") == 0) { send_packet("l"); return; }
    if (strcmp(p, "qOffsets") == 0) { send_packet("Text=0;Data=0;Bss=0"); return; }
    if (strcmp(p, "vMustReplyEmpty") == 0) { send_empty(); return; }
    if (strcmp(p, "!") == 0) { send_ok(); return; }
    if (strncmp(p, "Hg", 2) == 0 || strncmp(p, "Hc", 2) == 0) { send_ok(); return; }
    if (strncmp(p, "qXfer:memory-map:read::", 23) == 0) {
        static const char xml[] =
            "<memory-map>"
            "<memory type=\"flash\" start=\"0x08000000\" length=\"0x100000\">"
            "<property name=\"blocksize\">0x10000</property>"
            "</memory>"
            "<memory type=\"ram\" start=\"0x20000000\" length=\"0x20000\"/>"
            "<memory type=\"ram\" start=\"0x10000000\" length=\"0x10000\"/>"
            "</memory-map>";
        const char *q = p + 23;
        uint32_t off = parse_hex(&q);
        if (*q == ',') q++;
        uint32_t len = parse_hex(&q);
        uint32_t total = (uint32_t)strlen(xml);
        if (off >= total) { send_packet("l"); return; }
        if (off + len > total) len = total - off;
        char out[450];
        out[0] = (off + len >= total) ? 'l' : 'm';
        memcpy(out + 1, xml + off, len);
        out[1 + len] = 0;
        send_packet(out);
        return;
    }
    if (strncmp(p, "qRcmd,", 6) == 0) {
        char cmd[128];
        size_t n = 0;
        const char *q = p + 6;
        while (*q && q[1] && n + 1 < sizeof(cmd)) {
            int hi = hexv(q[0]), lo = hexv(q[1]);
            if (hi < 0 || lo < 0) break;
            cmd[n++] = (char)((hi << 4) | lo);
            q += 2;
        }
        cmd[n] = 0;
        handle_monitor(cmd);
        return;
    }
    if (strcmp(p, "?") == 0) { send_stop_reply((int)halt_reason); return; }

    if (p[0] == 'g') {
        char buf[17 * 8 + 1];
        char *o = buf;
        for (uint32_t r = 0; r <= 16; r++) { /* r0-r12,sp,lr,pc,xpsr */
            uint32_t v = 0;
            if (target_attached) {
                if (cortex_read_reg(r, &v) < 0) { send_err(2); return; }
            }
            o = append_hex32(o, v);
        }
        *o = 0;
        send_packet(buf);
        return;
    }
    if (p[0] == 'G') {
        if (!target_attached) { send_err(1); return; }
        const char *q = p + 1;
        for (uint32_t r = 0; r <= 16; r++) {
            if (!q[0] || !q[1] || !q[2] || !q[3] || !q[4] || !q[5] || !q[6] || !q[7]) break;
            uint32_t v = 0;
            /* little endian */
            for (int b = 0; b < 4; b++) {
                int hi = hexv(q[b*2]); int lo = hexv(q[b*2+1]);
                if (hi < 0 || lo < 0) { send_err(3); return; }
                v |= (uint32_t)((hi<<4)|lo) << (b*8);
            }
            q += 8;
            if (cortex_write_reg(r, v) < 0) { send_err(4); return; }
        }
        send_ok();
        return;
    }
    if (p[0] == 'p') {
        const char *q = p + 1;
        uint32_t reg = parse_hex(&q);
        if (!target_attached) { send_err(1); return; }
        uint32_t v = 0;
        if (reg > 16) { send_packet("xxxxxxxx"); return; }
        if (cortex_read_reg(reg, &v) < 0) { send_err(2); return; }
        char buf[9]; hex32le(buf, v); buf[8] = 0; send_packet(buf);
        return;
    }
    if (p[0] == 'P') {
        const char *q = p + 1;
        uint32_t reg = parse_hex(&q);
        if (*q == '=') q++;
        uint32_t v = 0;
        for (int b = 0; b < 4 && q[0] && q[1]; b++) {
            int hi = hexv(q[0]), lo = hexv(q[1]);
            if (hi < 0 || lo < 0) break;
            v |= (uint32_t)((hi<<4)|lo) << (b*8);
            q += 2;
        }
        if (!target_attached) { send_err(1); return; }
        if (cortex_write_reg(reg, v) < 0) { send_err(2); return; }
        send_ok();
        return;
    }
    if (p[0] == 'm') {
        const char *q = p + 1;
        uint32_t addr = parse_hex(&q);
        if (*q == ',') q++;
        uint32_t len = parse_hex(&q);
        if (len > 256) len = 256;
        if (!target_attached) { send_err(1); return; }
        uint8_t tmp[256];
        if (target_read_mem(addr, tmp, len) < 0) { send_err(5); return; }
        char out[513];
        for (uint32_t i = 0; i < len; i++) hex2(out + i*2, tmp[i]);
        out[len*2] = 0;
        send_packet(out);
        return;
    }
    if (p[0] == 'M') {
        const char *q = p + 1;
        uint32_t addr = parse_hex(&q);
        if (*q == ',') q++;
        uint32_t len = parse_hex(&q);
        if (*q == ':') q++;
        if (len > 256) len = 256;
        if (!target_attached) { send_err(1); return; }
        uint8_t tmp[256];
        for (uint32_t i = 0; i < len && q[0] && q[1]; i++) {
            int hi = hexv(q[0]), lo = hexv(q[1]);
            if (hi < 0 || lo < 0) { send_err(3); return; }
            tmp[i] = (uint8_t)((hi<<4)|lo);
            q += 2;
        }
        if (target_write_mem(addr, tmp, len) < 0) { send_err(6); return; }
        send_ok();
        return;
    }
    if (p[0] == 's') {
        if (!target_attached) { send_err(1); return; }
        /* optional addr */
        if (p[1] != 0) {
            const char *q = p + 1;
            uint32_t pc = parse_hex(&q);
            (void)cortex_write_reg(15, pc);
        }
        if (cortex_step() < 0) { send_err(7); return; }
        if (cortex_wait_halt(500) < 0) { halt_reason = 5; send_stop_reply(5); return; }
        halt_reason = 5;
        send_stop_reply(5);
        return;
    }
    if (p[0] == 'c') {
        if (!target_attached) { send_err(1); return; }
        if (p[1] != 0) {
            const char *q = p + 1;
            uint32_t pc = parse_hex(&q);
            (void)cortex_write_reg(15, pc);
        }
        if (cortex_continue() < 0) { send_err(7); return; }
        running = 1;
        /* poll until halt or Ctrl-C */
        while (running) {
            hp_usb_cdc_poll();
            /* check for Ctrl-C from GDB */
            while (hp_usb_cdc_readable()) {
                int ch = hp_usb_cdc_getc();
                if (ch == 0x03) {
                    (void)cortex_halt();
                    (void)cortex_wait_halt(200);
                    running = 0;
                    halt_reason = 2; /* SIGINT */
                    send_stop_reply(2);
                    return;
                }
                /* ignore other bytes while running */
            }
            int h = 0;
            if (cortex_is_halted(&h) == 0 && h) {
                running = 0;
                halt_reason = 5;
                send_stop_reply(5);
                return;
            }
        }
        return;
    }
    if ((p[0] == 'Z' || p[0] == 'z') && p[1] >= '0' && p[1] <= '4' && p[2] == ',') {
        int set = (p[0] == 'Z');
        int type = p[1] - '0';
        const char *q = p + 3;
        uint32_t addr = parse_hex(&q);
        /* kind ignored */
        if (type == 0) { send_empty(); return; } /* software bkpt not supported */
        if (!target_attached) { send_err(1); return; }
        int r = set ? bp_add(addr, (uint8_t)type) : bp_del(addr, (uint8_t)type);
        if (r < 0) send_err(9); else send_ok();
        return;
    }
    if (p[0] == 'D' || strcmp(p, "vKill") == 0) {
        target_detach();
        send_ok();
        return;
    }
    if (p[0] == 'k') {
        target_detach();
        /* no reply required */
        return;
    }
    if (strncmp(p, "vFlashErase:", 12) == 0) {
        if (!target_attached) { send_err(1); return; }
        const char *q = p + 12;
        uint32_t addr = parse_hex(&q);
        if (*q == ',') q++;
        uint32_t len = parse_hex(&q);
        if (flash_erase_range(addr, len) < 0) { send_err(2); return; }
        send_ok();
        return;
    }
    if (strncmp(p, "vFlashWrite:", 12) == 0) {
        if (!target_attached) { send_err(1); return; }
        const char *q = p + 12;
        uint32_t addr = parse_hex(&q);
        if (*q != ':') { send_err(3); return; }
        q++; /* points to binary data */
        /* unescape binary payload */
        uint8_t buf[256];
        uint32_t n = 0;
        const char *end = p + plen;
        while (q < end && n < sizeof(buf)) {
            uint8_t c = (uint8_t)*q++;
            if (c == 0x7d && q < end) { c = (uint8_t)(((uint8_t)*q++) ^ 0x20); }
            buf[n++] = c;
        }
        if (n == 0) { send_ok(); return; }
        if (flash_write(addr, buf, n) < 0) { send_err(4); return; }
        send_ok();
        return;
    }
    if (strcmp(p, "vFlashDone") == 0) {
        (void)flash_lock();
        send_ok();
        return;
    }
    send_empty();
}

static void process_rx_byte(uint8_t c)
{
    if (c == '$') { pkt_state = 1; pkt_len = 0; pkt_sum = 0; return; }
    if (pkt_state == 0) {
        if (c == 0x03) { /* Ctrl-C when not running */
            if (target_attached) {
                (void)cortex_halt();
                halt_reason = 2;
            }
            send_stop_reply(2);
        }
        return;
    }
    if (pkt_state == 1) {
        if (c == '#') { pkt_state = 2; return; }
        if (pkt_len + 1 < PKT_MAX) { pkt[pkt_len++] = c; pkt_sum = (uint8_t)(pkt_sum + c); }
        return;
    }
    if (pkt_state == 2) { csum_hi = (uint8_t)hexv(c); pkt_state = 3; return; }
    if (pkt_state == 3) {
        uint8_t want = (uint8_t)((csum_hi << 4) | (uint8_t)hexv(c));
        pkt_state = 0;
        if (want == pkt_sum) {
            tx((const uint8_t *)"+", 1);
            pkt[pkt_len] = 0;
            handle_packet((char *)pkt, pkt_len);
        } else {
            tx((const uint8_t *)"-", 1);
        }
    }
}

void gdb_server_init(void)
{
    pkt_state = 0; pkt_len = 0; pkt_sum = 0;
    target_attached = 0;
    running = 0;
}

void gdb_server_poll(void)
{
    while (hp_usb_cdc_readable()) {
        int c = hp_usb_cdc_getc();
        if (c < 0) break;
        process_rx_byte((uint8_t)c);
    }
}
