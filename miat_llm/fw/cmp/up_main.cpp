/* up_main.cpp - the ORIGINAL's media app on the gift cube, for the comparison with this project's program.
 * The files of HoloCubic_AIO (commit e9ccb5c4) are compiled as they are: media_player.cpp, mjpeg_decoder.cpp,
 * rgb_decoder.cpp, sd_card.cpp, imu.cpp and its TJpg_Decoder library (fw/cmp/up_*.cpp, .c only include them).
 * Ours is only what the board needs: pins, the panel library's version for this chip (TFT_eSPI 2.5.23, 40 MHz as the maker ships it),
 * the QMI8658 in place of the MPU6050, films from memory in place of the SD card, and the measurement.
 * loop() is HoloCubic_AIO.cpp's: look at the 200 ms flag, then one round of the app.
 * Serial commands (one line each): v <MHz, 0 = as the original decides> <set>, l <set> = in and out of the app,
 * s = play and tilt to the right every 3 s, p = ten rounds of the six photos as picture.cpp shows them. */
#include "common.h"
#include "sys/app_controller.h"
#include "app/media_player/media_player.h"
#include "files_gen.h"
#include "../src/qmi8658.h"
#include "../ws/ws_lcd.h"
#include <TJpg_Decoder.h>
#include "esp_heap_caps.h"
#include <FSImpl.h>

IMU mpu;
SdCard tf;
FlashFS g_flashCfg;
TFT_eSPI *tft = new TFT_eSPI(SCREEN_HOR_RES, SCREEN_VER_RES);
extern "C" const lv_img_dsc_t app_movie = { NULL };
boolean doDelayMillisTime(unsigned long interval, unsigned long *previousMillis, boolean state)      /* common.cpp */
{
	unsigned long currentMillis = GET_SYS_MILLIS();
	if (currentMillis - *previousMillis >= interval) { *previousMillis = currentMillis; state = !state; }
	return state;
}

static void line(const char *fmt, ...)
{
	char b[160];
	va_list ap;
	va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
	Serial.printf("%8.3f s  %s\n", millis() / 1000.0, b);
}

