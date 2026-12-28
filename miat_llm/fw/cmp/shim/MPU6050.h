/* shim/MPU6050.h - the cube carries a QMI8658; the driver is asked for the same two words per g (16384) */
#pragma once
#include <Arduino.h>
#include <Wire.h>
class MPU6050 {
public:
	MPU6050(uint8_t = 0x68) {}
	bool testConnection() { return true; }
	void initialize() {}
	void setXGyroOffset(int16_t) {} void setYGyroOffset(int16_t) {} void setZGyroOffset(int16_t) {}
	void setXAccelOffset(int16_t) {} void setYAccelOffset(int16_t) {} void setZAccelOffset(int16_t) {}
	int16_t getXGyroOffset() { return 0; } int16_t getYGyroOffset() { return 0; } int16_t getZGyroOffset() { return 0; }
	int16_t getXAccelOffset() { return 0; } int16_t getYAccelOffset() { return 0; } int16_t getZAccelOffset() { return 0; }
	void CalibrateAccel(uint8_t) {} void CalibrateGyro(uint8_t) {} void PrintActiveOffsets() {}
	void getMotion6(int16_t *ax, int16_t *ay, int16_t *az, int16_t *gx, int16_t *gy, int16_t *gz);
};
