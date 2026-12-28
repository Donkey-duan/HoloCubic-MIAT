/* main_neutral.c - entry point of the PC platform.
 * usage: <exe> <sd_root> <scenario.csv> <events.jsonl> [--fail-imu] [--tail-ms N]
 * Calls setup() once and loop() until the virtual time passes the last scenario row
 * plus the tail (default 2000 ms). A watchdog thread ends the run with exit code 3 and a
 * "hang" event when setup() or one loop() does not return within 5 s of real time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include "hal.h"
#include "hal_neutral.h"

static volatile unsigned long s_returns;
static volatile int s_running = 1;

static void *watchdog(void *arg)
{
	unsigned long seen = (unsigned long)-1;
	int still = 0;
	(void)arg;
	while (s_running) {
		sleep(1);
		if (s_returns == seen) {
			if (++still >= 5) {
				hn_event_raw("{\"ev\":\"hang\"}");
				_exit(3);
			}
		} else {
			seen = s_returns;
			still = 0;
		}
	}
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_t wd;
	int fail_imu = 0;
	uint32_t tail = 2000, end;
	if (argc < 4) {
		fprintf(stderr, "usage: %s <sd_root> <scenario.csv> <events.jsonl> [--fail-imu] [--tail-ms N]\n", argv[0]);
		return 2;
	}
	for (int i = 4; i < argc; i++) {
		if (!strcmp(argv[i], "--fail-imu")) fail_imu = 1;
		else if (!strcmp(argv[i], "--tail-ms") && i + 1 < argc) tail = (uint32_t)atoi(argv[++i]);
	}
	if (hn_setup(argv[1], argv[2], argv[3], fail_imu) != 0) {
		fprintf(stderr, "cannot open %s or %s\n", argv[2], argv[3]);
		return 2;
	}
	end = hn_scenario_end_ms() + tail;
	pthread_create(&wd, NULL, watchdog, NULL);
	setup();
	s_returns++;
	while (hn_now_us() / 1000 < end) {
		loop();
		hn_loop_returned();
		s_returns++;
	}
	s_running = 0;
	hn_finish("end");
	return 0;
}
