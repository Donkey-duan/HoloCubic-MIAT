/* st7789.cpp - ST7789 driver on the ESP32-S3 FSPI controller (Arduino SPIClass).
 * Command set: Sitronix ST7789VW datasheet (SWRESET 01h, SLPOUT 11h, COLMOD 3Ah,
 * MADCTL 36h, INVON 21h, NORON 13h, DISPON 29h, CASET 2Ah, RASET 2Bh, RAMWR 2Ch).
 * Pins / offsets for the Waveshare ESP32-S3-LCD-1.3 come from the vendor demo.
 * Bus: the Arduino SPIClass on FSPI (SPI2) put nothing on the pins of the K10 at 1, 10 or 40 MHz,
 * while bit-banging, SPIClass(HSPI) and the ESP-IDF spi_master on SPI2 all drew correctly
 * (fw/k10/k10_probe3.cpp, 2026-12-15), so the driver uses HSPI (SPI3) on every board.
 * LCD_DMA (GIFT2 builds): ESP-IDF spi_master on SPI2 with queued DMA transactions instead;
 * st7789_push_async() returns as soon as the pixels are copied into a DMA strip buffer. */
#ifdef LCD_WS_PANEL
#include "../ws/ws_lcd.h"
#endif
#if defined(LCD_DMA)
#include "st7789_dma.inc"
#else
#ifndef LCD_SPI_BUS
#define LCD_SPI_BUS HSPI
#endif
#include <Arduino.h>
#include <SPI.h>
#include "st7789.h"

static SPIClass *s_spi;
static SPISettings s_set;
static int s_cs, s_dc, s_xo, s_yo;

static void wr_cmd(uint8_t c)
{
	digitalWrite(s_dc, LOW);
	s_spi->write(c);
	digitalWrite(s_dc, HIGH);
}

static void wr_data(const uint8_t *d, int n)
{
	s_spi->writeBytes(d, n);
}

static void cmd_data(uint8_t c, const uint8_t *d, int n)
{
	s_spi->beginTransaction(s_set);
	digitalWrite(s_cs, LOW);
	wr_cmd(c);
	if (n) wr_data(d, n);
	digitalWrite(s_cs, HIGH);
	s_spi->endTransaction();
}

void st7789_init(int sck, int mosi, int cs, int dc, int rst, uint32_t hz,
                 uint8_t madctl, int invert, int col_offset, int row_offset)
{
	uint8_t v;
	s_cs = cs; s_dc = dc; s_xo = col_offset; s_yo = row_offset;
	s_set = SPISettings(hz, MSBFIRST, SPI_MODE0);
	pinMode(cs, OUTPUT); digitalWrite(cs, HIGH);
	pinMode(dc, OUTPUT); digitalWrite(dc, HIGH);
	if (rst >= 0) {
		pinMode(rst, OUTPUT);
		digitalWrite(rst, HIGH); delay(10);
		digitalWrite(rst, LOW);  delay(10);
		digitalWrite(rst, HIGH); delay(120);
	}
	s_spi = new SPIClass(LCD_SPI_BUS);
	s_spi->begin(sck, -1, mosi, -1);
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

static void set_window(int x0, int y0, int x1, int y1)
{
	uint8_t d[4];
	x0 += s_xo; x1 += s_xo; y0 += s_yo; y1 += s_yo;
	d[0] = x0 >> 8; d[1] = x0; d[2] = x1 >> 8; d[3] = x1;
	wr_cmd(0x2A); wr_data(d, 4);
	d[0] = y0 >> 8; d[1] = y0; d[2] = y1 >> 8; d[3] = y1;
	wr_cmd(0x2B); wr_data(d, 4);
	wr_cmd(0x2C);
}

void st7789_push(int x, int y, int w, int h, const uint16_t *px)
{
	s_spi->beginTransaction(s_set);
	digitalWrite(s_cs, LOW);
	set_window(x, y, x + w - 1, y + h - 1);
	s_spi->writePixels(px, (uint32_t)w * h * 2);   /* 16-bit words, MSB first */
	digitalWrite(s_cs, HIGH);
	s_spi->endTransaction();
}

void st7789_set_offset(int col_offset, int row_offset)
{
	s_xo = col_offset;
	s_yo = row_offset;
}

void st7789_fill_rows(uint16_t c, int rows)
{
	static uint16_t line[240];
	int xo = s_xo, yo = s_yo, i;
	s_xo = s_yo = 0;
	for (i = 0; i < 240; i++) line[i] = c;
	for (i = 0; i < rows; i++) st7789_push(0, i, 240, 1, line);
	s_xo = xo;
	s_yo = yo;
}

void st7789_fill(uint16_t c)
{
	static uint16_t line[240];
	int i;
	for (i = 0; i < 240; i++) line[i] = c;
	for (i = 0; i < 240; i++) st7789_push(0, i, 240, 1, line);
}

void st7789_push_async(int x, int y, int w, int h, const uint16_t *px) { st7789_push(x, y, w, h, px); }
void st7789_wait(void) {}
void st7789_flush(void) {}
int st7789_idle(void) { return 1; }
#endif /* LCD_DMA */
