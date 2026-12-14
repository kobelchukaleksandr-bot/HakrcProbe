/*
 * USB CDC ACM for STM32F405 OTG_FS (device mode, polled).
 * HakrcProbe_OS console over USB (PA11/PA12).
 *
 * Written from scratch. Structure follows the DWC2 programming model:
 *   USBRST -> FIFO/EP0 reset state
 *   ENUMDNE -> EP0 armed for SETUP
 *   RXFLVL SETUP -> store request; DOEP STUP -> answer on EP0 IN
 *   DIEP XFRC -> next IN chunk, or re-arm EP0 OUT
 *   DOEP XFRC (idle) -> re-arm EP0 OUT for next SETUP / status
 *
 * Register access is by offset (RM0090 OTG_FS map), no struct layouts.
 */
#include "usb_cdc.h"
#include "stm32f405.h"
#include "board.h"
#include "gpio.h"
#include "uart.h"
#include "hp_os.h"


#define USB_BASE 0x50000000UL
#define R(off)   (*(volatile uint32_t *)(USB_BASE + (off)))

/* Global */
#define G_GAHBCFG   0x008UL
#define G_GUSBCFG   0x00CUL
#define G_GRSTCTL   0x010UL
#define G_GINTSTS   0x014UL
#define G_GINTMSK   0x018UL
#define G_GRXSTSP   0x020UL
#define G_GRXFSIZ   0x024UL
#define G_DIEPTXF0  0x028UL
#define G_GCCFG     0x038UL
#define G_DIEPTXF1  0x104UL
#define G_DIEPTXF2  0x108UL
#define G_PCGCCTL   0xE00UL

/* Device */
#define D_DCFG      0x800UL
#define D_DCTL      0x804UL
#define D_DIEPMSK   0x810UL
#define D_DOEPMSK   0x814UL
#define D_DAINTMSK  0x81CUL
#define D_DIEPEMPMSK 0x834UL

/* Endpoints */
#define INEP_OFF(ep)  (0x900UL + (uint32_t)(ep) * 0x20UL)
#define OUTEP_OFF(ep) (0xB00UL + (uint32_t)(ep) * 0x20UL)
#define EP_CTL   0x00UL
#define EP_INT   0x08UL
#define EP_TSIZ  0x10UL
#define EP_TXFSTS 0x18UL
#define FIFO_OFF(ep) (0x1000UL + (uint32_t)(ep) * 0x1000UL)

/* GINTSTS / GINTMSK bits */
#define GINT_SOF     (1UL<<3)
#define GINT_RXFLVL  (1UL<<4)
#define GINT_ESUSP   (1UL<<10)
#define GINT_USBSUSP (1UL<<11)
#define GINT_USBRST  (1UL<<12)
#define GINT_ENUMDNE (1UL<<13)
#define GINT_IEPINT  (1UL<<18)
#define GINT_OEPINT  (1UL<<19)

/* EPINT bits */
#define EPINT_XFRC   (1UL<<0)
#define EPINT_EPDIS  (1UL<<1)
#define EPINT_STUP   (1UL<<3)   /* OUT only */
#define EPINT_OTEPD  (1UL<<4)   /* OUT only */
#define EPINT_OTEPSPR (1UL<<5)  /* OUT only */

/* FIFO sizes (32-bit words). Total RAM 320 words: RX128 + TX0 16 + TX1 64 + TX2 16 */
#define RXFIFO_WORDS  128U
#define TX0_WORDS      16U
#define TX1_WORDS      64U
#define TX2_WORDS      16U

#define EP0_MPS 64U

static volatile uint8_t g_configured;
static volatile uint8_t g_addr;
static volatile uint8_t g_dtr;
static uint32_t g_break_until; /* SEND_BREAK deadline: 0=none, ~0=indefinite */
static volatile uint32_t evt_reset, evt_enum, evt_rx, evt_out, evt_in;

typedef enum { EP0_IDLE = 0, EP0_DATA_IN, EP0_DATA_OUT, EP0_STATUS_IN } ep0_state_t;
static ep0_state_t ep0_state;
static const uint8_t *ep0_tx_ptr;
static uint32_t ep0_tx_left;
static uint8_t ep0_setup_req[8];
static uint8_t ep0_out_buf[16];
static uint32_t ep0_out_want;

