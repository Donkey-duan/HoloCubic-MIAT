#pragma once
#include <Arduino.h>
/* the media app's settings file: "next film" flag, "performance first" flag */
class FlashFS {
public:
	uint16_t readFile(const char *path, uint8_t *info);
	void writeFile(const char *, const char *) {}
};
bool analyseParam(char *info, int argc, char **argv);
