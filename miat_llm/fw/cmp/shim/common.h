/* shim/common.h - src/common.h of the original with this cube's pins and without the parts the media app does not use */
#ifndef COMMON_H
#define COMMON_H
#include "Arduino.h"
#define GET_SYS_MILLIS xTaskGetTickCount
#include "driver/rgb_led.h"
#include "driver/flash_fs.h"
#include "driver/sd_card.h"
#include "driver/imu.h"
/* the maker's SD pins; no card is fitted, the films come from memory (SD.h) */
#define SD_SCK 21
#define SD_MISO 16
#define SD_MOSI 18
#define SD_SS 17
#define IMU_I2C_SDA 47
#define IMU_I2C_SCL 48
extern IMU mpu;
extern SdCard tf;
extern FlashFS g_flashCfg;
boolean doDelayMillisTime(unsigned long interval, unsigned long *previousMillis, boolean state);
#define SCREEN_HOR_RES 240
#define SCREEN_VER_RES 240
#define SCREEN_HEIGHT SCREEN_VER_RES
#define SCREEN_WIDTH SCREEN_HOR_RES
#include <TFT_eSPI.h>
extern TFT_eSPI *tft;
#endif
