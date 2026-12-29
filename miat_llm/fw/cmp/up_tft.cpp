/* TFT_eSPI 2.3.58 of the original knows no ESP32-S3; this is the library's 2.5.23, as the community's S3 port of
 * the same firmware uses it. Pins and the 40 MHz clock are the board maker's (its User_Setup.h).
 * After each DMA block the library clears SPI_DMA_CONF_REG(spi_host). It gives the host number (SPI3_HOST = 2), but this SDK's
 * register macros count SPI2 as 2, so SPI2 was cleared in place of SPI3. */
#include <Arduino.h>
#include "soc/spi_reg.h"
#undef SPI_DMA_CONF_REG
#define SPI_DMA_CONF_REG(host) (REG_SPI_BASE((host) + 1) + 0x30)
#include "../../../upstream/holocubic-s3-flash/source/AIO_Firmware_PIO/lib/TFT_eSPI/TFT_eSPI.cpp"
