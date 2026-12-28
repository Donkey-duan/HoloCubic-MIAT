/* st7789_dma.inc - LCD_DMA half of st7789.cpp (included there; not compiled on its own).
 * Pattern of the ESP-IDF spi_master LCD example: every command and data block is one queued
 * transaction, the pre-transfer callback sets D/C from t->user, the hardware drives CS.
 * Pixels are copied, byte-swapped (RGB565 MSB first), into one of NSLOT internal DMA strips of
 * up to 240x24 pixels; a slot is reused only after its transactions have finished. */
#include <Arduino.h>
#include <string.h>
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "st7789.h"

#ifdef FAST_PATH
#define NSLOT      2                     /* one strip on its way, one being filled */
#define STRIP_PX   (240 * 16)
#else
#define NSLOT      3
#define STRIP_PX   (240 * 24)
#endif
#define TR_PER     6                     /* CASET, data, RASET, data, RAMWR, pixels */

static spi_device_handle_t s_dev;
static int s_dc, s_xo, s_yo, s_slot, s_inflight;
static uint32_t *s_buf[NSLOT];
static spi_transaction_t s_tr[NSLOT][TR_PER];
#ifdef FAST_PATH
static int s_pend[NSLOT];                /* transactions of each strip still queued */
static int s_wx = -1, s_ww, s_wy;        /* the open window: first column, width, next row (-1: none) */
#endif

static void IRAM_ATTR pre_cb(spi_transaction_t *t)
{
	gpio_set_level((gpio_num_t)s_dc, (int)(intptr_t)t->user);
}

static void small(spi_transaction_t *t, int dc, const uint8_t *v, int n);

static void drain_to(int max_inflight)
{
	spi_transaction_t *r;
	while (s_inflight > max_inflight) {
		spi_device_get_trans_result(s_dev, &r, portMAX_DELAY);
		s_inflight--;
#ifdef FAST_PATH
		s_pend[(r - &s_tr[0][0]) / TR_PER]--;
#endif
	}
}

static void cmd_data(uint8_t c, const uint8_t *d, int n)        /* blocking, init only */
{
	spi_transaction_t t;
	drain_to(0);
#ifdef FAST_PATH
	s_wx = -1;
#endif
	memset(&t, 0, sizeof t);
	t.length = 8; t.tx_data[0] = c; t.flags = SPI_TRANS_USE_TXDATA; t.user = (void *)0;
	spi_device_polling_transmit(s_dev, &t);
	if (n) {
		memset(&t, 0, sizeof t);
		t.length = 8 * n; t.tx_buffer = d; t.user = (void *)1;
		spi_device_polling_transmit(s_dev, &t);
	}
}

void st7789_init(int sck, int mosi, int cs, int dc, int rst, uint32_t hz,
                 uint8_t madctl, int invert, int col_offset, int row_offset)
{
	uint8_t v;
	s_dc = dc; s_xo = col_offset; s_yo = row_offset;
	pinMode(dc, OUTPUT); digitalWrite(dc, HIGH);
	if (rst >= 0) {
		pinMode(rst, OUTPUT);
		digitalWrite(rst, HIGH); delay(10);
		digitalWrite(rst, LOW);  delay(10);
		digitalWrite(rst, HIGH); delay(120);
	}
	spi_bus_config_t b;
	memset(&b, 0, sizeof b);
	b.mosi_io_num = mosi; b.miso_io_num = -1; b.sclk_io_num = sck;
	b.quadwp_io_num = -1; b.quadhd_io_num = -1; b.max_transfer_sz = STRIP_PX * 2;
	spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO);
	spi_device_interface_config_t d;
	memset(&d, 0, sizeof d);
	d.clock_speed_hz = (int)hz; d.mode = 0; d.spics_io_num = cs;
	d.queue_size = NSLOT * TR_PER; d.pre_cb = pre_cb; d.flags = SPI_DEVICE_NO_DUMMY;
	spi_bus_add_device(SPI2_HOST, &d, &s_dev);
#ifndef FAST_PATH                                  /* there acquire_slot() takes them for the first picture */
	for (int i = 0; i < NSLOT; i++)
		s_buf[i] = (uint32_t *)heap_caps_malloc(STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
#endif
	cmd_data(0x01, NULL, 0); delay(150);           /* SWRESET */
	cmd_data(0x11, NULL, 0); delay(120);           /* SLPOUT  */
	v = 0x55; cmd_data(0x3A, &v, 1);               /* COLMOD: 16 bit/pixel */
	cmd_data(0x36, &madctl, 1);                    /* MADCTL: orientation / mirror */
#ifdef LCD_WS_PANEL                              /* the vendor's power and gamma settings */
	for (unsigned i = 0; i < sizeof k_ws_lcd / sizeof k_ws_lcd[0]; i++) cmd_data(k_ws_lcd[i].cmd, k_ws_lcd[i].d, k_ws_lcd[i].n);
#endif
	if (invert) cmd_data(0x21, NULL, 0);           /* INVON: IPS panel */
	cmd_data(0x13, NULL, 0); delay(10);            /* NORON */
	cmd_data(0x29, NULL, 0); delay(20);            /* DISPON */
}

