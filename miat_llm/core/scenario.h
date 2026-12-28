/* scenario.h - scripted gesture input shared by the PC simulation and the
 * ESP32-S3 DevKit run (mock IMU). Gestures are keyed to the IMU sample index
 * (one sample every imu_period_ms), so the run is deterministic. */
#ifndef SCENARIO_H
#define SCENARIO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* accelerometer value (MPU6050 scale) for the n-th IMU sample, n = 1, 2, ... */
void scenario_accel(uint32_t n, int16_t acc[3]);
uint32_t scenario_last_sample(void);          /* run ends after this sample */
const char *scenario_label(uint32_t n);       /* description or NULL */


#ifdef __cplusplus
}
#endif
#endif
