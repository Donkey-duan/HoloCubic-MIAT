/* hal.h - Hardware Abstraction Layer of the reconstructed HoloCubic system.
 *
 * MIAT layering: Controller (grafcet.c) -> Action/Datapath (datapath.c) -> HAL (this file).
 * The controller and the datapath never touch a peripheral directly; changing the
 * board (PC simulation / ESP32-S3 DevKit with mock peripherals / Waveshare
 * ESP32-S3-LCD-1.3 cube) only changes the HAL implementation.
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

/* ---- time ---- */
uint32_t hal_millis(void);                 /* monotonic milliseconds */

/* ---- motion sensor (A11) ----
 * Raw accelerometer / gyroscope sample scaled to the MPU6050 +-2 g range
 * (16384 LSB/g), so the gesture thresholds of the original firmware still apply.
 * returns 0 on success, <0 on bus error */
int hal_imu_read(int16_t acc[3], int16_t gyr[3]);

/* ---- storage (A31..A33, A41..A43) ---- */
int  hal_storage_list(const char *dir, char names[][HAL_NAME_LEN], int max); /* sorted, files only */
int  hal_storage_list_ext(const char *dir, const char *ext, char names[][HAL_NAME_LEN], int max); /* only names ending in ext */
#ifdef CMP_SERIAL                    /* the comparison build (prof/cmp_cmd.cpp): set by serial command */
extern int g_fix_mhz, g_movie_set, g_cmp_tilt, g_cmp_mute;
extern uint32_t g_vid_fps, g_cmp_us;
uint32_t hal_cmp_us(void);
#define VID_FPS g_vid_fps
#endif
#ifdef FAST_PATH
/* the file after (step 1) or before (step -1) `from` in name order, round the end; "" = start.  Only names ending in e1 or e2.
 * out may be the same memory as from.  Returns how many such files the folder has: any number, none of them kept. */
int  hal_storage_step(const char *dir, const char *e1, const char *e2, const char *from, int step, char out[HAL_NAME_LEN]);
/* memory for the next strip of 240x16 pixels, big-endian; then send columns x0 to x1 - 1 of it to rows y to y + 15 */
uint16_t *hal_lcd_band(void);
void hal_lcd_band_send(int y, int x0, int x1);
int  hal_lcd_acquire(void);           /* memory for the strips; 0 = there is none */
void *hal_work_alloc(size_t n);       /* internal memory, never the slow external one; NULL = there is none */
void hal_work_free(void *p);
void hal_lcd_release(void);           /* wait until everything is sent, then give the strips' memory back */
#endif
long hal_file_load(const char *path, uint8_t *buf, long max);  /* whole file, <0 error */
int  hal_file_open(const char *path);                          /* handle >= 0, <0 error */
int  hal_file_read(int h, uint8_t *buf, int n);                /* bytes read, 0 = end of file */
void hal_file_close(int h);

/* ---- display (A55, A21) ---- */
void hal_lcd_push(int x, int y, int w, int h, const uint16_t *rgb565);
/* Queued push (LCD_DMA / GIFT2 builds): returns once px has been copied, so the caller may reuse
 * the buffer at once; hal_lcd_wait() returns when everything queued has reached the panel.
 * Where the board has no DMA path both are the blocking push. */
void hal_lcd_push_async(int x, int y, int w, int h, const uint16_t *px);
void hal_lcd_wait(void);
void hal_lcd_frame_done(const char *tag);  /* a full image has been pushed (snapshot hook) */
void hal_backlight(uint8_t percent);

/* ---- power (A44) ---- */
void hal_cpu_freq(int mhz);
int  hal_cpu_freq_get(void);
int  hal_temp_c(void);       /* chip temperature in C (A61); 0 when the board cannot tell */



/* ---- system ---- */
const uint8_t *hal_menu_card(int app, size_t *len);   /* JPEG shown in the menu for app index */
void hal_log(const char *fmt, ...);

#ifdef __cplusplus
}
#endif
#endif
