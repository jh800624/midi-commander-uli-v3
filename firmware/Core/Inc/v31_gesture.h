#ifndef INC_V31_GESTURE_H_
#define INC_V31_GESTURE_H_

#include <stdint.h>

typedef enum {
  V31_GESTURE_NONE = 0,
  V31_GESTURE_ACTION_A,
  V31_GESTURE_ACTION_B
} v31_gesture_action_t;

typedef struct {
  uint32_t press_tick;
  uint32_t settings_revision;
  uint8_t active;
  uint8_t hold_enabled;
  uint8_t hold_fired;
  uint8_t suppress_until_release;
} v31_gesture_t;

void v31_gesture_reset(v31_gesture_t *gesture, uint8_t suppress_until_release);
v31_gesture_action_t v31_gesture_press(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint8_t hold_enabled);
v31_gesture_action_t v31_gesture_poll(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint32_t hold_ms);
v31_gesture_action_t v31_gesture_release(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint32_t hold_ms);

#endif /* INC_V31_GESTURE_H_ */