#define RXRB_SIZE 256U
static volatile uint8_t rxrb[RXRB_SIZE];
static volatile uint16_t rx_head, rx_tail;
static void rxrb_put(uint8_t c)
{
    uint16_t n = (uint16_t)((rx_head + 1U) % RXRB_SIZE);
    if (n != rx_tail) { rxrb[rx_head] = c; rx_head = n; }
}

int hp_usb_cdc_readable(void) { return rx_head != rx_tail; }
int hp_usb_cdc_getc(void)
{
    if (rx_head == rx_tail) return -1;
    uint8_t c = rxrb[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1U) % RXRB_SIZE);
    return (int)c;
}
int hp_usb_cdc_ready(void) { return g_configured != 0; }
int hp_usb_cdc_dtr(void) { return g_dtr; }
void hp_usb_cdc_flush_rx(void) { rx_tail = rx_head; }

/* ---------------- descriptors ---------------- */
static const uint8_t desc_device[] = {
    18, 1, 0x00, 0x02,          /* bcdUSB 2.00 */
    0x02, 0x00, 0x00,           /* CDC class */
    64,                        /* bMaxPacketSize0 */
    0x09, 0x12,                /* VID 1209 (pid.codes) */
    0x4B, 0x48,                /* PID 484B "HK" (registration PR to pid.codes
                                pending, see ../pidcodes/README.md) */
    0x00, 0x01,                /* bcdDevice 1.00 */
    1, 2, 3, 1                  /* strings, 1 config */
};
static const uint8_t desc_config[] = {
    9, 2, 67, 0, 2, 1, 0, 0xC0, 50,                 /* config */
    9, 4, 0, 0, 1, 0x02, 0x02, 0x01, 0,             /* comm interface */
    5, 0x24, 0x00, 0x10, 0x01,                      /* header 1.10 */
    5, 0x24, 0x01, 0x00, 1,                         /* call mgmt */
    4, 0x24, 0x02, 0x02,                            /* ACM */
    5, 0x24, 0x06, 0, 1,                            /* union 0->1 */
    7, 5, 0x82, 0x03, 8, 0, 64,                     /* EP2 IN interrupt */
    9, 4, 1, 0, 2, 0x0A, 0x00, 0x00, 0,             /* data interface */
    7, 5, 0x01, 0x02, 64, 0, 0,                     /* EP1 OUT bulk */
    7, 5, 0x81, 0x02, 64, 0, 0                      /* EP1 IN bulk */
};
static const uint8_t desc_qualifier[] = { 10, 6, 0x00, 0x02, 0, 0, 64, 0, 0, 0 };
static const uint8_t desc_lang[] = { 4, 3, 0x09, 0x04 };
static const uint8_t desc_mfg[]  = { 22, 3, 'H',0,'a',0,'k',0,'r',0,'c',0,'P',0,'r',0,'o',0,'b',0,'e',0 };
static const uint8_t desc_prod[] = { 22, 3, 'H',0,'a',0,'k',0,'r',0,'c',0,'P',0,'r',0,'o',0,'b',0,'e',0 };
static const uint8_t desc_ser[]  = { 18, 3, 'H',0,'P',0,'0',0,'0',0,'0',0,'0',0,'0',0,'1',0 };
static uint8_t line_coding[7] = { 0x00, 0xC2, 0x01, 0x00, 0x00, 0x00, 0x08 }; /* 115200 8N1 */
static uint32_t line_coding_version;

void hp_usb_cdc_get_line_coding(uint8_t out[7])
{
    for (int i = 0; i < 7; i++) out[i] = line_coding[i];
}
uint32_t hp_usb_cdc_line_coding_version(void) { return line_coding_version; }
void hp_usb_cdc_set_line_coding(uint32_t baud, int stop, int parity, int databits)
{
    line_coding[0] = (uint8_t)baud;
    line_coding[1] = (uint8_t)(baud >> 8);
    line_coding[2] = (uint8_t)(baud >> 16);
    line_coding[3] = (uint8_t)(baud >> 24);
    line_coding[4] = (uint8_t)stop;
    line_coding[5] = (uint8_t)parity;
    line_coding[6] = (uint8_t)databits;
    line_coding_version++;
}

