/* ws_lcd.h - panel settings of the Waveshare ESP32-S3-LCD-1.3, taken from the vendor's own files:
 * power, porch and gamma: Arduino/libraries/TFT_eSPI/TFT_Drivers/ST7789_Init.h (the library as shipped
 * with the prism examples); MADCTL 0x90 "prism": ESP-IDF/03_FactoryProgram/main/main.c. Row offset 80. */
#pragma once
#include <stdint.h>
static const struct { uint8_t cmd, n, d[14]; } k_ws_lcd[] = {
	{ 0xB2, 5, { 0x1F, 0x1F, 0x00, 0x33, 0x33 } },           /* porch */
	{ 0xB7, 1, { 0x00 } },                                   /* VGH 12.2 V, VGL -7.16 V */
	{ 0xBB, 1, { 0x3F } },                                   /* VCOM */
	{ 0xC0, 1, { 0x2C } }, { 0xC2, 1, { 0x01 } },
	{ 0xC3, 1, { 0x0F } },                                   /* VRH 4.3 V */
	{ 0xC4, 1, { 0x20 } },                                   /* VDV 0 V */
	{ 0xC6, 1, { 0x13 } },                                   /* frame rate */
	{ 0xD0, 2, { 0xA4, 0xA1 } },
	{ 0xE0, 14, { 0xF0, 0x06, 0x0D, 0x0B, 0x0A, 0x07, 0x2E, 0x43, 0x45, 0x38, 0x14, 0x13, 0x25, 0x29 } },
	{ 0xE1, 14, { 0xF0, 0x07, 0x0A, 0x08, 0x07, 0x23, 0x2E, 0x33, 0x44, 0x3A, 0x16, 0x17, 0x26, 0x2C } },
	{ 0xE4, 3, { 0x1D, 0x00, 0x00 } },
};
