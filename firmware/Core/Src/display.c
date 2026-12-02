/*
 * display.c
 *
 * V3 OLED UI based on the validated V2 browser preview.  The editor remains
 * isolated behind the hold-0 boot gesture.
 */
#include "main.h"
#include "flash_midi_settings.h"
#include <stdio.h>
#include <string.h>
#include "ssd1306.h"
#include "usb_device.h"
#include "switch_router.h"
#include "tempo_clock.h"

static uint8_t performance_key;
static uint8_t performance_mode;
static uint16_t performance_number;
static uint8_t performance_value;
static uint8_t performance_exp[2];
static uint8_t performance_battery_percent;
static uint16_t performance_battery_centivolts;
static uint8_t performance_battery_valid;
static uint8_t rendered_usb_connected;
static uint8_t showing_settings;
static uint8_t settings_profile;
static uint8_t settings_selected_row;
static v3_save_status_t rendered_save_status = V3_SAVE_OFFLINE;
static uint8_t display_dirty;
static uint32_t next_display_tick;

static uint32_t boot_profile_until;
static uint8_t boot_profile_visible;
static uint8_t boot_profile;
static uint32_t rendered_settings_revision;

#define DISPLAY_REFRESH_INTERVAL_MS (33U)
#define SETTINGS_VISIBLE_ROWS       (5U)
#define SETTINGS_CURSOR_LINE        (2U)
#define PERFORMANCE_KEY_Y           (23U)
#define BOOT_PROFILE_MS              (750U)
#define LEFT_COLUMN_DIVIDER_X        (28U)
#define EXP_COLUMN_X                 (108U)
#define CENTER_LEFT_X                (LEFT_COLUMN_DIVIDER_X + 1U)
#define CENTER_WIDTH                 (EXP_COLUMN_X - CENTER_LEFT_X)
#define CENTERED_X(width)            (CENTER_LEFT_X + (CENTER_WIDTH - (width)) / 2U)
#define CUS_BANNER_WIDTH             (43U)
#define EXP_FILL_TOP                 (6U)
#define EXP_FILL_BOTTOM              (60U)
#define EXP_FILL_HEIGHT              (55U)
#define KEY_GRID_TOP                 (3U)
#define KEY_GRID_BOTTOM              (51U)
#define KEY_CELL_SIZE                (12U)
#define KEY_CELL_GAP                 (3U)
#define KEY_GRID_PITCH               (KEY_CELL_SIZE + KEY_CELL_GAP)
#define KEY_GRID_WIDTH               (5U * KEY_GRID_PITCH - KEY_CELL_GAP)
#define KEY_GRID_X                   CENTERED_X(KEY_GRID_WIDTH)

static void fill_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                      SSD1306_COLOR color)
{
    /* Clip every primitive to the 128 x 64 logical framebuffer.  This keeps
     * a future layout change from wrapping at either display edge. */
    const uint16_t right = (uint16_t)x + width;
    const uint16_t bottom = (uint16_t)y + height;
    const uint8_t clipped_right = right > SSD1306_WIDTH ? SSD1306_WIDTH : (uint8_t)right;
    const uint8_t clipped_bottom = bottom > SSD1306_HEIGHT ? SSD1306_HEIGHT : (uint8_t)bottom;
    for (uint8_t iy = y; iy < clipped_bottom; iy++)
        for (uint8_t ix = x; ix < clipped_right; ix++)
            ssd1306_DrawPixel(ix, iy, color);
}

static void draw_performance_detail(char *text)
{
    /* Keep MIDI command details in the left column. */
    if (performance_mode == V3_KEY_CC) {
        ssd1306_SetCursor(2, 36);
        ssd1306_WriteString("CC", Font_6x8, White);
        snprintf(text, 18, "%03u", performance_number);
        ssd1306_SetCursor(2, 44);
        ssd1306_WriteString(text, Font_6x8, White);
        snprintf(text, 18, "%03u", performance_value);
        ssd1306_SetCursor(2, 52);
        ssd1306_WriteString(text, Font_6x8, White);
    } else if (performance_mode == V3_KEY_PC) {
        ssd1306_SetCursor(2, 40);
        ssd1306_WriteString("PC", Font_6x8, White);
        snprintf(text, 18, "%03u", performance_number);
        ssd1306_SetCursor(2, 50);
        ssd1306_WriteString(text, Font_6x8, White);
    } else {
        ssd1306_SetCursor(2, 40);
        ssd1306_WriteString("CLK", Font_6x8, White);
        if (performance_value) snprintf(text, 18, "%u", performance_number);
        else strcpy(text, "TAP");
        ssd1306_SetCursor(2, 50);
        ssd1306_WriteString(text, Font_6x8, White);
    }
}

