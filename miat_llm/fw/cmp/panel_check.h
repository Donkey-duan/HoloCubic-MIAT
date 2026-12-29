/* panel_check.h - PANEL_CHECK builds only: reads the picture back out of the panel's own memory (ST7789, data line both ways, by hand,
 * slowly), so that "the program runs" and "the panel shows it" can be told apart without a person. After it the cube must be restarted. */
#pragma once
#include <Arduino.h>
#include "driver/gpio.h"
#include "soc/gpio_struct.h"
#define PC_CK 40
#define PC_DA 41
#define PC_CS 39
#define PC_DC 38
static inline void pc_set(int p, int v) { if (v) GPIO.out1_w1ts.val = 1u << (p - 32); else GPIO.out1_w1tc.val = 1u << (p - 32); }
static inline int pc_get() { return (GPIO.in1.val >> (PC_DA - 32)) & 1; }
static void pc_out(uint8_t v) { for (int i = 7; i >= 0; i--) { pc_set(PC_CK, 0); pc_set(PC_DA, v >> i & 1); delayMicroseconds(1); pc_set(PC_CK, 1); delayMicroseconds(1); } }
static inline int pc_bit() { pc_set(PC_CK, 0); for (volatile int k = 0; k < 12; k++) ; const int b = pc_get(); pc_set(PC_CK, 1); for (volatile int k = 0; k < 8; k++) ; return b; }
static uint32_t pc_in(int n) { uint32_t v = 0; while (n--) v = v << 1 | pc_bit(); return v; }
static void pc_begin(uint8_t c) { pc_set(PC_CS, 1); delayMicroseconds(5); pc_set(PC_CK, 1); pc_set(PC_CS, 0); pc_set(PC_DC, 0); pc_out(c); pc_set(PC_DC, 1); }
static uint32_t pc_reg(uint8_t c, int dummy, int bits)
{
	pc_begin(c); gpio_set_direction((gpio_num_t)PC_DA, GPIO_MODE_INPUT); pc_in(dummy);
	const uint32_t v = pc_in(bits);
	pc_set(PC_CS, 1); gpio_set_direction((gpio_num_t)PC_DA, GPIO_MODE_OUTPUT); return v;
}
static void panel_check()
{
	for (int p : { PC_CS, PC_DC, PC_CK, PC_DA }) { gpio_reset_pin((gpio_num_t)p); gpio_set_direction((gpio_num_t)p, GPIO_MODE_OUTPUT); }
	pc_set(PC_CS, 1); delay(1);
	Serial.printf("[R] id %06X, power %02X, madctl %02X, colmod %02X, display %02X\n", (unsigned)pc_reg(0x04, 1, 24), (unsigned)pc_reg(0x0A, 0, 8), (unsigned)pc_reg(0x0B, 0, 8), (unsigned)pc_reg(0x0C, 0, 8), (unsigned)pc_reg(0x0D, 0, 8));
	pc_begin(0x2A); for (uint8_t b : { 0, 0, 0, 239 }) pc_out(b);
	pc_begin(0x2B); for (uint8_t b : { 0, 80, 1, 63 }) pc_out(b);
	static uint32_t sum[24][24]; memset(sum, 0, sizeof sum); uint32_t lit = 0;
	pc_begin(0x2E); gpio_set_direction((gpio_num_t)PC_DA, GPIO_MODE_INPUT); pc_in(8);
	for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
		const uint32_t v = pc_in(24); const int l = ((v >> 16 & 0xFF) + (v >> 8 & 0xFF) + (v & 0xFF)) / 3;
		sum[y / 10][x / 10] += l; if (l > 24) lit++;
	}
	pc_set(PC_CS, 1);
	for (int y = 0; y < 24; y++) { char s[25]; for (int x = 0; x < 24; x++) s[x] = " .:-=+*#%@"[min(9, (int)(sum[y][x] / 100 / 14))]; s[24] = 0; Serial.printf("[R] |%s|\n", s); }
	Serial.printf("[R] %u of 57600 points are lit\n", (unsigned)lit);
}
