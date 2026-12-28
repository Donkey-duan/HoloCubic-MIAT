/* miat_sys.h - shared declarations of the MIAT reconstruction of HoloCubic_AIO.
 *
 * Every global below is an IDEF0 arrow (interface variable) or a GRAFCET
 * condition flag. The controller (grafcet.c) only reads condition flags and
 * state registers; the datapath (datapath.c) produces them.
 */
#ifndef MIAT_SYS_H
#define MIAT_SYS_H
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------- GRAFCET state registers (one-hot, global) ---------------- */
/* G0 main controller (A0) */
extern int x0, x1, x2, x3, x4, x5, x6;
/* G1 detect gesture (A1) */
extern int x10, x11, x12, x13, x14, x15;
/* G2 manage applications (A2) */
extern int x20, x21, x22, x23, x24;
/* G3 photo album (A3) */
extern int x30, x31, x32, x33, x34;
/* G4 video player (A4) */
extern int x40, x41, x42, x43, x44, x45;
/* G5 JPEG decoder (A5) */
extern int x50, x51, x52, x53, x54, x55, x56, x57, x58;   /* 57/58 used by the HW_ACCEL build */

void rst(void);
void grafcet0(void);

/* ---------------- IDEF0 arrows: data ---------------- */
typedef enum {            /* same coding as ACTIVE_TYPE of the original firmware */
	ACT_TURN_RIGHT = 0, ACT_RETURN, ACT_TURN_LEFT, ACT_UP, ACT_DOWN,
	ACT_GO_FORWARD, ACT_SHAKE, ACT_UNKNOWN
} ActType;

typedef enum { MODE_MENU = 0, MODE_APP = 1 } RunMode;
#if   defined(CR1)      /* change request CR1: A3' slideshow (models/G2_cr1.md) */
typedef enum { APP_PICTURE = 0, APP_MEDIA = 1, APP_SLIDE = 2, APP_NUM = 3 } AppId;
#else
typedef enum { APP_PICTURE = 0, APP_MEDIA = 1, APP_NUM = 2 } AppId;
#endif

typedef struct { int16_t acc[3], gyr[3]; } ImuSample;    /* A11 -> A12 */

extern ActType g_act;          /* A1 -> A2, A3, A4: gesture event of this cycle  */
extern ImuSample g_imu;        /* A11 -> A12: oriented motion sample             */
extern ActType g_inst;         /* A12 -> A13: instantaneous action               */
extern RunMode g_mode;         /* A2: menu or application                         */
extern AppId g_app;            /* A2: selected application                        */
extern const uint8_t *g_jpg;   /* A21/A33/A43 -> A5: JPEG bit stream             */
extern size_t g_jpg_len;
extern const char *g_jpg_tag;  /* name of the image, for logs/snapshots           */

/* ---------------- IDEF0 arrows: control (configuration) ---------------- */
typedef struct {
	int auto_start_app;        /* -1: none */
	int power_mode;            /* 0 power save (80 MHz), 1 performance (240 MHz) */
	int backlight;             /* percent */
	uint8_t mpu_order;         /* orientation remap bits (X=1, Y=2, Z=4, XY swap=8) */
	uint32_t imu_period_ms;    /* gesture sampling period (original: 200 ms)    */
} SysConfig;
typedef struct { uint32_t switch_interval_ms; } PicConfig;    /* 0 = no auto play */
typedef struct { uint8_t switch_flag, power_flag; } MediaConfig;

extern SysConfig g_sys_cfg;
extern PicConfig g_pic_cfg;
extern MediaConfig g_media_cfg;