static uint8_t settings_first_visible_row(uint8_t selected_row)
{
    /* Put the selected row on the centre (third) line while there are rows
     * on both sides.  At either end, clamp the list rather than leaving
     * blank lines on screen. */
    uint8_t first_row = selected_row > SETTINGS_CURSOR_LINE ?
        selected_row - SETTINGS_CURSOR_LINE : 0U;
    const uint8_t last_first_row = 32U - SETTINGS_VISIBLE_ROWS;
    if (first_row > last_first_row) first_row = last_first_row;
    return first_row;
}

static void draw_small_bpm(uint8_t x, uint8_t y, uint16_t bpm)
{
    /* Three 3x5 digits plus two one-pixel gaps fit inside a cell. */
    static const uint8_t digit_rows[10][5] = {
        {7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1},
        {7,4,7,1,7}, {7,4,7,5,7}, {7,1,2,2,2}, {7,5,7,5,7}, {7,5,7,1,7}
    };
    if (bpm > 999U) return;
    const uint8_t digits = bpm >= 100U ? 3U : bpm >= 10U ? 2U : 1U;
    const uint8_t width = digits * 4U - 1U;
    uint8_t digit_x = x + (KEY_CELL_SIZE - width) / 2U;
    uint16_t divisor = digits == 3U ? 100U : digits == 2U ? 10U : 1U;
    for (; divisor != 0U; divisor /= 10U, digit_x += 4U) {
        const uint8_t digit = (bpm / divisor) % 10U;
        for (uint8_t row = 0U; row < 5U; ++row)
            for (uint8_t col = 0U; col < 3U; ++col)
                if (digit_rows[digit][row] & (4U >> col))
                    ssd1306_DrawPixel(digit_x + col, y + row, White);

    }
}

static void draw_performance_keys(void)
{
    const v3_profile_settings_t *settings = v3_settings_profile(switch_current_page);
    const uint16_t active = switch_router_active_toggle_mask(switch_current_page);
    const uint8_t clock_running = tempoClock_is_running();
    const uint16_t bpm = tempoClock_bpm();
    for (uint8_t key = 0U; key < V3_SWITCHES_PER_PROFILE; ++key) {
        /* Keep the original short CUS boot banner unobstructed. */
        if (boot_profile_visible && key < 5U) continue;
        const uint8_t x = KEY_GRID_X + (key % 5U) * KEY_GRID_PITCH;
        const uint8_t y = key < 5U ? KEY_GRID_TOP : KEY_GRID_BOTTOM;
        if (settings->key[key].mode == V3_KEY_MIDI_CLOCK && clock_running) {
            draw_small_bpm(x, y + (KEY_CELL_SIZE - 5U) / 2U, bpm);
        } else {
            ssd1306_DrawRectangle(x, y, x + KEY_CELL_SIZE - 1U,
                                  y + KEY_CELL_SIZE - 1U, White);
            if (active & (1U << key))
                fill_rect(x + 2U, y + 2U, KEY_CELL_SIZE - 4U,
                          KEY_CELL_SIZE - 4U, White);
        }
    }
}

