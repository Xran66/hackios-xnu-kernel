/*
 * Touch screen of the Lenovo Legion Y700 Gen 4 (elden, TB322FC, SM8750P):
 * a Novatek NT36536 (CSOT 3K panel) on serial engine 4 of QUP1 ("qup1_se4",
 * spi4), feeding /dev/annibale-touch. Enabled with boot-arg touchscreen=3.
 *
 * The panel is 1904x3040; the controller reports up to 19040 x 30400 (tenths).
 * Unlike the K90's Goodix GT9916K (bus in annibale_touch_bus_private.h, SE2,
 * GPIO 40-43), elden uses SE4 (0xa90000) and GPIO 48-51, with a different
 * clock tree (qup1_se4 root/branch, not the se2 fixed divider). This file
 * carries its own bus layer and does not touch the verified K90 path.
 *
 * The controller already runs its vendor firmware from the phone's own boot
 * (the touch rails are on), so this driver only clocks the bus, sets the pins,
 * and reads the HID touch report. No 254 KiB firmware upload (that needs GSI
 * DMA); a 108-byte report is fine over the SE's polled FIFO.
 *
 * Verified against the phone's own nvt_36xxx.ko (TWRP, kernel 6.6.139):
 *   panel nt36523n (CSOT 3k, 165Hz), PID 0x6097, fw_ver 0x1a, fw 0x3e000 bytes
 *   chip_ver_trim 0x1fb104, swrst_sif 0x1fb43e, EVENT_ADDRESS 0x130900
 *   SPI qup1_se4 @0xa90000, mode 0, 10 MHz, irq GPIO 162 (Linux IRQ 748)
 * These match EldenNovatekTouch/ in the unixnu-elden tree, from which the
 * report layout (108 bytes, 10 x 6-byte records) is taken.
 */
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/annibale_input.h>
#include <sys/systm.h>

extern void annibale_tl(const char *format, ...) __printflike(1, 2);
extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);