static const uint8_t *desc_ptr(uint8_t type, uint8_t idx, uint32_t *len)
{
    switch (type) {
    case 1: *len = sizeof(desc_device); return desc_device;
    case 2: *len = sizeof(desc_config); return desc_config;
    case 6: *len = sizeof(desc_qualifier); return desc_qualifier;
    case 3:
        if (idx == 0) { *len = sizeof(desc_lang); return desc_lang; }
        if (idx == 1) { *len = sizeof(desc_mfg);  return desc_mfg; }
        if (idx == 2) { *len = sizeof(desc_prod); return desc_prod; }
        *len = sizeof(desc_ser); return desc_ser;
    default: *len = 0; return (const uint8_t *)0;
    }
}

/* ---------------- low level ---------------- */
static void fifo_flush_rx(void)
{
    R(G_GRSTCTL) = (1UL << 4);
    while ((R(G_GRSTCTL) & (1UL << 4)) != 0) {}
}
static void fifo_flush_tx_all(void)
{
    R(G_GRSTCTL) = (0x10UL << 6) | (1UL << 5);
    while ((R(G_GRSTCTL) & (1UL << 5)) != 0) {}
}
static uint32_t ep_tx_space(uint8_t ep)
{
    return R(INEP_OFF(ep) + EP_TXFSTS) & 0xFFFFUL;
}
static void fifo_write(uint8_t ep, const uint8_t *data, uint32_t len)
{
    volatile uint32_t *fifo = (volatile uint32_t *)(USB_BASE + FIFO_OFF(ep));
    for (uint32_t i = 0; i < len; i += 4U) {
        uint32_t w = 0;
        for (uint32_t j = 0; j < 4U && (i + j) < len; j++)
            w |= (uint32_t)data[i + j] << (8U * j);
        *fifo = w;
    }
}
static void fifo_read_rx(uint8_t *buf, uint32_t len)
{
    volatile uint32_t *fifo = (volatile uint32_t *)(USB_BASE + FIFO_OFF(0));
    uint32_t words = (len + 3U) / 4U;
    for (uint32_t i = 0; i < words; i++) {
        uint32_t w = *fifo;
        for (uint32_t j = 0; j < 4U && (i * 4U + j) < len; j++)
            buf[i * 4U + j] = (uint8_t)((w >> (8U * j)) & 0xFFU);
    }
}
static void fifo_drain_rx(uint32_t len)
{
    volatile uint32_t *fifo = (volatile uint32_t *)(USB_BASE + FIFO_OFF(0));
    uint32_t words = (len + 3U) / 4U;
    for (uint32_t i = 0; i < words; i++) (void)*fifo;
}

/* Queue one IN packet (<= endpoint MPS). Returns 0 if FIFO has no room / EP busy. */
static int ep_in_queue(uint8_t ep, const uint8_t *data, uint32_t len)
{
    uint32_t words = (len + 3U) / 4U;
    if (words > ep_tx_space(ep)) return 0;
    if (ep != 0 && (R(INEP_OFF(ep) + EP_CTL) & (1UL << 31)) != 0) return 0; /* EPENA */
    R(INEP_OFF(ep) + EP_TSIZ) = (1UL << 19) | len;       /* PKTCNT=1, XFRSIZ=len */
    R(INEP_OFF(ep) + EP_CTL) |= (1UL << 31) | (1UL << 26); /* EPENA | CNAK */
    if (len > 0) fifo_write(ep, data, len);
    return 1;
}

/* EP0 OUT is (re)armed for SETUP reception in on_enum_done() and in the
 * RXFLVL SETUP_DONE handler (STUPCNT programming), following the TinyUSB
 * DWC2 slave-mode sequence. */

