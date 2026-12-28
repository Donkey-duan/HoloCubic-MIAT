/* gesture.h - tilt gestures from the accelerometer (behaviour of IMU::getAction() of the
 * original firmware, sampled every IMU_PERIOD_MS):
 *   acc[1] >  4000          TURN_LEFT          acc[1] < -4000   TURN_RIGHT
 *   1000 < |acc[1]| <= 4000 SHAKE
 *   acc[0] >  5000          UP   (forward)     acc[0] < -5000   DOWN (backward)
 *   3 equal samples in a row: UP -> GO_FORWARD (enter), DOWN -> RETURN (back); the two older
 *   samples are then forgotten so the next long press needs 2 more samples.
 */
#ifndef GESTURE_H
#define GESTURE_H
#include <stdint.h>

typedef enum {
	ACT_TURN_RIGHT = 0, ACT_RETURN, ACT_TURN_LEFT, ACT_UP, ACT_DOWN, ACT_GO_FORWARD,
	ACT_SHAKE, ACT_UNKNOWN
} act_t;

void gesture_reset(void);
act_t gesture_update(const int16_t acc[3]);     /* one sample -> the action it produces */
const char *gesture_name(act_t a);

#endif
