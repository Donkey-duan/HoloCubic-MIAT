/* qmi8658.h - minimal QMI8658 6-axis IMU driver (I2C) */
#pragma once
#include <stdint.h>

/* returns WHO_AM_I (0x05 expected) or -1 if the device does not answer */
int qmi8658_init(int sda, int scl, uint8_t addr);
/* accelerometer +-2 g = 16384 LSB/g (same scale as the MPU6050 of the original cube) */
int qmi8658_read(int16_t acc[3], int16_t gyr[3]);
int qmi8658_read_accel(int16_t acc[3]);