#ifdef PANEL_CHECK
#include "panel_check.h"
#endif
/* ---- films from memory ---- */
MemSD::MemSD() : fs::FS(fs::FSImplPtr()) {}
int g_movie_set;
static volatile uint32_t s_zero_reads, s_frames, s_last_frame_ms;
static uint32_t s_clip_k;
static const EmbFile *emb(const char *path)
{
	for (int i = 0; i < g_emb_count; i++) if (!strcmp(g_emb_files[i].path, path)) return &g_emb_files[i];
	return NULL;
}
#define DRAGON "dragon_240x240_20fps.mjpeg"
#define BUTTERFLY "butterfly_240x240_20fps.mjpeg"
static int set_count() { return g_movie_set == 0 ? 1 : g_movie_set <= 2 ? 2 : g_movie_set; }
static bool set_name(int i, char *o, size_t n)
{
	if (i >= set_count()) return false;
	if (g_movie_set > 2) snprintf(o, n, g_movie_set == 6 ? "photo%d.mjpeg" : "clip_%03d_240x240_20fps.mjpeg", i);
	else if (g_movie_set == 2) strlcpy(o, i ? BUTTERFLY : "broken.mjpeg", n);
	else strlcpy(o, i ? BUTTERFLY : DRAGON, n);
	return true;
}
static const EmbFile *set_file(const char *name)
{
	if (!strcmp(name, "broken.mjpeg")) return emb("/eoi/broken.mjpeg");
	if (!strcmp(name, DRAGON)) return emb("/movie/" DRAGON);
	return emb("/movie/" BUTTERFLY);
}
class MemFile : public fs::FileImpl {
	const EmbFile *f; size_t at = 0; int next = 0; char p[80];
public:
	MemFile(const char *path, const EmbFile *e) : f(e) { strlcpy(p, path, sizeof p); }
	size_t write(const uint8_t *, size_t) override { return 0; }
	size_t read(uint8_t *b, size_t n) override
	{
		if (!f) return 0;
		if (n > f->len - at) n = f->len - at;
#ifdef DEMO_TILT                                               /* the demo's films are kept once and read as two rounds of themselves */
		demo_read(f, at, b, n); at += n;
#else
		memcpy(b, f->data + at, n); at += n;
#endif
		if (!n) s_zero_reads++;
		return n;
	}
	void flush() override {}
	bool seek(uint32_t pos, fs::SeekMode m) override { if (m != fs::SeekSet || !f || pos > f->len) return false; at = pos; return true; }
	size_t position() const override { return at; }
	size_t size() const override { return f ? f->len : 0; }
	bool setBufferSize(size_t) override { return true; }
	void close() override {}
	time_t getLastWrite() override { return 0; }
	const char *path() const override { return p; }
	const char *name() const override { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
	boolean isDirectory(void) override { return !f; }
	fs::FileImplPtr openNextFile(const char *) override
	{
		char n[48], q[80];
		if (f || !set_name(next, n, sizeof n)) return fs::FileImplPtr();
		next++;
		snprintf(q, sizeof q, "/movie/%s", n);
		return std::make_shared<MemFile>(q, set_file(n));
	}
	boolean seekDir(long) override { return false; }
	String getNextFileName(void) override { return String(); }
	String getNextFileName(bool *) override { return String(); }
	void rewindDirectory(void) override { next = 0; }
	operator bool() override { return true; }
};
class MemFS : public fs::FSImpl {
public:
	fs::FileImplPtr open(const char *path, const char *, const bool) override
	{
		if (!strcmp(path, "/movie")) return std::make_shared<MemFile>(path, (const EmbFile *)NULL);
		const char *n = strrchr(path, '/');
		if (!strncmp(path, "/image/", 7)) return std::make_shared<MemFile>(path, emb(path));
		const EmbFile *e = n ? set_file(n + 1) : NULL;
		if (g_movie_set <= 2) {
			line("[A4] open %s", path);
			line("[C] %d MHz %d C", (int)getCpuFrequencyMhz(), (int)temperatureRead());
		}
		s_clip_k = 0;
		return std::make_shared<MemFile>(path, e);
	}
	bool exists(const char *) override { return true; }
	bool rename(const char *, const char *) override { return false; }
	bool remove(const char *) override { return false; }
	bool mkdir(const char *) override { return false; }
	bool rmdir(const char *) override { return false; }
};
class MemSDImpl : public MemSD { public: MemSDImpl() { _impl = std::make_shared<MemFS>(); } };
static MemSDImpl s_sd;
MemSD &sd_ref() { return s_sd; }

/* ---- settings file: next film after each one (the original's default); performance first only when the clock is held ---- */
static int s_mhz;
uint16_t FlashFS::readFile(const char *, uint8_t *info) { strcpy((char *)info, s_mhz ? "1\n1\n" : "1\n0\n"); return 4; }
bool analyseParam(char *info, int argc, char **argv)                                                    /* flash_fs.cpp */
{
	int cnt;
	for (cnt = 0; cnt < argc; ++cnt) {
		argv[cnt] = info;
		while (*info != '\n') ++info;
		*info = 0;
		++info;
	}
	return true;
}

/* ---- the sensor is really read, but the cube counts as untouched ---- */
static uint32_t s_imu_us, s_imu_n, s_imu_max; static uint64_t s_imu_sum;
static int s_tilt;
void MPU6050::getMotion6(int16_t *ax, int16_t *ay, int16_t *az, int16_t *gx, int16_t *gy, int16_t *gz)
{
	int16_t a[3], g[3];
	const uint32_t t = micros();
	if (s_imu_us) { const uint32_t d = t - s_imu_us; s_imu_n++; s_imu_sum += d; if (d > s_imu_max) s_imu_max = d; line("[I] %.1f", d / 1000.0); }
	s_imu_us = t;
	qmi8658_read(a, g);
	*ax = *ay = 0; *az = 16384; *gx = *gy = *gz = 0;
#ifdef DEMO_TILT                                               /* for the camera: left and right are the hand's; the cube's x is the original's -y */
	*ay = demo_hand(a[0]);
#endif
	if (s_tilt && s_imu_n > 20 && s_imu_n % 15 == 14) { *ay = -6000; line("[T] tilt"); }
}

/* ---- every picture the original decodes and sends: how long, and when it was on the panel ---- */
extern "C" JRESULT __real__ZN12TJpg_Decoder7drawJpgEiiPKhj(TJpg_Decoder *, int32_t, int32_t, const uint8_t *, uint32_t);
extern "C" JRESULT __wrap__ZN12TJpg_Decoder7drawJpgEiiPKhj(TJpg_Decoder *d, int32_t x, int32_t y, const uint8_t *p, uint32_t n)
{
	const uint32_t t = micros();
	const JRESULT r = __real__ZN12TJpg_Decoder7drawJpgEiiPKhj(d, x, y, p, n);
	const uint32_t us = micros() - t;
	s_frames++; s_last_frame_ms = millis();
	if (g_movie_set <= 2) line("[F] %u %.2f %d", (unsigned)s_clip_k, us / 1000.0, (int)r);
	s_clip_k++;
	return r;
}

/* ---- HoloCubic_AIO.cpp ---- */
static AppController s_ctl;
void AppController::app_exit(void) { line("[U] the app wants out"); }
static ImuAction *act_info;
static volatile bool isCheckAction;
static void actionCheckHandle(TimerHandle_t) { isCheckAction = true; }
static char s_mode;

#define FREE() ((unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))
#define BLOCK() ((unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))
static void watch_task(void *)                              /* on the other core: does the picture still move? */
{
	for (;;) {
		vTaskDelay(pdMS_TO_TICKS(5000));
		if (s_mode == 'v') line("[W] last picture %.1f s ago, %u pictures, %u reads past the end", (millis() - s_last_frame_ms) / 1000.0, (unsigned)s_frames, (unsigned)s_zero_reads);
		if (s_mode == 'v') line("[M] free internal %u B, largest block %u B, %d MHz %d C", FREE(), BLOCK(), (int)getCpuFrequencyMhz(), (int)temperatureRead());
	}
}

/* picture.cpp: its callback, and drawSdJpg() as drawFsJpg(), the same code with the other file class */
static bool pic_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap)
{
	if (y >= tft->height()) return 0;
	tft->pushImage(x, y, w, h, bitmap);
	return 1;
}
static void photos()
{
	tft->setSwapBytes(true);
	TJpgDec.setJpgScale(1);
	TJpgDec.setCallback(pic_output);
	for (int i = 0; i < 60; i++) {
		char p[32];
		snprintf(p, sizeof p, "/image/photo%d.jpg", i % 6 + 1);
		const uint32_t t = micros();
		const JRESULT r = TJpgDec.drawFsJpg(0, 0, s_sd.open(p));
		const uint32_t us = micros() - t;
		line("[P] %s %.2f %d", p + 7, us / 1000.0, (int)r);
	}
	line("[P] done, free internal %u B, largest block %u B", FREE(), BLOCK());
}

