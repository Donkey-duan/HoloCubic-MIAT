/* shim/SD.h - the original's files come from memory instead of an SD card: the gift cube has no card slot.
 * Reading memory is faster than any card, so this can only help the original's numbers. */
#pragma once
#include <FS.h>
#include <SPI.h>
typedef enum { CARD_NONE, CARD_MMC, CARD_SD, CARD_SDHC, CARD_UNKNOWN } sdcard_type_t;
class MemSD : public fs::FS {
public:
	MemSD();
	bool begin(uint8_t, SPIClass &, uint32_t) { return true; }
	uint8_t cardType() { return CARD_SDHC; }
	uint64_t cardSize() { return 16ull << 20; }
	uint64_t totalBytes() { return 16ull << 20; }
	uint64_t usedBytes() { return 1ull << 20; }
};
MemSD &sd_ref();
#define SD sd_ref()
/* which folder /movie shows: 0 dragon alone, 1 dragon + butterfly, 2 the broken film + butterfly, 6 / 253 = so many names */
extern int g_movie_set;
