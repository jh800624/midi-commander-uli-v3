"""Run the firmware storage implementation against a 1 KB 24C08 test double."""
import unittest

from test_boot_usb_led_regressions import run_c, source
from test_editor_settings import legacy_record


class EditorEepromRuntimeTests(unittest.TestCase):
    def test_migration_commit_interrupted_write_and_reboot(self):
        legacy = bytearray(64)
        legacy[0:5] = bytes([11, 4, 1, 42, 1])
        older = bytearray(legacy)
        older[3] = 17
        fixtures = '\n'.join(f'static const uint8_t {name}[80] = {{{",".join(map(str, data))}}};'
                             for name, data in [('legacy_new', legacy_record(5, legacy)),
                                                ('legacy_old', legacy_record(4, older))])
        firmware = source('Core/Src/flash_midi_settings.c')
        for header in ['main.h', 'flash_midi_settings.h', 'safety.h', 'ssd1306.h']:
            firmware = firmware.replace(f'#include "{header}"', '')
        run_c(r'''
#include <stdint.h>
#include <string.h>
#include <assert.h>
static uint8_t eeprom[1024];
static uint32_t tick;
static uint8_t read_error, write_error;
static unsigned writes;
static int hi2c1;
#define HAL_OK 0
#define HAL_I2C_STATE_READY 0
#define I2C_MEMADD_SIZE_8BIT 1
static uint16_t absolute(uint16_t addr, uint16_t pos) { return (((addr >> 1) & 3U) << 8) + pos; }
int HAL_I2C_IsDeviceReady(int *h, uint16_t addr, int tries, int delay) { return HAL_OK; }
int HAL_I2C_Mem_Read(int *h, uint16_t addr, uint16_t pos, int width, uint8_t *out, uint16_t len, int timeout) {
    if (read_error) return 1;
    assert(pos + len <= 256 && absolute(addr,pos) + len <= sizeof eeprom);
    memcpy(out, eeprom + absolute(addr,pos), len);
    return HAL_OK;
}
int HAL_I2C_Mem_Write(int *h, uint16_t addr, uint16_t pos, int width, uint8_t *data, uint16_t len, int timeout) {
    if (write_error) return 1;
    const uint16_t at = absolute(addr,pos);
    assert(at >= 0x180 && at + len <= sizeof eeprom && ((pos & 15) + len <= 16));
    memcpy(eeprom + at, data, len); ++writes;
    return HAL_OK;
}
int HAL_I2C_GetState(int *h) { return HAL_I2C_STATE_READY; }
uint32_t HAL_GetTick(void) { return tick; }
void HAL_Delay(uint32_t n) { tick += n; }
void safety_watchdog_refresh(void) {}
int ssd1306_IsUpdateBusy(void) { return 0; }
''' + source('Core/Inc/flash_midi_settings.h') + firmware + fixtures + r'''
static void finish_save(void) {
    tick += 301;
    for (unsigned i = 0; i < 32 && v3_settings_save_status() != V3_SAVE_SAVED; i++) {
        unsigned before = writes;
        v3_settings_task();
        assert(writes - before <= 1);
    }
    assert(v3_settings_save_status() == V3_SAVE_SAVED);
}
int main(void) {
    uint8_t a[V31_SETTINGS_BYTES], b[V31_SETTINGS_BYTES];
    memset(eeprom, 0xff, sizeof eeprom);
    memcpy(eeprom + 0x080, legacy_old, 80); memcpy(eeprom + 0x100, legacy_new, 80);
    assert(v3_settings_init());
    v31_settings_export(a);
    assert(a[0] == 11 && a[1] == 4 && a[2] == 1 && a[3] == 42 && a[4] == 0);
    assert(a[6] == 0 && a[10] == 2);
    finish_save();
    assert(v3_settings_init() && v3_settings_save_status() == V3_SAVE_READY);
    v31_settings_export(b); assert(!memcmp(a,b,sizeof a));
    b[6] = 3;
    assert(!v31_settings_replace(b) && v31_settings_revision() == 0);
    b[6] = 1; b[7] = 68; b[8] = 1;
    assert(v31_settings_replace(b) && v31_settings_revision() == 1);
    tick += 301; v3_settings_task(); v3_settings_task(); /* power lost before commit */
    assert(v3_settings_init()); v31_settings_export(b);
    assert(!memcmp(a,b,sizeof a));
    b[6] = 1; b[7] = 68; b[8] = 1;
    assert(v31_settings_replace(b));
    write_error = 1; tick += 301; v3_settings_task(); assert(v3_settings_save_status() == V3_SAVE_ERROR);
    write_error = 0; tick += 1501; finish_save();
    assert(v3_settings_init()); v31_settings_export(a);
    assert(!memcmp(a,b,sizeof a));
    assert(!memcmp(eeprom+0x080,legacy_old,80) && !memcmp(eeprom+0x100,legacy_new,80));
    read_error = 1; unsigned before = writes;
    assert(!v3_settings_init() && !v31_settings_replace(b));
    tick += 10000; v3_settings_task(); assert(writes == before);
}
''')
