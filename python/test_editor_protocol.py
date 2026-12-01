"""Build and run the actual v3.1 SysEx state machine against mock storage."""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_boot_usb_led_regressions import FW


class EditorProtocolTests(unittest.TestCase):
    def test_transaction_and_read_snapshot(self):
        harness = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "editor_protocol.h"
#include "flash_midi_settings.h"
static uint8_t stored[V31_SETTINGS_BYTES], incoming[V31_SETTINGS_BYTES];
static unsigned commits, online = 1;
static uint32_t revision;
static v3_save_status_t save = V3_SAVE_READY;
uint8_t v3_settings_persistence_enabled(void) { return online; }
v3_save_status_t v3_settings_save_status(void) { return save; }
uint8_t v3_settings_save_error(void) { return 0; }
uint32_t v31_settings_revision(void) { return revision; }
void v31_settings_export(uint8_t *p) { memcpy(p, stored, sizeof stored); }
uint8_t v31_settings_replace(const uint8_t *p) {
    if (p[0] > 100) return 0;
    commits++; revision++; save = V3_SAVE_PENDING;
    memcpy(stored, p, sizeof stored); return 1;
}
static uint8_t reply[EDITOR_FRAME_MAX];
static uint8_t request(uint8_t cmd, const uint8_t *data, uint8_t len, uint32_t now) {
    uint8_t frame[EDITOR_FRAME_MAX] = {0xf0, 0x7d, 0x55, 0x4c, 0x49, 1, cmd, 17};
    if (len) memcpy(frame + 8, data, len);
    frame[8 + len] = 0xf7;
    uint8_t n = editor_protocol_reply(frame, 9 + len, reply, now);
    assert(n >= 10 && reply[6] == (cmd|0x40) && reply[7] == 17 && reply[n-1] == 0xf7);
    return reply[8];
}
static uint8_t write_chunk(uint8_t i, uint32_t now) {
    uint8_t buf[17] = {i};
    const uint8_t n = i == 11 ? 8 : 16;
    memcpy(buf + 1, incoming + i*16, n);
    return request(4, buf, n+1, now);
}
int main(void) {
    assert(request(1, 0, 0, 0) == 0 && reply[9] == 3 && reply[10] == 1 && reply[12] == 12);
    uint8_t bad[] = {0xf0,0x7d,0x55,0x4c,0x49,2,1,0,0xf7};
    assert(editor_protocol_reply(bad, sizeof bad, reply, 0) == 0);
    assert(write_chunk(0, 0) == 2);
    assert(request(3, 0, 0, 1) == 0);
    assert(write_chunk(0, 2) == 0);
    assert(request(5, 0, 0, 3) == 2 && commits == 0);
    assert(request(7, 0, 0, 4) == 0);
    memset(incoming, 42, sizeof incoming);
    assert(request(3, 0, 0, 5) == 0);
    for (int i = 11; i >= 0; --i) assert(write_chunk(i, 6) == 0);
    assert(request(5, 0, 0, 7) == 0 && commits == 1);
    assert(request(6, 0, 0, 8) == 0 && reply[9] == V3_SAVE_PENDING);
    save = V3_SAVE_SAVED;
    assert(request(6, 0, 0, 9) == 0 && reply[9] == V3_SAVE_SAVED);
    uint8_t index = 0;
    assert(request(2, &index, 1, 10) == 0 && reply[10] == 42);
    revision++;
    index = 11;
    assert(request(2, &index, 1, 11) == 2);
    assert(request(3, 0, 0, 12) == 0);
    revision++;
    assert(write_chunk(0, 13) == 2 && commits == 1);
    assert(request(3, 0, 0, UINT32_MAX-5) == 0);
    assert(write_chunk(0, 12) == 0); /* wraps safely */
    assert(write_chunk(0, 12000) == 2);
    assert(request(3, 0, 0, 12001) == 0);
    editor_protocol_reset();
    assert(write_chunk(0, 12002) == 2);
    online = 0;
    assert(request(3, 0, 0, 12003) == 4);
}
'''
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / 'protocol-test'
            result = subprocess.run([
                'cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-I', str(FW / 'Core/Inc'), str(FW / 'Core/Src/editor_protocol.c'),
                '-x', 'c', '-', '-o', str(binary),
            ], input=harness, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            run = subprocess.run([str(binary)], text=True, capture_output=True)
            self.assertEqual(run.returncode, 0, run.stderr)