static void ep0_start_in(const uint8_t *data, uint32_t len, uint32_t req_len)
{
    if (len > req_len) len = req_len;
    ep0_state = EP0_DATA_IN;
    ep0_tx_ptr = data;
    ep0_tx_left = len;
    uint32_t pkt = len > EP0_MPS ? EP0_MPS : len;
    if (pkt > 0) {
        (void)ep_in_queue(0, ep0_tx_ptr, pkt);
        ep0_tx_ptr += pkt;
        ep0_tx_left -= pkt;
    } else {
        ep0_state = EP0_STATUS_IN;
        (void)ep_in_queue(0, (const uint8_t *)0, 0);
    }
}
static void ep0_status_in(void)
{
    ep0_state = EP0_STATUS_IN;
    ep0_tx_ptr = (const uint8_t *)0;
    ep0_tx_left = 0;
    (void)ep_in_queue(0, (const uint8_t *)0, 0);
}
static void ep0_stall(void)
{
    R(INEP_OFF(0) + EP_CTL) |= (1UL << 21);
    R(OUTEP_OFF(0) + EP_CTL) |= (1UL << 21);
    ep0_state = EP0_IDLE;
}

/* ---------------- endpoints (CDC data) ---------------- */
static void ep1_out_arm(void)
{
    R(OUTEP_OFF(1) + EP_TSIZ) = (1UL << 19) | 64UL;      /* PKTCNT=1, XFRSIZ=64 */
    R(OUTEP_OFF(1) + EP_CTL) |= (1UL << 31) | (1UL << 26);
}
static void cdc_endpoints_configure(void)
{
    R(D_DAINTMSK) |= (1UL << 1) | (1UL << 2) | (1UL << 17); /* IN1, IN2, OUT1 */
    /* EP1 OUT bulk, MPS 64 */
    R(OUTEP_OFF(1) + EP_CTL) = (1UL << 15) | (2UL << 18) | 64UL;
    /* EP1 IN bulk, MPS 64, TXFNUM=1 */
    R(INEP_OFF(1) + EP_CTL) = (1UL << 15) | (2UL << 18) | (1UL << 22) | 64UL | (1UL << 27);
    /* EP2 IN interrupt, MPS 8, TXFNUM=2 */
    R(INEP_OFF(2) + EP_CTL) = (1UL << 15) | (3UL << 18) | (2UL << 22) | 8UL | (1UL << 27);
    ep1_out_arm();
}
static void cdc_endpoints_unconfigure(void)
{
    R(D_DAINTMSK) &= ~((1UL << 1) | (1UL << 2) | (1UL << 17));
    R(INEP_OFF(1) + EP_CTL) |= (1UL << 30);  /* EPDIS */
    R(INEP_OFF(2) + EP_CTL) |= (1UL << 30);
    R(OUTEP_OFF(1) + EP_CTL) |= (1UL << 30);
}