static void draw_performance(void)
{
    char text[18];
    const uint8_t usb_connected = usb_device_is_connected();

    ssd1306_Fill(Black);
    rendered_usb_connected = usb_connected;
    if (usb_connected) {
        ssd1306_SetCursor(2, 2);
        ssd1306_WriteString("USB", Font_6x8, White);
    } else {
        ssd1306_SetCursor(2, 2);
        ssd1306_WriteString("BAT", Font_6x8, White);
        if (performance_battery_valid) {
            snprintf(text, sizeof(text), "%3u%%", performance_battery_percent);
            ssd1306_SetCursor(2, 12);
            ssd1306_WriteString(text, Font_6x8, White);
        } else {
            ssd1306_SetCursor(2, 12);
            ssd1306_WriteString("--%", Font_6x8, White);
        }
    }

    /* Separate the left status/command column from the central display. */
    ssd1306_Line(LEFT_COLUMN_DIVIDER_X, 2, LEFT_COLUMN_DIVIDER_X, 62, White);

    if (boot_profile_visible) {
        /* CUS selection is a short boot confirmation, not persistent UI. */
        fill_rect(CENTERED_X(CUS_BANNER_WIDTH), 2, CUS_BANNER_WIDTH, 12, White);
        ssd1306_SetCursor(CENTERED_X(5U * Font_6x8.FontWidth), 4);
        ssd1306_WriteString(boot_profile ? "CUS-2" : "CUS-1", Font_6x8, Black);
    }

    if (performance_mode == V3_KEY_MIDI_CLOCK) {
        /* Tempo is the active central value until another control is used. */
        snprintf(text, sizeof(text), "%u", performance_number);
        const uint8_t bpm_x = CENTERED_X(strlen(text) * Font_16x26.FontWidth);
        ssd1306_SetCursor(bpm_x, 16);
        ssd1306_WriteString(text, Font_16x26, White);
        ssd1306_SetCursor(CENTERED_X(3U * Font_6x8.FontWidth), 42);
        ssd1306_WriteString("BPM", Font_6x8, White);
    } else {
        text[0] = performance_key == 0U ? '0' :
            (char)('0' + performance_key);
        text[1] = '\0';
        ssd1306_SetCursor(CENTERED_X(Font_16x26.FontWidth), PERFORMANCE_KEY_Y);
        ssd1306_WriteString(text, Font_16x26, White);
    }

    draw_performance_keys();
    draw_performance_detail(text);

    for (uint8_t exp = 0U; exp < 2U; exp++) {
        const uint8_t x = (uint8_t)(EXP_COLUMN_X + exp * 11U);
        ssd1306_DrawRectangle(x, 4, x + 7U, 62, White);
        for (uint8_t percent = 20U; percent < 100U; percent += 20U) {
            const uint8_t y = (uint8_t)(EXP_FILL_BOTTOM -
                (uint16_t)percent * (EXP_FILL_HEIGHT - 1U) / 100U);
            /* Long graduations stay inside the bar, matching a level gauge. */
            ssd1306_Line(x + 1U, y, x + 4U, y, White);
        }
        const uint8_t filled = (uint8_t)((uint16_t)performance_exp[exp] *
                                         EXP_FILL_HEIGHT / 127U);
        if (filled) fill_rect(x + 2U, EXP_FILL_BOTTOM + 1U - filled,
                              4U, filled, White);
    }
}

void display_init(void)
{
    ssd1306_Init();
    display_dirty = 0U;
    next_display_tick = 0U;

    ssd1306_Fill(Black);
    const uint16_t version_width = (sizeof(FIRMWARE_VERSION) - 1U) * Font_6x8.FontWidth;
    const uint8_t version_x = version_width < SSD1306_WIDTH ?
        (SSD1306_WIDTH - version_width) / 2U : 0U;
    ssd1306_SetCursor(version_x, (SSD1306_HEIGHT - Font_6x8.FontHeight) / 2U);
    ssd1306_WriteString(FIRMWARE_VERSION, Font_6x8, White);
    ssd1306_UpdateScreen();
}

void display_setConfigName(void)
{
    /* The V3 splash is complete in display_init(); retain this entry point so
     * the startup sequence does not need an unrelated structural change. */
}

void display_setProfileName(uint8_t profile)
{
    showing_settings = 0U;
    const uint8_t startup_profile = profile ? 1U : 0U;
    performance_key = 1U;
    performance_mode = V3_KEY_CC;
    performance_number = v3_settings_profile(startup_profile)->key[0].number;
    performance_value = 127U;

    boot_profile = startup_profile;
    boot_profile_visible = 1U;
    boot_profile_until = HAL_GetTick() + BOOT_PROFILE_MS;
    performance_exp[0] = 0U;
    performance_exp[1] = 0U;
    display_dirty = 1U;
}

void display_performance_battery(uint8_t percent, uint16_t centivolts,
                                 uint8_t valid)
{
    if (showing_settings) return;
    if (performance_battery_percent == percent &&
        performance_battery_centivolts == centivolts &&
        performance_battery_valid == valid) return;
    performance_battery_percent = percent;
    performance_battery_centivolts = centivolts;
    performance_battery_valid = valid;
    display_dirty = 1U;
}

void display_performance_key(uint8_t key, uint8_t mode, uint16_t number,
                             uint8_t value)
{
    if (showing_settings) return;
    performance_key = key;
    performance_mode = mode;
    performance_number = number;
    performance_value = value;

    display_dirty = 1U;
}

void display_performance_expression(uint8_t exp1, uint8_t exp2)
{
    if (showing_settings ||
        (performance_exp[0] == exp1 && performance_exp[1] == exp2)) return;
    performance_exp[0] = exp1;
    performance_exp[1] = exp2;
    display_dirty = 1U;
}