static void visits()                                        /* into the media app and out again, until it breaks */
{
	const unsigned f0 = FREE();
	line("[L] original, %d files: start free %u B, largest block %u B", g_movie_set, f0, BLOCK());
	for (int v = 1; v <= 5000; v++) {
		media_app.app_init(&s_ctl);
		media_app.main_process(&s_ctl, act_info);           /* one picture */
		media_app.exit_callback(NULL);
		const unsigned f = FREE(), b = BLOCK();
		line("[L] visit %d: free %u B, largest block %u B, %.0f B lost per visit", v, f, b, (double)(f0 - f) / v);
		Serial.flush();
	}
	line("[L] done");
}

void setup()
{
	Serial.begin(115200);
	delay(300);
	/* The original's chip (ESP32-PICO-D4) has internal RAM only. This one adds 8 MB of slower PSRAM to malloc(): taken away here,
	 * so the original's buffers sit where they would sit on its own board and running out of memory shows as it does there. */
	const unsigned ps = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
	for (size_t n; (n = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)) >= 64;) if (!heap_caps_malloc(n, MALLOC_CAP_SPIRAM)) break;
	pinMode(20, OUTPUT);
	ledcSetup(1, 30000, 8); ledcAttachPin(20, 1); ledcWrite(1, 0);
	pinMode(39, OUTPUT); digitalWrite(39, LOW);                 /* the original's panel has no chip select (TFT_CS -1): here it is always selected */
	tft->begin();
	for (unsigned i = 0; i < sizeof k_ws_lcd / sizeof k_ws_lcd[0]; i++) {
		tft->writecommand(k_ws_lcd[i].cmd);
		for (int j = 0; j < k_ws_lcd[i].n; j++) tft->writedata(k_ws_lcd[i].d[j]);
	}
	tft->setRotation(2);
	tft->writecommand(0x36); tft->writedata(0x90);              /* the prism's mirror picture */
	tft->fillScreen(TFT_BLACK);
	/* The original starts the DMA at its first film. On this chip that moves the clock line once, and a panel that is always selected
	 * takes it for a bit: everything after it was one bit off and the panel stayed black (12/29, read back with panel_check.h). So it is
	 * started here, and the panel is let go and selected again once; the original's own call then finds it running. */
	tft->initDMA();
	digitalWrite(39, HIGH); delayMicroseconds(5); digitalWrite(39, LOW);
	ledcWrite(1, 160);
	const int id = qmi8658_init(47, 48, 0x6B);
	tf.init();
	SysMpuConfig cfg = {};
	mpu.init(0, 0, &cfg);
	act_info = mpu.getAction();
	TimerHandle_t x = xTimerCreate("Action Check", 200 / portTICK_PERIOD_MS, pdTRUE, (void *)0, actionCheckHandle);
	xTimerStart(x, 0);
	xTaskCreatePinnedToCore(watch_task, "watch", 3072, NULL, 1, NULL, 0);
	line("[U] original media app on the cube, sensor 0x%02X, SPI %d Hz, PSRAM free %u then %u B, free internal %u B", id & 0xFF, (int)SPI_FREQUENCY, ps, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), FREE());
	line("[U] ready");
}