/* ---------------- control requests ---------------- */
static void handle_setup_request(void)
{
    const uint8_t *s = ep0_setup_req;
    uint8_t bm = s[0];
    uint8_t req = s[1];
    uint16_t wValue = (uint16_t)s[2] | ((uint16_t)s[3] << 8);
    uint16_t wLength = (uint16_t)s[6] | ((uint16_t)s[7] << 8);
    uint8_t type = (uint8_t)((wValue >> 8) & 0xFFU);
    uint8_t idx = (uint8_t)(wValue & 0xFFU);
    uint8_t bRequestType = (uint8_t)(bm & 0x60U);

    if (bRequestType == 0x00U) {                       /* standard */
        switch (req) {
        case 0x00: { static uint16_t zero; ep0_start_in((const uint8_t *)&zero, 2, wLength); break; }
        case 0x01: case 0x03: ep0_status_in(); break;  /* CLEAR/SET_FEATURE */
        case 0x05:                                     /* SET_ADDRESS */
            /* DWC2 drivers program DAD before the status stage; the core
             * completes the status IN at the old address. */
            g_addr = (uint8_t)(wValue & 0x7FU);
            R(D_DCFG) = (R(D_DCFG) & ~(0x7FUL << 4)) | ((uint32_t)g_addr << 4);
            ep0_status_in();
            break;
        case 0x06: {                                   /* GET_DESCRIPTOR */
            uint32_t len = 0;
            const uint8_t *p = desc_ptr(type, idx, &len);
            if (p != 0 && len > 0) ep0_start_in(p, len, wLength); else ep0_stall();
            break; }
        case 0x08: { uint8_t c = g_configured ? 1U : 0U; ep0_start_in(&c, 1, wLength); break; }
        case 0x09:                                     /* SET_CONFIGURATION */
            if ((wValue & 0xFFU) != 0) { g_configured = 1; cdc_endpoints_configure(); }
            else { g_configured = 0; cdc_endpoints_unconfigure(); }
            ep0_status_in();
            break;
        case 0x0A: { uint8_t z = 0; ep0_start_in(&z, 1, wLength); break; } /* GET_INTERFACE */
        case 0x0B: ep0_status_in(); break;             /* SET_INTERFACE */
        default: ep0_stall(); break;
        }
    } else if (bRequestType == 0x20U) {                /* CDC class */
        switch (req) {
        case 0x20:                                     /* SET_LINE_CODING: data OUT */
            ep0_state = EP0_DATA_OUT;
            ep0_out_want = 7;
            R(OUTEP_OFF(0) + EP_TSIZ) = (1UL << 19) | 64UL; /* PKTCNT=1, XFRSIZ=64 */
            R(OUTEP_OFF(0) + EP_CTL) |= (1UL << 31) | (1UL << 26);
            break;
        case 0x21: ep0_start_in(line_coding, 7, wLength); break;  /* GET_LINE_CODING */
        case 0x22: g_dtr = (wValue & 1U) ? 1U : 0U; ep0_status_in(); break; /* SET_CONTROL_LINE_STATE */
        case 0x23: {                                   /* SEND_BREAK: wValue = ms (0xFFFF = indefinite, 0 = stop) */
            if (wValue == 0) {
                g_break_until = 0;
                hp_uart_break(HP_UART_1, 0);
            } else {
                hp_uart_break(HP_UART_1, 1);
                g_break_until = (wValue == 0xFFFFU) ? 0xFFFFFFFFUL
                                                    : (hp_ticks_ms() + wValue);
            }
            ep0_status_in();
            break;
        }
        default: ep0_status_in(); break;
        }
    } else {
        ep0_status_in();
    }
}

/* ---------------- event handlers ---------------- */
static void on_usb_reset(void)
{
    g_configured = 0;
    g_addr = 0;
    ep0_state = EP0_IDLE;
    ep0_tx_ptr = (const uint8_t *)0;
    ep0_tx_left = 0;
    R(D_DCFG) &= ~(0x7FUL << 4);                       /* clear device address */
    fifo_flush_rx();
    fifo_flush_tx_all();
    R(G_GRXFSIZ) = RXFIFO_WORDS;
    R(G_DIEPTXF0) = (TX0_WORDS << 16) | RXFIFO_WORDS;
    R(G_DIEPTXF1) = (TX1_WORDS << 16) | (RXFIFO_WORDS + TX0_WORDS);
    R(G_DIEPTXF2) = (TX2_WORDS << 16) | (RXFIFO_WORDS + TX0_WORDS + TX1_WORDS);
    R(D_DCTL) |= (1UL << 10);                          /* CGONAK */
}

static void on_enum_done(void)
{
    R(D_DAINTMSK) = (1UL << 16) | 1UL;                 /* EP0 OUT + IN */
    R(D_DOEPMSK) = (1UL << 3) | (1UL << 0) | (1UL << 4) | (1UL << 5); /* STUP|XFR|OTEPD|OTEPSPR */
    R(D_DIEPMSK) = (1UL << 0);                         /* XFRCM */
    R(D_DIEPEMPMSK) = 0;
    R(INEP_OFF(0) + EP_CTL) &= ~0x03UL;                /* MPSIZ0=0 -> 64 bytes, keep USBAEP */
    R(INEP_OFF(0) + EP_CTL) |= (1UL << 15);            /* USBAEP */
    /* Slave-mode EP0 OUT setup receive: STUPCNT=3, PKTCNT=0 (TinyUSB sequence). */
    R(OUTEP_OFF(0) + EP_TSIZ) |= (3UL << 29);
    R(OUTEP_OFF(0) + EP_CTL) &= ~0x03UL;
    R(OUTEP_OFF(0) + EP_CTL) |= (1UL << 15) | (1UL << 31) | (1UL << 26); /* USBAEP|EPENA|CNAK */
    ep0_state = EP0_IDLE;
}

