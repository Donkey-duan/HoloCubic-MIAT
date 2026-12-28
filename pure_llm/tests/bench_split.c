/* bench_split.c - how the decoding time splits between the CPU part (header + entropy decoding
 * + de-quantisation) and the part moved to the accelerator (IDCT + colour conversion).
 * Includes src/jpeg_dec.c to time its static stages separately, on every frame of the movies
 * and every photo, repeated R times. Also prints the accelerator time from its fixed latency.
 * usage: bench_split <repeat> <file.jpg|file.mjpeg>... */
#include "../src/jpeg_dec.c"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <windows.h>

static double now_us(void)
{
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart * 1e6 / (double)f.QuadPart;
}

static double t_ent, t_pix;
static long n_mcu, n_img;

static void bench_one(const uint8_t *p, size_t len)
{
	jdec_t *jd = &J;
	jpg_mem_t m = { p, len, 0 };
	unsigned x, y;
	memset(jd, 0, offsetof(jdec_t, coef));
	jd->in = jpg_mem_in; jd->in_ctx = &m; jd->pool = POOL_SIZE;
	if (prepare(jd) != JR_OK) return;
	for (y = 0; y < jd->height; y += jd->msy * 8u)
		for (x = 0; x < jd->width; x += jd->msx * 8u) {
			double t0 = now_us(), t1, t2;
			if (mcu_entropy(jd) != JR_OK) return;
			t1 = now_us();
			mcu_cpu_pixels(jd);
			t2 = now_us();
			t_ent += t1 - t0; t_pix += t2 - t1; n_mcu++;
		}
	n_img++;
}

int main(int argc, char **argv)
{
	int rep = atoi(argv[1]);
	for (int r = 0; r < rep; r++)
		for (int i = 2; i < argc; i++) {
			FILE *f = fopen(argv[i], "rb");
			static uint8_t buf[1 << 20];
			size_t n, k, s = 0;
			if (!f) continue;
			n = fread(buf, 1, sizeof buf, f);
			fclose(f);
			if (!strstr(argv[i], ".mjpeg")) { bench_one(buf, n); continue; }
			for (k = 0; k + 1 < n; k++) {
				if (buf[k] == 0xFF && buf[k + 1] == 0xD8) s = k;
				if (buf[k] == 0xFF && buf[k + 1] == 0xD9) bench_one(buf + s, k + 2 - s);
			}
		}
	printf("images %ld, MCUs %ld\n", n_img, n_mcu);
	printf("CPU part  (entropy + de-quantisation): %8.3f us/MCU  %5.1f %%\n", t_ent / n_mcu, 100 * t_ent / (t_ent + t_pix));
	printf("HW part   (IDCT + colour, in software): %8.3f us/MCU  %5.1f %%\n", t_pix / n_mcu, 100 * t_pix / (t_ent + t_pix));
	printf("accelerator at 100 MHz: 161 clocks = 1.610 us/MCU (load 390 + read 256 words over the bus)\n");
	return 0;
}