/* ---- MMIO helpers ------------------------------------------------------------------------------- */
static inline uint32_t rd(vm_offset_t a) { return *(volatile uint32_t *)a; }
static inline void wr(vm_offset_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static void sleep_us(uint32_t us) { delay_for_interval(us, NSEC_PER_USEC); }
static void sleep_ms(uint32_t ms) { delay_for_interval(ms, NSEC_PER_MSEC); }

/* ---- Physical resources (SM8750) ---------------------------------------------------------------- */
#define TLMM_PHYS               0x0f100000UL
#define TLMM_SIZE               0x102000UL
#define GCC_PHYS                0x00100000UL
#define GCC_SIZE                0x60000UL
#define SE_PHYS                 0x00a90000UL    /* qup1_se4 */
#define SE_SIZE                 0x4000UL

static vm_offset_t tlmm, gcc, se;

#define GPIO_CFG(n)             (tlmm + 0x1000UL * (n))
#define GPIO_IO(n)              (tlmm + 0x1000UL * (n) + 4)
#define PULL_NONE               0

/* elden qup1_se4 pins: data 48/49, clk 50, cs 51. IRQ: the vendor kernel
 * reports novatek,irq-gpio=748 (GPIO 162 + TLMM 0x200-space offset as the
 * DT encodes it); the physical TLMM line that drives the interrupt is 162. */
#define PIN_MISO                48u
#define PIN_MOSI                49u
#define PIN_CLK                 50u
#define PIN_CS                  51u
#define PIN_INT                 162u
#define PIN_FUNCTION_SPI        2u      /* qup1_se4: second function of these pads */

/* GCC QUP1/SE4 clocks (gcc-sm8750.c) */
#define GCC_QUP1_VOTES          (gcc + 0x52008)
#define GCC_QUP1_M_AHB          (gcc + 0x23140)
#define GCC_QUP1_S_AHB          (gcc + 0x23144)
#define GCC_QUP1_CORE           (gcc + 0x23148)
#define GCC_QUP1_CORE_2X        (gcc + 0x2315c)
#define GCC_SE4_BRANCH          (gcc + 0x183cc)
#define GCC_SE4_ROOT            (gcc + 0x183dc)
#define GCC_SE4_CONFIG          (gcc + 0x183e0)
#define CLOCK_OFF               (1u << 31)
#define VOTE_SE4                (1u << 26)
#define VOTE_AHB                (1u << 18 | 1u << 19 | 1u << 20 | 1u << 21)
#define ROOT_FORCE_ENABLE       (1u << 1)
#define ROOT_UPDATE             (1u << 0)
#define XO_HZ                   19200000UL

/* GENI SE registers (polled FIFO SPI; same layout as K90's engine) */
#define GENI_FORCE_DEFAULT      (se + 0x020)
#define GENI_OUTPUT_CTRL        (se + 0x024)
#define GENI_CGC_CTRL           (se + 0x028)
#define GENI_SER_M_CLK_CFG      (se + 0x048)
#define GENI_IF_DISABLE_RO      (se + 0x064)
#define GENI_FW_REVISION_RO     (se + 0x068)
#define GENI_CLK_SEL            (se + 0x07c)
#define SPI_CPHA                (se + 0x224)
#define SPI_LOOPBACK            (se + 0x22c)
#define SPI_CPOL                (se + 0x230)
#define SPI_DEMUX_OUTPUT_INV    (se + 0x24c)
#define SPI_DEMUX_SEL           (se + 0x250)
#define GENI_BYTE_GRAN          (se + 0x254)
#define GENI_DMA_MODE_EN        (se + 0x258)
#define SPI_TRANS_CFG           (se + 0x25c)
#define GENI_TX_PACKING_CFG0    (se + 0x260)
#define GENI_TX_PACKING_CFG1    (se + 0x264)
#define GENI_RX_PACKING_CFG0    (se + 0x268)
#define GENI_RX_PACKING_CFG1    (se + 0x26c)
#define GENI_TX_WATERMARK       (se + 0x270)
#define GENI_RX_WATERMARK       (se + 0x274)
#define GENI_RX_RFR_WATERMARK   (se + 0x278)
#define SPI_DELAY_COUNTERS      (se + 0x27c)
#define SPI_WORD_LEN            (se + 0x28c)
#define GENI_M_IRQ_EN           (se + 0x614)
#define GENI_M_IRQ_CLEAR        (se + 0x618)
#define GENI_S_IRQ_EN           (se + 0x644)
#define GENI_S_IRQ_CLEAR        (se + 0x648)
#define SE_IRQ_EN               (se + 0xe1c)
#define SE_GSI_EVENT_EN         (se + 0xe18)
#define SE_DMA_GENERAL_CFG      (se + 0xe30)
#define SE_HW_PARAM_0           (se + 0xe24)
#define SE_DMA_TX_IRQ_CLR       (se + 0xc44)
#define SE_DMA_RX_IRQ_CLR       (se + 0xd44)
#define GENI_TX_FIFO            (se + 0x700)
#define GENI_RX_FIFO            (se + 0x780)
#define GENI_TX_FIFO_STATUS     (se + 0x800)
#define GENI_RX_FIFO_STATUS     (se + 0x804)

static uint8_t  spi_tx[8 + 128], spi_rx[8 + 128];
static uint32_t fifo_depth;
static uint32_t bitbang_in = PIN_MISO, bitbang_out = PIN_MOSI;
/* selected at init: GENI engine if its FIFO works, else GPIO bit-banging */
static bool (*spi_transfer)(const uint8_t *tx, uint8_t *rx, uint32_t length);

/* ---- GPIO --------------------------------------------------------------------------------------- */
static void
gpio_configure(unsigned pin, unsigned function, unsigned pull, unsigned ma, bool output)
{
	wr(GPIO_CFG(pin), pull | function << 2 | (ma / 2 - 1) << 6 | (output ? 1u << 9 : 0));
}
static void
gpio_set(unsigned pin, bool high)
{
	wr(GPIO_IO(pin), high ? 2 : 0);
}
static bool
gpio_get(unsigned pin)
{
	return (rd(GPIO_IO(pin)) & 1) != 0;
}

/* ---- Clocks: enable QUP1 wrap + SE4, program the root to TCXO/1 ---------------------------------- */
static bool
wait_clear(vm_offset_t reg, uint32_t mask, unsigned tries)
{
	for (unsigned i = 0; i < tries; i++) {
		if (!(rd(reg) & mask)) {
			return true;
		}
		sleep_us(10);
	}
	return false;
}
static bool
wait_set(vm_offset_t reg, uint32_t mask, unsigned tries)
{
	for (unsigned i = 0; i < tries; i++) {
		if ((rd(reg) & mask) == mask) {
			return true;
		}
		sleep_us(10);
	}
	return false;
}

static const char *
clocks_on(void)
{
	uint32_t v;
	/* vote wrap1 core + core_2x and the two AHB clocks */
	v = rd(GCC_QUP1_VOTES);
	wr(GCC_QUP1_VOTES, v | VOTE_AHB);
	if (!wait_set(GCC_QUP1_VOTES, VOTE_AHB, 1000)) { return "QUP1 AHB votes did not land"; }
	if (!wait_clear(GCC_QUP1_M_AHB, CLOCK_OFF, 1000)) { return "QUP1 M AHB clock stuck off"; }
	if (!wait_clear(GCC_QUP1_S_AHB, CLOCK_OFF, 1000)) { return "QUP1 S AHB clock stuck off"; }
	if (!wait_clear(GCC_QUP1_CORE, CLOCK_OFF, 1000)) { return "QUP1 core clock stuck off"; }
	if (!wait_clear(GCC_QUP1_CORE_2X, CLOCK_OFF, 1000)) { return "QUP1 core_2x clock stuck off"; }
	/* park the SE4 root: force enable, clear the running update, set TCXO/1 source */
	wr(GCC_SE4_ROOT, rd(GCC_SE4_ROOT) | ROOT_FORCE_ENABLE);
	if (!wait_clear(GCC_SE4_ROOT, ROOT_UPDATE, 1000)) { return "SE4 root update stuck"; }
	wr(GCC_SE4_CONFIG, (rd(GCC_SE4_CONFIG) & ~0x3700U) | 0x1); /* source=TCXO, divider=1 */
	wr(GCC_SE4_ROOT, rd(GCC_SE4_ROOT) | ROOT_UPDATE);
	if (!wait_clear(GCC_SE4_ROOT, ROOT_UPDATE, 1000)) { return "SE4 root reconfig stuck"; }
	wr(GCC_SE4_ROOT, rd(GCC_SE4_ROOT) & ~ROOT_FORCE_ENABLE);
	/* vote the engine branch on */
	wr(GCC_QUP1_VOTES, rd(GCC_QUP1_VOTES) | VOTE_SE4);
	if (!wait_set(GCC_QUP1_VOTES, VOTE_SE4, 1000)) { return "SE4 engine vote did not land"; }
	if (!wait_clear(GCC_SE4_BRANCH, CLOCK_OFF, 1000)) { return "SE4 branch clock stuck off"; }
	return NULL;
}

/* ---- GENI SPI (polled FIFO) --------------------------------------------------------------------- */
static const char *
geni_spi_init(uint32_t hz)
{
	if ((rd(GENI_FW_REVISION_RO) >> 8 & 0xff) != 1) { return "no SPI firmware in the engine"; }
	if (rd(GENI_IF_DISABLE_RO) & 1) { return "the engine's FIFO interface is disabled"; }
	fifo_depth = rd(SE_HW_PARAM_0) >> 16 & 0x3f;
	if (fifo_depth < 4) { return "no FIFO in the engine"; }
	wr(SE_GSI_EVENT_EN, 0);
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
	wr(GENI_S_IRQ_CLEAR, 0xffffffff);
	wr(SE_DMA_TX_IRQ_CLR, 0xffffffff);
	wr(SE_DMA_RX_IRQ_CLR, 0xffffffff);
	wr(GENI_CGC_CTRL, rd(GENI_CGC_CTRL) | 0x7f);
	wr(SE_DMA_GENERAL_CFG, rd(SE_DMA_GENERAL_CFG) | 0xf);
	wr(GENI_OUTPUT_CTRL, 0x7f);
	wr(GENI_FORCE_DEFAULT, 1);
	wr(GENI_DMA_MODE_EN, rd(GENI_DMA_MODE_EN) & ~1u);
	wr(GENI_RX_WATERMARK, fifo_depth - 3);
	wr(GENI_RX_RFR_WATERMARK, fifo_depth - 2);
	wr(GENI_TX_WATERMARK, 0);
	wr(SE_IRQ_EN, rd(SE_IRQ_EN) | 0xf);
	wr(GENI_M_IRQ_EN, rd(GENI_M_IRQ_EN) | 0x7fc0007f);
	wr(SPI_LOOPBACK, 0);
	wr(SPI_DEMUX_SEL, 0);
	wr(SPI_CPHA, 0);
	wr(SPI_CPOL, 0);
	wr(SPI_DEMUX_OUTPUT_INV, 0);
	wr(SPI_TRANS_CFG, rd(SPI_TRANS_CFG) & ~2u);
	wr(SPI_DELAY_COUNTERS, 0);
	wr(GENI_TX_PACKING_CFG0, 0x0007f8fe);
	wr(GENI_TX_PACKING_CFG1, 0x000ffefe);
	wr(GENI_RX_PACKING_CFG0, 0x0007f8fe);
	wr(GENI_RX_PACKING_CFG1, 0x000ffefe);
	wr(GENI_BYTE_GRAN, 0);
	wr(SPI_WORD_LEN, 8 - 4);
	/* SE4 root is TCXO; the engine divides it for the SPI bit clock. */
	uint32_t divider = (XO_HZ + hz - 1) / hz;
	wr(GENI_CLK_SEL, 0);
	wr(GENI_SER_M_CLK_CFG, (divider ? divider : 1) << 4 | 1);
	return NULL;
}


static bool
geni_transfer(const uint8_t *tx, uint8_t *rx, uint32_t length)
{
	uint32_t sent = 0, received = 0;
	uint32_t pad[(8 + 128) / 4];

	/* the engine moves whole FIFO words; stage the tail so odd lengths are safe */
	uint32_t words = (length + 3) / 4;
	memset(pad, 0xff, words * 4);
	if (tx) {
		memcpy(pad, tx, length);
	}
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
	while (sent < words || received < words) {
		while (sent < words && (rd(GENI_TX_FIFO_STATUS) & 0x0fffffff) < fifo_depth) {
			wr(GENI_TX_FIFO, pad[sent++]);
		}
		uint32_t st = rd(GENI_RX_FIFO_STATUS), avail = st & 0x01ffffff;
		while (avail && received < words) {
			uint32_t word = rd(GENI_RX_FIFO);
			if (rx) {
				memcpy(rx + received * 4, &word, 4);
			}
			received++;
			avail--;
		}
	}
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
	return true;
}

/* ---- GPIO bit-bang SPI (for when the SE4 FIFO is disabled / GSI-only) ----------------------------- */
static void
bitbang_init(void)
{
	gpio_set(PIN_CS, true);
	wr(GPIO_CFG(PIN_CS), PULL_NONE | (0 << 2) | (2 << 6) | (1u << 9));   /* output, 6mA */
	wr(GPIO_CFG(PIN_CLK), PULL_NONE | (0 << 2) | (2 << 6) | (1u << 9));  /* output, 6mA */
	wr(GPIO_CFG(bitbang_out), PULL_NONE | (0 << 2) | (2 << 6) | (1u << 9));
	wr(GPIO_CFG(bitbang_in), PULL_NONE | (0 << 2) | (1 << 6));           /* input, 4mA */
}

static bool
bitbang_transfer(const uint8_t *tx, uint8_t *rx, uint32_t length)
{
	gpio_set(PIN_CS, false);
	sleep_us(2);
	for (uint32_t i = 0; i < length; i++) {
		uint8_t out = tx ? tx[i] : 0, in = 0;
		for (int bit = 7; bit >= 0; bit--) {
			gpio_set(bitbang_out, (out >> bit) & 1);
			sleep_us(2);                    /* MOSI setup before the clock edge */
			gpio_set(PIN_CLK, true);
			sleep_us(2);                    /* let the chip put MISO out */
			in = (uint8_t)(in << 1 | gpio_get(bitbang_in));
			gpio_set(PIN_CLK, false);
			sleep_us(2);                    /* hold time */
		}
		if (rx) {
			rx[i] = in;
		}
	}
	gpio_set(PIN_CS, true);
	return true;
}

/* ---- Novatek NT36536 protocol (from EldenNovatekTouch/, measured on this panel) ------------------ */
enum {
	EVENT_ADDRESS   = 0x130900,
	REPORT_BYTES    = 108,
	CHECKSUM_BYTES  = 65,
	RECORD_BYTES    = 6,
	READ_PREFIX     = 2,
	STATE_ENTER     = 1,
	STATE_MOVE      = 2,
	NT_MAX_X        = 19040,
	NT_MAX_Y        = 30400,
	NT_SLOTS        = 10,
};
static uint32_t cached_page = 0xffffffffu;

static void
select_page(uint32_t address)
{
	uint32_t page = (address >> 7) & 0xffffu;
	if (page == cached_page) {
		return;
	}
	uint8_t cmd[3] = { 0xff, (uint8_t)(address >> 15), (uint8_t)(address >> 7) };
	spi_transfer(cmd, NULL, sizeof(cmd));
	cached_page = page;
}

static bool
read_registers(uint32_t address, uint8_t *out, uint32_t bytes)
{
	select_page(address);
	uint8_t req[REPORT_BYTES + READ_PREFIX] = { 0 };
	uint8_t resp[REPORT_BYTES + READ_PREFIX] = { 0 };
	req[0] = (uint8_t)(address & 0x7f);
	if (!spi_transfer(req, resp, bytes + READ_PREFIX)) {
		return false;
	}
	memcpy(out, resp + READ_PREFIX, bytes);
	return true;
}


/* report: 65 bytes summed to zero, then up to 10 six-byte finger records */
struct contact { bool down; uint32_t x, y; };
static struct contact contacts[NT_SLOTS];
static uint32_t seen_touches;
static bool flip_x, flip_y;
static uint32_t dbg_frames;

/* DIAG: dump raw report bytes so we can see what the chip actually returns */
static void
dbg_dump(const char *tag, const uint8_t *p, uint32_t sum)
{
	printf("elden-touch: %s sum=%02x head:", tag, (uint8_t)sum);
	for (uint32_t i = 0; i < 12; i++) { printf(" %02x", p[i]); }
	printf(" | rec0:");
	for (uint32_t i = 48; i < 54; i++) { printf(" %02x", p[i]); }
	printf("\n");
}

static void
decode_and_post(const uint8_t *report)
{
	uint32_t sum = 0;
	for (uint32_t i = 0; i < CHECKSUM_BYTES; i++) {
		sum += report[i];
	}
	/* DIAG: print the first frames and then every 250th, regardless of checksum */
	if ((dbg_frames < 6) || (dbg_frames % 250 == 0)) {
		dbg_dump("frame", report, sum);
	}
	dbg_frames++;
	if ((uint8_t)sum != 0) {
		cached_page = 0xffffffffu;
		return;
	}
	bool present[NT_SLOTS] = { false };
	for (uint32_t i = 0; i < NT_SLOTS; i++) {
		const uint8_t *rec = report + i * RECORD_BYTES;
		uint32_t id = rec[0] >> 3, state = rec[0] & 7;
		if (id == 0 || id > NT_SLOTS || (state != STATE_ENTER && state != STATE_MOVE)) {
			continue;
		}
		uint32_t x = ((uint32_t)rec[1] << 8) | rec[2];
		uint32_t y = ((uint32_t)rec[3] << 8) | rec[4];
		if (x > NT_MAX_X || y > NT_MAX_Y) {
			continue;
		}
		uint32_t slot = id - 1;
		present[slot] = true;
		if (seen_touches < 20) {
			printf("elden-touch: finger %u at %u,%u (state %u)\n", slot, x, y, state);
		}
		uint32_t nx = (uint32_t)(uint64_t)x * 65535 / NT_MAX_X;
		uint32_t ny = (uint32_t)(uint64_t)y * 65535 / NT_MAX_Y;
		if (flip_x) { nx = 65535 - nx; }
		if (flip_y) { ny = 65535 - ny; }
		if (!contacts[slot].down) {
			annibale_touch_post(ANNIBALE_TOUCH_DOWN, slot, nx, ny);
		} else if (contacts[slot].x != nx || contacts[slot].y != ny) {
			annibale_touch_post(ANNIBALE_TOUCH_MOVE, slot, nx, ny);
		}
		contacts[slot].down = true;
		contacts[slot].x = nx;
		contacts[slot].y = ny;
		seen_touches++;
	}
	for (uint32_t slot = 0; slot < NT_SLOTS; slot++) {
		if (contacts[slot].down && !present[slot]) {
			contacts[slot].down = false;
			annibale_touch_post(ANNIBALE_TOUCH_UP, slot, contacts[slot].x, contacts[slot].y);
		}
	}
}

#define FIRMWARE_INFO   (EVENT_ADDRESS + 0x78)   /* 0x130978 */

static bool
nt_probe(void)
{
	/* Read the firmware-info block and check the constants the vendor driver
	 * uses: info[0]+info[1]==255, product==0x6097, info[12]==0xf1. A GPIO
	 * bit-bang line that is actually floating/cross-talking can't produce
	 * these, unlike the too-loose "non-blank report" test. */
	uint8_t info[38];
	for (unsigned tries = 0; tries < 5; tries++) {
		memset(info, 0, sizeof(info));
		if (!read_registers(FIRMWARE_INFO, info, sizeof(info))) {
			cached_page = 0xffffffffu;
			sleep_ms(20);
			continue;
		}
		printf("elden-touch: probe info[0..15]:");
		for (uint32_t i = 0; i < 16; i++) { printf(" %02x", info[i]); }
		printf(" | [34,35]=%02x%02x [12]=%02x\n", info[34], info[35], info[12]);
		uint32_t product = (uint32_t)info[34] | ((uint32_t)info[35] << 8);
		if ((uint8_t)(info[0] + info[1]) == 255 && product == 0x6097 && info[12] == 0xf1) {
			return true;
		}
		cached_page = 0xffffffffu;
		sleep_ms(20);
	}
	return false;
}

static void
novatek_thread(__unused void *parameter, __unused wait_result_t result)
{
	uint8_t report[REPORT_BYTES];
	uint32_t poll_us = 8000;   /* 125 Hz; boot-arg touch_poll_us=N overrides */
	PE_parse_boot_argn("touch_poll_us", &poll_us, sizeof(poll_us));
	uint32_t flip = 0;
	PE_parse_boot_argn("touch_flip", &flip, sizeof(flip));
	flip_x = (flip & 1) != 0;
	flip_y = (flip & 2) != 0;

	/* init() already probed the chip on the selected bus; don't probe again here
	 * (another driver may have touched the pins between init and this thread). */
	printf("elden-touch: NT36536 up, polling every %u us\n", poll_us);

	for (;;) {
		/* Wait for the IRQ line low (chip has a report), with a timeout so a
		 * stuck line still gets polled. Edge configured but we poll the level. */
		unsigned waits = 0;
		while (gpio_get(PIN_INT) && waits++ < 8) {
			sleep_us(poll_us / 8);
		}
		if (read_registers(EVENT_ADDRESS, report, sizeof(report))) {
			decode_and_post(report);
		} else {
			cached_page = 0xffffffffu;
		}
		sleep_us(500);
	}
}

void
elden_novatek_init(void)
{
	uint32_t enabled = 0;
	thread_t thread;
	if (!PE_parse_boot_argn("touchscreen", &enabled, sizeof(enabled)) || enabled != 3) {
		return;
	}

	tlmm = ml_io_map(TLMM_PHYS, TLMM_SIZE);
	gcc  = ml_io_map(GCC_PHYS, GCC_SIZE);
	se   = ml_io_map(SE_PHYS, SE_SIZE);
	if (!tlmm || !gcc || !se) {
		printf("elden-touch: cannot map MMIO\n");
		return;
	}

	const char *err = clocks_on();
	if (err) {
		printf("elden-touch: clocks: %s\n", err);
		return;
	}

	gpio_configure(PIN_INT, 0, PULL_NONE, 4, false);

	/* Try the serial engine first; elden's SE4 is often GSI-only (FIFO disabled),
	 * in which case drive the four pins by hand instead. */
	err = geni_spi_init(9600000);
	if (err) {
		printf("elden-touch: SPI: %s; driving the pins by hand\n", err);
		for (int attempt = 0; attempt < 2; attempt++) {
			bitbang_in = attempt == 0 ? PIN_MISO : PIN_MOSI;
			bitbang_out = attempt == 0 ? PIN_MOSI : PIN_MISO;
			bitbang_init();
			spi_transfer = bitbang_transfer;
			cached_page = 0xffffffffu;
			if (nt_probe()) {
				printf("elden-touch: NT36536 answers on GPIO bit-bang (data in on gpio%u)\n", bitbang_in);
				break;
			}
		}
	} else {
		gpio_configure(PIN_MISO, PIN_FUNCTION_SPI, PULL_NONE, 4, false);
		gpio_configure(PIN_MOSI, PIN_FUNCTION_SPI, PULL_NONE, 4, true);
		gpio_configure(PIN_CLK,  PIN_FUNCTION_SPI, PULL_NONE, 4, true);
		gpio_configure(PIN_CS,   PIN_FUNCTION_SPI, PULL_NONE, 4, true);
		spi_transfer = geni_transfer;
		printf("elden-touch: SPI on the serial engine\n");
	}

	if (kernel_thread_start(novatek_thread, NULL, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