static void draw_settings(void)
{
    char left[12], middle[14], right[8];
    const uint8_t profile = settings_profile;
    const uint8_t selected_row = settings_selected_row;
    const v3_profile_settings_t *p = v3_settings_profile(profile);

    ssd1306_Fill(Black);
    rendered_save_status = v3_settings_save_status();
    char error_text[5];
    const char *save_text;
    if (rendered_save_status == V3_SAVE_ERROR) {
        snprintf(error_text, sizeof(error_text), "E%u", v3_settings_save_error());
        save_text = error_text;
    } else {
        save_text = rendered_save_status == V3_SAVE_PENDING ? "WAIT" :
            rendered_save_status == V3_SAVE_SAVED ? "SAVED" :
            rendered_save_status == V3_SAVE_OFFLINE ? "OFF" : "";
    }
    ssd1306_SetCursor(0, 2);
    ssd1306_WriteString((char *)save_text, Font_6x8, White);

    fill_rect(43, 0, 43, 11, White);
    ssd1306_SetCursor(49, 2);
    ssd1306_WriteString(profile ? "CUS-2" : "CUS-1", Font_6x8, Black);
    ssd1306_SetCursor(3, 12);
    ssd1306_WriteString("NAME", Font_6x8, White);
    ssd1306_SetCursor(43, 12);
    ssd1306_WriteString("MOD", Font_6x8, White);
    ssd1306_SetCursor(91, 12);
    ssd1306_WriteString("VALUE", Font_6x8, White);
    ssd1306_Line(0, 20, 127, 20, White);

    const uint8_t first_row = settings_first_visible_row(selected_row);
    for (uint8_t line = 0; line < SETTINGS_VISIBLE_ROWS; line++) {
        uint8_t row = first_row + line;
        if (row >= 32) break;

        if (row < 2) {
            snprintf(left, sizeof(left), "EXP%u", row + 1U);
            strcpy(middle, "CC");
            snprintf(right, sizeof(right), "%3u", p->exp_cc[row]);
        } else {
            uint8_t key = (row - 2U) / 3U;
            uint8_t field = (row - 2U) % 3U;
            snprintf(left, sizeof(left), "KEY %u", key == 9U ? 0U : key + 1U);
            if (field == 0U) {
                strcpy(middle, "MOD");
                strcpy(right, p->key[key].mode == V3_KEY_CC ? "CC" :
                    p->key[key].mode == V3_KEY_PC ? "PC" : "CLK");
            } else if (field == 1U) {
                strcpy(middle, "CC#/PC#");
                if (p->key[key].mode == V3_KEY_MIDI_CLOCK) strcpy(right, "--");
                else snprintf(right, sizeof(right), "%3u", p->key[key].number);
            } else {
                strcpy(middle, "TAG");
                strcpy(right, p->key[key].toggle ? "ON" : "OFF");
            }
        }

        const uint8_t selected = row == selected_row;
        uint8_t y = 22U + line * 8U;
        if (selected) fill_rect(0, y - 1U, 128, 8, White);
        ssd1306_SetCursor(3, y);
        ssd1306_WriteString(left, Font_6x8, selected ? Black : White);
        ssd1306_SetCursor(43, y);
        ssd1306_WriteString(middle, Font_6x8, selected ? Black : White);
        ssd1306_SetCursor(91, y);
        ssd1306_WriteString(right, Font_6x8, selected ? Black : White);
    }
}

void display_show_settings(uint8_t profile, uint8_t selected_row)
{
    showing_settings = 1U;
    settings_profile = profile;
    settings_selected_row = selected_row;
    display_dirty = 1U;
}

void display_task(void)
{
    const uint32_t now = HAL_GetTick();

    if (!showing_settings && boot_profile_visible &&
        (int32_t)(now - boot_profile_until) >= 0) {
        boot_profile_visible = 0U;
        display_dirty = 1U;
    }
    if (showing_settings && rendered_save_status != v3_settings_save_status())
        display_dirty = 1U;
    if (!showing_settings &&
        rendered_usb_connected != usb_device_is_connected()) display_dirty = 1U;
    const uint32_t revision = v31_settings_revision();
    if (!showing_settings && rendered_settings_revision != revision) display_dirty = 1U;
    if (!display_dirty || (int32_t)(now - next_display_tick) < 0 ||
        ssd1306_IsUpdateBusy()) return;

    if (showing_settings) draw_settings();
    else {
        draw_performance();
        rendered_settings_revision = revision;
    }

    ssd1306_UpdateScreen();
    if (ssd1306_IsUpdateBusy()) display_dirty = 0U;
    next_display_tick = now + DISPLAY_REFRESH_INTERVAL_MS;
}
