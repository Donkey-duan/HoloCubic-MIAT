/* hal_neutral.h - controls of the PC platform used by main_neutral.c (not for applications) */
#ifndef HAL_NEUTRAL_H
#define HAL_NEUTRAL_H
#include <stdint.h>
int hn_setup(const char *sd_root, const char *scenario, const char *events, int fail_imu);
uint32_t hn_scenario_end_ms(void);
uint64_t hn_now_us(void);
void hn_loop_returned(void);
void hn_finish(const char *ev);
void hn_event_raw(const char *json_line);
#endif
