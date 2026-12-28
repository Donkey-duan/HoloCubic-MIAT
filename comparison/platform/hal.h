/* hal.h - platform interface of the cube display (PC simulation and ESP32-S3 boards).
 *
 * Application code reaches the hardware only through these functions, so the same
 * program runs on the PC platform (hal_neutral.c) and on the boards.
 * The application provides:  void setup(void);  void loop(void);
 * The platform calls setup() once, then loop() again and again (Arduino style).
 * setup() and loop() have C linkage: write them in a C file, or in a C++ file that does not
 * include Arduino.h, inside extern "C".
 */
#ifndef HAL_H
#define HAL_H
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HAL_NAME_LEN 48
#define HAL_MAX_FILES 16

#if !(defined(ARDUINO) && defined(__cplusplus))   /* Arduino.h declares them for C++ */
void setup(void);                          /* provided by the application (C linkage) */
void loop(void);                           /* provided by the application (C linkage) */
#endif

/* ---- time ---- */
uint32_t hal_millis(void);                 /* monotonic milliseconds */

/* ---- motion sensor ----
 * Accelerometer / gyroscope sample scaled to the MPU6050 +-2 g range (16384 LSB/g),
 * axes of the original HoloCubic: acc[0] > 0 top towards the viewer (forward),
 * acc[1] > 0 tilted left, acc[2] gravity at rest.
 * returns 0 on success, <0 on bus error */
int hal_imu_read(int16_t acc[3], int16_t gyr[3]);

/* ---- storage (read only: the SD card of the cube) ---- */
int  hal_storage_list(const char *dir, char names[][HAL_NAME_LEN], int max); /* sorted, files only */
long hal_file_load(const char *path, uint8_t *buf, long max);  /* whole file, <0 error */
int  hal_file_open(const char *path);                          /* handle >= 0, <0 error */
int  hal_file_read(int h, uint8_t *buf, int n);                /* bytes read, 0 = end of file */
void hal_file_close(int h);

/* ---- display: 240x240 RGB565 ---- */
void hal_lcd_push(int x, int y, int w, int h, const uint16_t *rgb565);
void hal_lcd_frame_done(const char *tag);  /* call once after a full image has been pushed */
void hal_backlight(uint8_t percent);

/* ---- power ---- */
void hal_cpu_freq(int mhz);
int  hal_cpu_freq_get(void);

/* ---- system ---- */
const uint8_t *hal_menu_card(int app, size_t *len);   /* JPEG /system/menu_<app>.jpg, NULL if none */
void hal_log(const char *fmt, ...);

#ifdef __cplusplus
}
#endif
#endif
