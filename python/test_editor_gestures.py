#!/usr/bin/env python3
"""Host tests for the v3.1 per-key Tap/Hold state machine."""
import pathlib
import subprocess
import tempfile
import textwrap
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
INCLUDE = ROOT / "firmware/Core/Inc"
SOURCE = ROOT / "firmware/Core/Src/v31_gesture.c"

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include "v31_gesture.h"

static void test_boundaries(void) {
  v31_gesture_t g = {0};
  assert(v31_gesture_press(&g, 100U, 1U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&g, 2099U, 1U, 2000U) == V31_GESTURE_ACTION_A);
  assert(v31_gesture_press(&g, 300U, 1U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&g, 2300U, 1U, 2000U) == V31_GESTURE_ACTION_B);
  assert(v31_gesture_release(&g, 2301U, 1U, 2000U) == V31_GESTURE_NONE);
}

static void test_poll_and_wrap(void) {
  v31_gesture_t g = {0};
  assert(v31_gesture_press(&g, UINT32_MAX - 100U, 7U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_poll(&g, 398U, 7U, 500U) == V31_GESTURE_NONE);
  assert(v31_gesture_poll(&g, 399U, 7U, 500U) == V31_GESTURE_ACTION_B);
  assert(v31_gesture_release(&g, 400U, 7U, 500U) == V31_GESTURE_NONE);
}

static void test_independent_and_cancellation(void) {
  v31_gesture_t a = {0}, b = {0};
  assert(v31_gesture_press(&a, 10U, 2U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_press(&b, 20U, 2U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_poll(&a, 510U, 2U, 500U) == V31_GESTURE_ACTION_B);
  assert(v31_gesture_release(&b, 519U, 2U, 500U) == V31_GESTURE_ACTION_A);
  assert(v31_gesture_press(&a, 600U, 3U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_poll(&a, 1100U, 4U, 500U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&a, 1200U, 4U, 500U) == V31_GESTURE_NONE);
  assert(v31_gesture_press(&a, 1300U, 4U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&a, 1400U, 4U, 500U) == V31_GESTURE_ACTION_A);
}

static void test_press_and_suppression(void) {
  v31_gesture_t g = {0};
  assert(v31_gesture_press(&g, 1U, 1U, 0U) == V31_GESTURE_ACTION_A);
  assert(v31_gesture_release(&g, 2U, 1U, 500U) == V31_GESTURE_NONE);
  v31_gesture_reset(&g, 1U);
  assert(v31_gesture_press(&g, 3U, 1U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&g, 4U, 1U, 500U) == V31_GESTURE_NONE);
  assert(v31_gesture_press(&g, 5U, 1U, 1U) == V31_GESTURE_NONE);
  assert(v31_gesture_release(&g, 6U, 1U, 500U) == V31_GESTURE_ACTION_A);
}

int main(void) {
  test_boundaries(); test_poll_and_wrap(); test_independent_and_cancellation();
  test_press_and_suppression();
  return 0;
}
'''

class GestureTests(unittest.TestCase):
    def test_actual_c_implementation(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = pathlib.Path(tmp) / "gesture_test"
            harness = pathlib.Path(tmp) / "gesture_test.c"
            harness.write_text(textwrap.dedent(HARNESS))
            subprocess.run([
                "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(INCLUDE),
                str(harness), str(SOURCE), "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == "__main__":
    unittest.main()
