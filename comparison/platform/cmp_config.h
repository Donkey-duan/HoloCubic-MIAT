/* cmp_config.h - settings used by the test runs (the same values for every implementation) */
#ifndef CMP_CONFIG_H
#define CMP_CONFIG_H
#define IMU_PERIOD_MS     200      /* motion sampling period of the gesture detector   */
#define PIC_SWITCH_MS     3000     /* photo album auto-play interval (original: 10 s)  */
#define VIDEO_FPS         20       /* MJPEG frame rate of /movie/*.mjpeg               */
#define IDLE_160_MS       90000    /* video idle time before 160 MHz                   */
#define IDLE_80_MS        120000   /* video idle time before 80 MHz                    */
#define SLIDE_SWITCH_MS   5000     /* change request CR1: slideshow interval           */
#endif
