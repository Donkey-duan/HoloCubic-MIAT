/* qmi8658.cpp - QMI8658 driver. Register map: QST QMI8658 datasheet
 *   0x00 WHO_AM_I (0x05)   0x02 CTRL1 (bit6 address auto-increment)
 *   0x03 CTRL2 accel: aFS[6:4] (000 = +-2 g), aODR[3:0]
 *   0x04 CTRL3 gyro : gFS[6:4] (101 = +-512 dps), gODR[3:0]
 *   0x08 CTRL7 enable: bit0 accel, bit1 gyro
 *   0x35..0x40 AX_L .. GZ_H (little endian)
 * Board: Waveshare ESP32-S3-LCD-1.3, SDA 47, SCL 48, address 0x6B. */
#include <Arduino.h>
#include <Wire.h>
#include "qmi8658.h"

static uint8_t s_addr;

static int wr(uint8_t reg, uint8_t v)
{
	Wire.beginTransmission(s_addr);
	Wire.write(reg);
	Wire.write(v);
	return Wire.endTransmission() == 0 ? 0 : -1;
}

static int rd(uint8_t reg, uint8_t *buf, int n)
{
	Wire.beginTransmission(s_addr);
	Wire.write(reg);
	if (Wire.endTransmission(false) != 0) return -1;
	if (Wire.requestFrom((int)s_addr, n) != n) return -1;
	for (int i = 0; i < n; i++) buf[i] = Wire.read();
	return 0;
}

int qmi8658_init(int sda, int scl, uint8_t addr)
{
	uint8_t id = 0;
	s_addr = addr;
	Wire.begin(sda, scl, 400000);
	if (rd(0x00, &id, 1) != 0) return -1;
	wr(0x02, 0x40);     /* CTRL1: register auto-increment, little endian */
	wr(0x03, 0x06);     /* CTRL2: +-2 g, ODR ~125 Hz */
	wr(0x04, 0x56);     /* CTRL3: +-512 dps, ODR ~112 Hz */
	wr(0x08, 0x03);     /* CTRL7: accel + gyro enabled */
	delay(30);
	return id;
}

int qmi8658_read_accel(int16_t acc[3])
{
	uint8_t b[6];
	if (rd(0x35, b, 6) != 0) return -1;
	for (int i = 0; i < 3; i++) acc[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
	return 0;
}

int qmi8658_read(int16_t acc[3], int16_t gyr[3])
{
	uint8_t b[12];
	if (rd(0x35, b, 12) != 0) return -1;
	for (int i = 0; i < 3; i++) {
		acc[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
		gyr[i] = (int16_t)(b[6 + 2 * i] | (b[6 + 2 * i + 1] << 8));
	}
	return 0;
}
