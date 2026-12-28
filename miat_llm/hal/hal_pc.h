/* hal_pc.h - simulation-only controls of the PC HAL */
#ifndef HAL_PC_H
#define HAL_PC_H
#include <stdint.h>
void hal_pc_setup(const char *sd_root, const char *out_dir, uint32_t scan_us);
void hal_pc_advance(void);
uint32_t hal_pc_imu_samples(void);
uint64_t hal_pc_now_us(void);
void hal_pc_save_fb(const char *fn);
uint32_t hal_pc_pix_hash(void);
uint32_t hal_pc_frames(void);
void hal_pc_close(void);
#endif