static void on_rx_fifo(void)
{
    uint32_t grx = R(G_GRXSTSP);
    uint32_t pktsts = (grx >> 17) & 0xFUL;
    uint32_t bcnt = (grx >> 4) & 0x7FFUL;
    uint32_t ep = grx & 0xFUL;
    uint8_t buf[64];

    switch (pktsts) {
    case 0x06: /* SETUP packet: stash request, answered on DOEP STUP */
        if (ep == 0) {
            uint32_t n = bcnt >= 8U ? 8U : bcnt;
            fifo_read_rx(ep0_setup_req, n);
            for (uint32_t i = n; i < 8U; i++) ep0_setup_req[i] = 0;
        } else {
            fifo_drain_rx(bcnt);
        }
        break;
    case 0x02: /* OUT data packet */
        if (bcnt > 0) {
            uint32_t n = bcnt > 64U ? 64U : bcnt;
            fifo_read_rx(buf, n);
            if (bcnt > n) fifo_drain_rx(bcnt - n);
            if (ep == 1) {
                for (uint32_t i = 0; i < n; i++) rxrb_put(buf[i]);
            } else if (ep == 0 && ep0_state == EP0_DATA_OUT) {
                uint32_t m = n > sizeof(ep0_out_buf) ? (uint32_t)sizeof(ep0_out_buf) : n;
                for (uint32_t i = 0; i < m; i++) ep0_out_buf[i] = buf[i];
                if (m >= 7U) {
                    for (uint32_t i = 0; i < 7U; i++) line_coding[i] = ep0_out_buf[i];
                    line_coding_version++;
                }
                (void)ep0_out_want;
                ep0_status_in();                       /* status stage IN */
            }
        }
        break;
    case 0x04: /* SETUP complete: re-arm SETUP receive, then answer the request */
        if (ep == 0) {
            R(OUTEP_OFF(0) + EP_TSIZ) |= (3UL << 29);   /* STUPCNT |= 3 */
            R(OUTEP_OFF(0) + EP_INT) = (1UL << 3) | (1UL << 5); /* clear SETUP|OTEPSPR */
            handle_setup_request();
        }
        break;
    case 0x03: /* OUT transfer complete */
        break;
    default:
        if (bcnt > 0) fifo_drain_rx(bcnt);
        break;
    }
}

static void on_out_ep_int(uint8_t ep)
{
    volatile uint32_t *intr = (volatile uint32_t *)(USB_BASE + OUTEP_OFF(ep) + EP_INT);
    uint32_t e = *intr;

    if (ep == 0) {
        /* EP0 OUT events are handled via RXFLVL (SETUP_DONE) in slave mode;
         * here we only clear pending bits. */
        (void)e;
    } else if (ep == 1) {
        if ((e & EPINT_XFRC) != 0) ep1_out_arm();
    }
    *intr = e; /* write-1-to-clear */
}

static void on_in_ep_int(uint8_t ep)
{
    volatile uint32_t *intr = (volatile uint32_t *)(USB_BASE + INEP_OFF(ep) + EP_INT);
    uint32_t e = *intr;

    if (ep == 0 && (e & EPINT_XFRC) != 0) {
        if (ep0_state == EP0_DATA_IN && ep0_tx_left > 0) {
            uint32_t pkt = ep0_tx_left > EP0_MPS ? EP0_MPS : ep0_tx_left;
            if (ep_in_queue(0, ep0_tx_ptr, pkt)) {
                ep0_tx_ptr += pkt;
                ep0_tx_left -= pkt;
            }
        } else {
            ep0_state = EP0_IDLE;
            ep0_tx_ptr = (const uint8_t *)0;
            ep0_tx_left = 0;
            /* Arm EP0 OUT for the status stage (OUT ZLP for control reads,
             * next SETUP for control writes): PKTCNT |= 1, EPENA|CNAK. */
            R(OUTEP_OFF(0) + EP_TSIZ) |= (1UL << 19);
            R(OUTEP_OFF(0) + EP_CTL) |= (1UL << 31) | (1UL << 26) | (1UL << 15);
        }
    }
    *intr = e;
}

