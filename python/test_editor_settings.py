"""Host regressions for the v3.1 EEPROM settings wire contract.

These tests deliberately model only the persisted byte format; physical I2C
and EEPROM behavior are not covered by this test.
"""
import pathlib
import unittest
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = (ROOT / "firmware/Core/Inc/flash_midi_settings.h").read_text()
SOURCE = (ROOT / "firmware/Core/Src/flash_midi_settings.c").read_text()
PROFILES, KEYS, KEY_BYTES, IMAGE_BYTES = 2, 10, 9, 184


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def legacy_record(generation, profiles):
    body = b"ULI3" + (1).to_bytes(2, "little") + (80).to_bytes(2, "little")
    body += generation.to_bytes(4, "little") + profiles
    return body + crc32(body).to_bytes(4, "little")


def legacy_valid(record):
    return (len(record) == 80 and record[:4] == b"ULI3" and
            int.from_bytes(record[4:6], "little") == 1 and
            int.from_bytes(record[6:8], "little") == 80 and
            int.from_bytes(record[-4:], "little") == crc32(record[:-4]))


def migrate(slot_a, slot_b):
    choices = [record for record in (slot_a, slot_b) if legacy_valid(record)]
    if not choices:
        return None
    old = max(choices, key=lambda record: int.from_bytes(record[8:12], "little"))
    image = bytearray(IMAGE_BYTES)
    for profile in range(PROFILES):
        old_base, new_base = 12 + profile * 32, profile * 92
        image[new_base:new_base + 2] = old[old_base:old_base + 2]
        for key in range(KEYS):
            mode, number, toggle = old[old_base + 2 + key * 3:old_base + 5 + key * 3]
            # Firmware sanitize_settings normalizes legacy PC/Clock toggle.
            image[new_base + 2 + key * KEY_BYTES:new_base + 5 + key * KEY_BYTES] = (
                mode, number, toggle if mode == 0 else 0)
            image[new_base + 2 + key * KEY_BYTES + 8] = 2
    return bytes(image)


def image_valid(image):
    if len(image) != IMAGE_BYTES:
        return False
    for profile in range(PROFILES):
        base = profile * 92
        if image[base] > 127 or image[base + 1] > 127:
            return False
        for key in range(KEYS):
            mode, number, toggle, channel, hold_mode, hold_number, hold_toggle, hold_channel, hold_time = image[base + 2 + key * KEY_BYTES:base + 2 + (key + 1) * KEY_BYTES]
            if mode > 2 or number > 127 or toggle > 1 or channel > 15:
                return False
            if hold_mode > 2 or hold_number > 127 or hold_toggle > 1 or hold_channel > 15 or hold_time > 2:
                return False
            if (mode != 0 and toggle) or (hold_mode != 1 and hold_toggle):
                return False
    return True


class EditorSettingsTests(unittest.TestCase):
    def test_public_wire_contract_and_incremental_writer_are_present(self):
        for field in ("mode", "number", "toggle", "channel", "hold_mode",
                      "hold_number", "hold_toggle", "hold_channel", "hold_time"):
            self.assertIn("uint8_t " + field + ";", HEADER)
        self.assertIn("#define V31_SETTINGS_BYTES       (184U)", HEADER)
        self.assertIn("void v31_settings_export(uint8_t *out);", HEADER)
        self.assertIn("uint8_t v31_settings_replace(const uint8_t *data);", HEADER)
        self.assertIn("uint32_t v31_settings_revision(void);", HEADER)
        self.assertIn("V31_EEPROM_SLOT0         (0x0180U)", SOURCE)
        self.assertIn("V31_EEPROM_SLOT1         (0x0280U)", SOURCE)
        self.assertIn("static uint8_t write_slot_step(void)", SOURCE)
        self.assertIn("Writes exactly one EEPROM page per call", SOURCE)

    def test_newest_valid_legacy_slot_migrates_and_disables_long_press(self):
        old_a = bytearray(64)
        old_b = bytearray(64)
        # Newest legacy record: profile 0 key 0 is PC with stale toggle=1.
        old_b[0:2] = b"\x0b\x04"
        old_b[2:5] = bytes((1, 42, 1))
        image = migrate(legacy_record(4, bytes(old_a)), legacy_record(5, bytes(old_b)))
        self.assertEqual(len(image), IMAGE_BYTES)
        self.assertEqual(image[:11], bytes((11, 4, 1, 42, 0, 0, 0, 0, 0, 0, 2)))
        self.assertTrue(image_valid(image))

    def test_invalid_remote_image_is_rejected_without_normalization(self):
        image = bytearray(IMAGE_BYTES)
        for profile in range(PROFILES):
            image[profile * 92:profile * 92 + 2] = b"\x0b\x04"
            for key in range(KEYS):
                image[profile * 92 + 2 + key * KEY_BYTES + 8] = 2
        self.assertTrue(image_valid(image))
        image[2] = 1  # PC
        image[4] = 1  # PC toggle is forbidden, not silently rewritten.
        self.assertFalse(image_valid(image))
        image[4] = 0
        image[6] = 3  # Invalid hold mode.
        self.assertFalse(image_valid(image))


if __name__ == "__main__":
    unittest.main()