/* ---------------- GRAFCET conditions (produced by datapath) ---------------- */
typedef struct {
	/* sampled every scan in grafcet0() (input sampling) */
	int tick;                  /* gesture sampling period elapsed          */
	int menu, app;             /* g_mode == MODE_MENU / MODE_APP           */
	int go, leave;             /* GO_FORWARD in menu / RETURN or quit in app */
	int pic, media;            /* g_app == APP_PICTURE / APP_MEDIA          */
	int decode_req;            /* a JPEG is waiting for A5                  */
	int init_ok, init_fail;
	int imu_ok;
	int refresh;               /* A31: next image needed                    */
	int need_open, vid_ok;     /* A41/A42                                   */
	int frame_ready, eof;      /* A43                                       */
#ifdef VID_TIMEBASE
	int vid_due, vid_late;     /* A46: the held frame is due now / its slot has passed */
	int clk_due;               /* the clock service may run again (every 100 ms)       */
#endif
	int hdr_ok, ent_ok;        /* A51/A52                                   */
	int mcu_left;              /* A55                                       */
	int hw_done, pref_done, pref_ok; /* HW_ACCEL build: accelerator FINISH, prefetch done/ok */
} Cond;
extern Cond c;                 /* snapshot used by every transition of this scan */

/* raw flags written by the datapath (copied into c by sampleInputs()) */
extern int f_init_ok, f_init_fail, f_imu_ok, f_refresh, f_need_open, f_vid_ok;
extern int f_frame_ready, f_eof, f_hdr_ok, f_ent_ok, f_mcu_left, f_decode_req, f_quit;
#ifdef STRIP_SCAN
extern int f_row_done;         /* the last MCU of a row has been pushed */
void sampleDecode(void);       /* the three inputs of G5, for its own evolutions within one scan */
#endif
#ifdef VID_TIMEBASE
extern int f_vid_due, f_vid_late;
void frameDue(void);           /* A46: is the held frame due yet (G4)        */
void vidPaceCarry(void);       /* P5: a finished clip joins the totals        */
void vidPaceReport(char *out, int max);   /* P5: frames, skips, waits and the speed ratio */
void chooseCpuFreq(void);      /* A61: the only owner of the CPU clock (G6)  */
#endif
extern int f_hw_done, f_pref_done, f_pref_ok;

/* ---------------- Datapath / Action functions ---------------- */
void sampleInputs(void);       /* input sampling at the top of grafcet0()     */
void sysInit(void);            /* state 0                                      */
void safeStop(void);           /* state 6                                      */
void clearAction(void);        /* 11  (A13 part: reset event of this cycle)    */
void readImu(void);            /* 12  A11 read motion sample                   */
void classifyAction(void);     /* 13  A12 classify instantaneous action        */
void detectLongPress(void);    /* 14  A13 long-press detection, emit event     */
void navigateMenu(void);       /* 21  A21 menu navigation                      */
void appEnter(void);           /* 22  A22 start application                    */
void appExit(void);            /* 23  A23 exit application                     */
void checkSwitch(void);        /* 31  A31 page-turn gesture / auto-play timer  */
void selectNextImage(void);    /* 32  A32 choose next image file               */
void loadImage(void);          /* 33  A33 load image file into memory          */
void handleVideoGesture(void); /* 41  A41 switch gesture / idle timer          */
void openVideo(void);          /* 42  A42 open video file                      */
void extractFrame(void);       /* 43  A43 extract one JPEG frame from stream   */
void adjustCpuFreq(void);      /* 44  A44 CPU frequency control                */
void parseHeader(void);        /* 51  A51 parse JPEG header                    */
void entropyDecode(void);      /* 52  A52 huffman decode + de-quantize one MCU */
void inverseDct(void);         /* 53  A53 8x8 IDCT of the MCU blocks           */
void colorConvert(void);       /* 54  A54 YCbCr -> RGB565                      */
void pushBlock(void);          /* 55  A55 send MCU to the LCD, next MCU        */
/* HW_ACCEL build */
void hwPixelPipe(void);        /* 53' A53+A54 on the accelerator (START/FINISH) */
void entropyPrefetch(void);    /* 54' A52 of the next MCU, parallel branch      */
void pushBlockHw(void);        /* 55' A55 read accelerator output, next MCU     */

/* statistics for verification */
typedef struct {
	uint32_t scans, cycles_g0, images, frames, mcus, gestures, decode_errors;
#ifdef VID_TIMEBASE
	uint32_t vid_skipped, vid_waits;   /* A46: frames whose slot had passed / scans spent waiting */
#endif
} SysStats;
extern SysStats g_stats;

#ifdef __cplusplus
}
#endif
#endif
