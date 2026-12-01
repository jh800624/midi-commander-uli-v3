#include "v31_gesture.h"

static uint8_t elapsed_at_least(uint32_t now, uint32_t then, uint32_t duration)
{
  return (uint32_t)(now - then) >= duration;
}

void v31_gesture_reset(v31_gesture_t *gesture, uint8_t suppress_until_release)
{
  gesture->press_tick = 0U;
  gesture->settings_revision = 0U;
  gesture->active = 0U;
  gesture->hold_enabled = 0U;
  gesture->hold_fired = 0U;
  gesture->suppress_until_release = suppress_until_release ? 1U : 0U;
}

v31_gesture_action_t v31_gesture_press(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint8_t hold_enabled)
{
  if (gesture->suppress_until_release) return V31_GESTURE_NONE;
  gesture->press_tick = now;
  gesture->settings_revision = settings_revision;
  gesture->active = hold_enabled ? 1U : 0U;
  gesture->hold_enabled = hold_enabled ? 1U : 0U;
  gesture->hold_fired = 0U;
  return hold_enabled ? V31_GESTURE_NONE : V31_GESTURE_ACTION_A;
}

v31_gesture_action_t v31_gesture_poll(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint32_t hold_ms)
{
  if (!gesture->active || !gesture->hold_enabled || gesture->hold_fired)
    return V31_GESTURE_NONE;
  if (gesture->settings_revision != settings_revision) {
    v31_gesture_reset(gesture, 1U);
    return V31_GESTURE_NONE;
  }
  if (!elapsed_at_least(now, gesture->press_tick, hold_ms))
    return V31_GESTURE_NONE;
  gesture->hold_fired = 1U;
  return V31_GESTURE_ACTION_B;
}

v31_gesture_action_t v31_gesture_release(v31_gesture_t *gesture,
    uint32_t now, uint32_t settings_revision, uint32_t hold_ms)
{
  if (gesture->suppress_until_release) {
    gesture->suppress_until_release = 0U;
    return V31_GESTURE_NONE;
  }
  if (!gesture->active) return V31_GESTURE_NONE;
  if (gesture->settings_revision != settings_revision) {
    v31_gesture_reset(gesture, 0U);
    return V31_GESTURE_NONE;
  }
  gesture->active = 0U;
  if (gesture->hold_fired) return V31_GESTURE_NONE;
  if (elapsed_at_least(now, gesture->press_tick, hold_ms)) {
    gesture->hold_fired = 1U;
    return gesture->hold_enabled ? V31_GESTURE_ACTION_B : V31_GESTURE_NONE;
  }
  return V31_GESTURE_ACTION_A;
}