static void small(spi_transaction_t *t, int dc, const uint8_t *v, int n)
{
	memset(t, 0, sizeof *t);
	t->length = 8 * n; t->flags = SPI_TRANS_USE_TXDATA; t->user = (void *)(intptr_t)dc;
	memcpy(t->tx_data, v, n);
}

#ifdef FAST_PATH
int st7789_acquire(void)
{
	if (!s_buf[0]) {
		uint8_t *b = (uint8_t *)heap_caps_aligned_alloc(16, NSLOT * STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
		for (int i = 0; b && i < NSLOT; i++) s_buf[i] = (uint32_t *)(b + i * STRIP_PX * 2);
	}
	return s_buf[0] != NULL;
}
#endif

static int acquire_slot(void)                   /* a strip buffer whose last strip has been sent */
{
	int k = s_slot;
	s_slot = (s_slot + 1) % NSLOT;
#ifdef FAST_PATH
	while (s_pend[k]) drain_to(s_inflight - 1);
	st7789_acquire();                                /* already there for every picture; this is the clear at power-on */
#else
	drain_to((NSLOT - 1) * TR_PER);
#endif
	return k;
}

static void queue_slot(int k, int x, int y, int w, int h)
{
	spi_transaction_t *t = s_tr[k];
	uint8_t c[4];
	int x0 = x + s_xo, x1 = x + w - 1 + s_xo, y0 = y + s_yo, y1 = y + h - 1 + s_yo, first = 0;
#ifdef FAST_PATH
	/* the window stays open down to the last row, so strips that follow each other need no new commands */
	if (x == s_wx && w == s_ww && y == s_wy) first = TR_PER - 1;
	y1 = 239 + s_yo;
	s_wx = x; s_ww = w; s_wy = y + h;
#endif
	c[0] = 0x2A; small(&t[0], 0, c, 1);
	c[0] = x0 >> 8; c[1] = x0; c[2] = x1 >> 8; c[3] = x1; small(&t[1], 1, c, 4);
	c[0] = 0x2B; small(&t[2], 0, c, 1);
	c[0] = y0 >> 8; c[1] = y0; c[2] = y1 >> 8; c[3] = y1; small(&t[3], 1, c, 4);
	c[0] = 0x2C; small(&t[4], 0, c, 1);
	memset(&t[5], 0, sizeof t[5]);
	t[5].length = 16 * w * h; t[5].tx_buffer = s_buf[k]; t[5].user = (void *)1;
	for (int i = first; i < TR_PER; i++) {
#ifdef FAST_PATH
		s_pend[k]++;
#endif
		spi_device_queue_trans(s_dev, &t[i], portMAX_DELAY);
		s_inflight++;
	}
}

static inline uint16_t sw16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

/* Blocks that continue one row band (same y and height, next x) are joined into one strip,
 * so a JPEG pushed MCU by MCU (16x16) goes out as 240x16 strips: 15 windows per image
 * instead of 225. The band is stored with row stride 240 - x0 and sent when it reaches the
 * right edge, or earlier (compacted) when a push does not continue it, or on st7789_wait(). */
static struct { int open, k, x0, y, h, w, stride; } s_band;

static void band_flush(void)
{
	if (!s_band.open) return;
	uint16_t *b = (uint16_t *)s_buf[s_band.k];
	if (s_band.w < s_band.stride)                   /* close the gaps between the rows */
		for (int r = 1; r < s_band.h; r++)
			memmove(b + r * s_band.w, b + r * s_band.stride, (size_t)s_band.w * 2);
	queue_slot(s_band.k, s_band.x0, s_band.y, s_band.w, s_band.h);
	s_band.open = 0;
}

static void band_add(int w, int h, const uint16_t *px)
{
	uint16_t *b = (uint16_t *)s_buf[s_band.k] + s_band.w;
	for (int r = 0; r < h; r++, b += s_band.stride, px += w)
		for (int i = 0; i < w; i++) b[i] = sw16(px[i]);
	s_band.w += w;
	if (s_band.x0 + s_band.w >= 240) band_flush();
}

/* one strip: w x h pixels with w*h <= STRIP_PX */
static void strip(int x, int y, int w, int h, const uint16_t *px)
{
	int k = acquire_slot(), n = w * h, i;
	uint32_t *dst = s_buf[k];
	for (i = 0; i + 1 < n; i += 2) {                /* two pixels per word, each byte-swapped */
		uint32_t a = px[i], b2 = px[i + 1];
		dst[i >> 1] = ((a >> 8) | ((a & 0xFF) << 8)) | (((b2 >> 8) | ((b2 & 0xFF) << 8)) << 16);
	}
	if (i < n) dst[i >> 1] = (uint32_t)sw16(px[i]);
	queue_slot(k, x, y, w, h);
}

void st7789_push_async(int x, int y, int w, int h, const uint16_t *px)
{
	if (w <= 0 || h <= 0) return;
	if (s_band.open && y == s_band.y && h == s_band.h && x == s_band.x0 + s_band.w && x + w <= 240) {
		band_add(w, h, px);
		return;
	}
	band_flush();
	if (w < 240 && x + w <= 240 && (240 - x) * h <= STRIP_PX) {   /* start a band */
		s_band.open = 1; s_band.k = acquire_slot(); s_band.x0 = x; s_band.y = y;
		s_band.h = h; s_band.w = 0; s_band.stride = 240 - x;
		band_add(w, h, px);
		return;
	}
	int rows = STRIP_PX / w;
	if (rows < 1) return;                            /* wider than a strip: not used here */
	for (int r = 0; r < h; r += rows) {
		int hh = h - r < rows ? h - r : rows;
		strip(x, y + r, w, hh, px + (long)r * w);
	}
}

void st7789_flush(void) { band_flush(); }

#ifdef FAST_PATH
void st7789_release(void)
{
	band_flush();
	drain_to(0);
	heap_caps_free(s_buf[0]);
	for (int i = 0; i < NSLOT; i++) s_buf[i] = NULL;
}

static int s_fill;                               /* the strip st7789_strip() gave out */
uint16_t *st7789_strip(void)
{
	band_flush();
	s_fill = acquire_slot();
	return (uint16_t *)s_buf[s_fill];
}

void st7789_strip_send(int y, int x0, int x1)
{
	uint16_t *b = (uint16_t *)s_buf[s_fill];
	int w = x1 - x0;
	if (w <= 0) { s_slot = s_fill; return; }     /* nothing changed: the strip is free again */
	if (w < 240) for (int r = 0; r < 16; r++) memmove(b + r * w, b + r * 240 + x0, (size_t)w * 2);
	queue_slot(s_fill, x0, y, w, 16);
}
#endif

int st7789_idle(void)                            /* never blocks: 1 when every queued strip has been sent */
{
	spi_transaction_t *r;
#ifdef FAST_PATH
	while (s_inflight > 0 && spi_device_get_trans_result(s_dev, &r, 0) == ESP_OK) { s_inflight--; s_pend[(r - &s_tr[0][0]) / TR_PER]--; }
#else
	while (s_inflight > 0 && spi_device_get_trans_result(s_dev, &r, 0) == ESP_OK) s_inflight--;
#endif
	return s_inflight == 0 && !s_band.open;
}
void st7789_wait(void) { band_flush(); drain_to(0); }

void st7789_push(int x, int y, int w, int h, const uint16_t *px)
{
	st7789_push_async(x, y, w, h, px);
	st7789_wait();
}

void st7789_set_offset(int col_offset, int row_offset)
{
	st7789_wait();
	s_xo = col_offset;
	s_yo = row_offset;
#ifdef FAST_PATH
	s_wx = -1;
#endif
}

/* 8 rows of one colour for the fills; in PSRAM when there is some (push_async copies it into the
 * DMA strips), so the internal RAM stays free for WiFi and the web server (GR16) */
static uint16_t *fill_band(uint16_t c)
{
	static uint16_t *band;
	if (!band) band = (uint16_t *)heap_caps_malloc(240 * 8 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
	if (!band) band = (uint16_t *)malloc(240 * 8 * 2);
	if (band) for (int i = 0; i < 240 * 8; i++) band[i] = c;
	return band;
}

void st7789_fill_rows(uint16_t c, int rows)
{
	uint16_t *band = fill_band(c);
	int xo = s_xo, yo = s_yo, i;
	if (!band) return;
	st7789_wait();
	s_xo = s_yo = 0;
	for (i = 0; i < rows; i += 8) st7789_push_async(0, i, 240, rows - i < 8 ? rows - i : 8, band);
	st7789_wait();
	s_xo = xo;
	s_yo = yo;
}

void st7789_fill(uint16_t c)                     /* the 240x240 image area (offsets applied) */
{
	uint16_t *band = fill_band(c);
	if (!band) return;
	for (int i = 0; i < 240; i += 8) st7789_push_async(0, i, 240, 8, band);
	st7789_wait();
}