void loop()
{
	static char b[32]; static int n;
	while (Serial.available()) {
		const char c = (char)Serial.read();
		if (c != '\n') { if (n < 31) b[n++] = c; continue; }
		b[n] = 0; n = 0;
		int a1 = 0, a2 = 1;
		if (b[0] == 'v' && sscanf(b + 1, "%d %d", &a1, &a2) >= 1) {
			s_mhz = a1; g_movie_set = a2;
			line("[U] play set %d at %d MHz", a2, a1);
			media_app.app_init(&s_ctl);
			if (s_mhz) setCpuFrequencyMhz(s_mhz);
			s_last_frame_ms = millis(); s_mode = 'v';
		} else if (b[0] == 's') {
			s_tilt = 1; s_mhz = 0; g_movie_set = 1;
			media_app.app_init(&s_ctl);
			s_last_frame_ms = millis(); s_mode = 'v';
#ifdef PANEL_CHECK
		} else if (b[0] == 'r') { s_mode = 0; delay(100); panel_check();
#endif
		} else if (b[0] == 'p') photos();
		else if (b[0] == 'l' && sscanf(b + 1, "%d", &a1) == 1) { g_movie_set = a1; s_mode = 'l'; visits(); }
	}
	if (s_mode != 'v') { delay(5); return; }
	if (isCheckAction) { isCheckAction = false; act_info = mpu.getAction(); }
	media_app.main_process(&s_ctl, act_info);
	act_info->active = ACTIVE_TYPE::UNKNOWN;                    /* app_controller.cpp main_process */
	act_info->isValid = 0;
}
