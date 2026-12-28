/* the panel has SPI3 on this chip, so the (empty) card socket's bus object gets SPI2 */
#include <SPI.h>
#undef HSPI
#define HSPI FSPI
#include "../../../upstream/HoloCubic_AIO/AIO_Firmware_PIO/src/driver/sd_card.cpp"
