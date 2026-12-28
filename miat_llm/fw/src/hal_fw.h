/* hal_fw.h - firmware-only controls of the ESP32-S3 HAL */
#pragma once
#include <stdint.h>
#include "../../hal/hal.h"

void hal_fw_init(void);
void hal_fw_advance(void);            /* virtual clock: +50 us per scan (VIRTUAL_TIME=1) */
uint32_t hal_fw_imu_samples(void);
uint32_t hal_fw_imu_gap_max_us(void); /* longest interval between two IMU samples */
uint32_t hal_fw_imu_gap_avg_us(void);
uint32_t hal_fw_imu_gap_win_us(void);   /* max gap since the last call */
uint32_t hal_fw_imu_gap_late(void);     /* gaps over 210 ms since boot */
uint32_t hal_fw_pix_hash(void);
uint32_t hal_fw_frames(void);
const char *hal_fw_storage_name(void);