/* ---------------- public API ---------------- */
void hp_usb_cdc_init(void)
{
    hp_gpio_init_pin(HP_USB_DM, HP_GPIO_AF, HP_PUPD_NONE, 10);
    hp_gpio_init_pin(HP_USB_DP, HP_GPIO_AF, HP_PUPD_NONE, 10);

    R(G_GCCFG) |= (1UL << 21);                         /* NOVBUSSENS */
    RCC->AHB2ENR |= RCC_AHB2ENR_OTGFSEN;
    while ((R(G_GRSTCTL) & (1UL << 31)) == 0) {}       /* AHBIDL */

    R(G_GUSBCFG) &= ~((1UL << 8) | (0xFUL << 10));     /* clear SRPCAP, TRDT */
    R(G_GUSBCFG) |= (1UL << 30) | (6UL << 10);         /* FDMOD, TRDT=6 (168MHz) */
    R(G_GUSBCFG) |= (1UL << 6);                        /* PHYSEL: embedded FS PHY */
    R(G_GCCFG) |= (1UL << 21);                         /* NOVBUSSENS */

    /* Core soft reset after PHY select (HAL sequence for embedded FS PHY). */
    while ((R(G_GRSTCTL) & (1UL << 31)) == 0) {}
    R(G_GRSTCTL) |= (1UL << 0);                        /* CSRST */
    while ((R(G_GRSTCTL) & (1UL << 0)) != 0) {}
    for (volatile int i = 0; i < 5000; i++) {}
    R(G_GCCFG) |= (1UL << 21);                         /* NOVBUSSENS (reset clears it) */
    /* CSRST resets TRDT to 5; re-apply USB config AFTER the reset. */
    R(G_GUSBCFG) &= ~((1UL << 8) | (0xFUL << 10));
    R(G_GUSBCFG) |= (1UL << 30) | (1UL << 6) | (6UL << 10); /* FDMOD|PHYSEL|TRDT=6 */

    R(G_PCGCCTL) = 0;                                  /* start PHY clock */
    R(D_DCTL) |= (1UL << 1);                           /* SDIS: soft disconnect */
    R(D_DCFG) &= ~(0x7FUL << 4);
    R(D_DCFG) |= 3UL | (1UL << 2);                     /* DSPD=FS(3), NZLSOHSK */

    R(G_GINTMSK) = GINT_USBRST | GINT_ENUMDNE | GINT_RXFLVL | GINT_OEPINT | GINT_IEPINT;
    R(G_GINTSTS) = 0xFFFFFFFFUL;
    R(G_GAHBCFG) |= 1UL;                               /* GINT */

    /* Power the transceiver and connect (ST GCCFG_PWRDWN semantics for FS PHY). */
    R(G_GCCFG) |= (1UL << 16);
    R(D_DCTL) &= ~(1UL << 1);

    g_configured = 0;
    g_addr = 0;
    ep0_state = EP0_IDLE;
    ep0_tx_ptr = (const uint8_t *)0;
    ep0_tx_left = 0;
    rx_head = 0;
    rx_tail = 0;
}

void hp_usb_cdc_poll(void)
{
    if (g_break_until != 0 && g_break_until != 0xFFFFFFFFUL &&
        (int32_t)(hp_ticks_ms() - g_break_until) >= 0) {
        g_break_until = 0;
        hp_uart_break(HP_UART_1, 0);
    }
    uint32_t sts = R(G_GINTSTS);

    if ((sts & GINT_USBRST) != 0) {
        R(G_GINTSTS) = GINT_USBRST;
        evt_reset++;
        on_usb_reset();
    } else if ((sts & GINT_ENUMDNE) != 0) {
        R(G_GINTSTS) = GINT_ENUMDNE;
        evt_enum++;
        on_enum_done();
    } else if ((sts & GINT_RXFLVL) != 0) {
        evt_rx++;
        on_rx_fifo();
    } else if ((sts & GINT_OEPINT) != 0) {
        evt_out++;
        uint32_t daint = *(volatile uint32_t *)(USB_BASE + 0x818UL);
        if ((daint & (1UL << 16)) != 0) on_out_ep_int(0);
        else if ((daint & (1UL << 17)) != 0) on_out_ep_int(1);
    } else if ((sts & GINT_IEPINT) != 0) {
        evt_in++;
        uint32_t daint = *(volatile uint32_t *)(USB_BASE + 0x818UL);
        if ((daint & (1UL << 0)) != 0) on_in_ep_int(0);
        else if ((daint & (1UL << 1)) != 0) on_in_ep_int(1);
        else if ((daint & (1UL << 2)) != 0) on_in_ep_int(2);
    }
    /* SOF / suspend flags are read-only status here; ignore. */
    (void)GINT_SOF; (void)GINT_ESUSP; (void)GINT_USBSUSP;
}

void hp_usb_cdc_write(const uint8_t *data, uint32_t len)
{
    if (!g_configured) return;
    while (len > 0) {
        uint32_t pkt = len > 64U ? 64U : len;
        uint32_t words = (pkt + 3U) / 4U;
        uint32_t guard = 200000U;
        while (((R(INEP_OFF(1) + EP_CTL) & (1UL << 31)) != 0 ||
                ep_tx_space(1) < words) && guard > 0) {
            hp_usb_cdc_poll();
            guard--;
        }
        if (!ep_in_queue(1, data, pkt)) return;
        data += pkt;
        len -= pkt;
    }
}

int hp_usb_cdc_try_write(const uint8_t *data, uint32_t len)
{
    if (!g_configured) return 0;
    if (len > 64U) len = 64U;
    return ep_in_queue(1, data, len);
}

void hp_usb_cdc_putc(char c)
{
    if (c == '\n') {
        const uint8_t crlf[2] = { '\r', '\n' };
        hp_usb_cdc_write(crlf, 2);
    } else {
        uint8_t b = (uint8_t)c;
        hp_usb_cdc_write(&b, 1);
    }
}

void hp_usb_cdc_puts(const char *s)
{
    while (*s) hp_usb_cdc_putc(*s++);
}

void hp_usb_cdc_soft_disconnect(void)
{
    R(D_DCTL) |= (1UL << 1); /* SDIS */
}

void hp_usb_cdc_soft_reconnect(void)
{
    hp_log("USB soft reconnect...\n");
    hp_delay_ms(50);             /* let the message transmit */
    R(D_DCTL) |= (1UL << 1);     /* SDIS: host sees disconnect */
    g_configured = 0;
    hp_delay_ms(300);
    R(D_DCTL) &= ~(1UL << 1);    /* connect again: host re-enumerates */
}

void hp_usb_cdc_dump(void)
{
    hp_log("USB GINTSTS=%x GINTMSK=%x\n", (unsigned)R(G_GINTSTS), (unsigned)R(G_GINTMSK));
    hp_log("USB GCCFG=%x GUSBCFG=%x GRSTCTL=%x PCGCCTL=%x\n",
           (unsigned)R(G_GCCFG), (unsigned)R(G_GUSBCFG),
           (unsigned)R(G_GRSTCTL), (unsigned)R(G_PCGCCTL));
    hp_log("USB DCFG=%x DCTL=%x DSTS=%x GOTGCTL=%x CID=%x\n",
           (unsigned)R(D_DCFG), (unsigned)R(D_DCTL), (unsigned)R(0x808UL),
           (unsigned)R(0x000UL), (unsigned)R(0x03CUL));
    hp_log("USB configured=%u ep0_state=%d addr=%u\n",
           (unsigned)g_configured, (int)ep0_state, (unsigned)g_addr);
    hp_log("USB events reset=%u enum=%u rx=%u out=%u in=%u\n",
           (unsigned)evt_reset, (unsigned)evt_enum, (unsigned)evt_rx,
           (unsigned)evt_out, (unsigned)evt_in);
    hp_log("USB EP0 DIEPCTL=%x DIEPTSIZ=%x DOEPCTL=%x DOEPTSIZ=%x\n",
           (unsigned)R(INEP_OFF(0) + EP_CTL), (unsigned)R(INEP_OFF(0) + EP_TSIZ),
           (unsigned)R(OUTEP_OFF(0) + EP_CTL), (unsigned)R(OUTEP_OFF(0) + EP_TSIZ));
}
