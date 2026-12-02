"""Exercise the firmware OLED primitives and the real per-profile toggle mapping."""
import re
import unittest

from test_boot_usb_led_regressions import function, run_c, source


class OLEDGridTests(unittest.TestCase):
    def test_renderer_keeps_grid_inside_center_and_draws_bpm(self):
        display = source('Core/Src/display.c')
        signatures = ('static void fill_rect(', 'static void draw_small_bpm(',
                      'static void draw_performance_keys(')
        bodies = []
        for signature in signatures:
            start = display.index(signature)
            bodies.append(display[start:display.index('{', start)] + function(display, signature))
        defines = '\n'.join(re.findall(
            r'^#define (?:LEFT_COLUMN_DIVIDER_X|EXP_COLUMN_X|CENTER|CUS_BANNER_WIDTH|KEY_(?:GRID|CELL)_).*$',
            display, re.M))
        run_c('''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#define SSD1306_WIDTH 128
#define SSD1306_HEIGHT 64
#define V3_KEY_MIDI_CLOCK 2
#define V3_SWITCHES_PER_PROFILE 10
typedef enum {Black,White} SSD1306_COLOR;
typedef struct {struct {uint8_t mode;} key[10];} v3_profile_settings_t;
static v3_profile_settings_t settings;
static uint8_t switch_current_page, boot_profile_visible, running;
static uint16_t active, bpm;
static uint8_t pixels[64][128];
const v3_profile_settings_t *v3_settings_profile(uint8_t p) {return &settings;}
uint16_t switch_router_active_toggle_mask(uint8_t p) {return active;}
uint8_t tempoClock_is_running(void) {return running;}
uint16_t tempoClock_bpm(void) {return bpm;}
void ssd1306_DrawPixel(uint8_t x,uint8_t y,SSD1306_COLOR c) {
    assert(x >= 32 && x <= 103 && ((y >= 3 && y <= 14) || (y >= 51 && y <= 62)));
    pixels[y][x] = c;
}
void ssd1306_DrawRectangle(uint8_t x,uint8_t y,uint8_t right,uint8_t bottom,SSD1306_COLOR c) {
    for(unsigned i=x;i<=right;i++) {ssd1306_DrawPixel(i,y,c);ssd1306_DrawPixel(i,bottom,c);}
    for(unsigned i=y;i<=bottom;i++) {ssd1306_DrawPixel(x,i,c);ssd1306_DrawPixel(right,i,c);}
}
''' + defines + '\n' + '\n'.join(bodies) + '''
int main(void) {
    assert(CENTER_LEFT_X == 29U && CENTER_WIDTH == 79U);
    assert(KEY_GRID_X == 32U && KEY_GRID_WIDTH == 72U);
    assert(KEY_GRID_X - CENTER_LEFT_X == 3U);
    assert(EXP_COLUMN_X - (KEY_GRID_X + KEY_GRID_WIDTH) == 4U);
    assert(CENTERED_X(CUS_BANNER_WIDTH) == 47U);
    /* Even-width text can only be centered to within half a pixel. */
    assert(CENTERED_X(16U) == 60U && CENTERED_X(32U) == 52U);
    assert(CENTERED_X(48U) == 44U && CENTERED_X(18U) == 59U);
    active = (1U<<1) | (1U<<7);
    draw_performance_keys();
    for (unsigned row=0;row<2;row++) {
        unsigned y=row ? 51 : 3;
        for (unsigned col=0;col<5;col++) {
            unsigned x=32+15*col;
            unsigned on=(active >> (5*row+col)) & 1U;
            for (unsigned dy=0;dy<12;dy++) {
                for (unsigned dx=0;dx<12;dx++) {
                    unsigned border=dx==0 || dx==11 || dy==0 || dy==11;
                    unsigned fill=on && dx>=2 && dx<=9 && dy>=2 && dy<=9;
                    assert(pixels[y+dy][x+dx] == (border || fill));
                }
                assert(!pixels[y+dy][x+12] && !pixels[y+dy][x+13] && !pixels[y+dy][x+14]);
            }
        }
    }
    memset(pixels,0,sizeof pixels);
    settings.key[9].mode=V3_KEY_MIDI_CLOCK; running=1; bpm=128;
    draw_performance_keys();
    /* In the bottom-right slot, the first row of 128 is .#..###.###. */
    assert(!pixels[51][92] && pixels[54][93] && !pixels[54][92] && !pixels[54][95]);
    assert(pixels[54][96] && pixels[54][97] && pixels[54][98] && !pixels[54][99]);
    assert(pixels[54][100] && pixels[54][101] && pixels[54][102]);
    memset(pixels,0,sizeof pixels);
    boot_profile_visible=1; running=0;
    draw_performance_keys();
    for (unsigned y=3;y<=14;y++) for(unsigned x=32;x<=103;x++) assert(!pixels[y][x]);
    assert(pixels[51][92] && !pixels[55][97]);
}
''')

    def test_state_is_cc_toggle_not_press_led_or_expression(self):
        router = source('Core/Src/switch_router.c')
        signature = 'uint16_t switch_router_active_toggle_mask(uint8_t profile)'
        run_c('''
#include <assert.h>
''' + source('Core/Inc/flash_midi_settings.h') + '''
static v3_profile_settings_t p[V3_PROFILE_COUNT];
static uint8_t v31_midi_toggle[V3_PROFILE_COUNT][V3_SWITCHES_PER_PROFILE][2];
const v3_profile_settings_t *v3_settings_profile(uint8_t profile) {return &p[profile];}
''' + signature + function(router, signature) + '''
int main(void) {
    p[0].key[1].toggle=1; v31_midi_toggle[0][1][0]=1;
    p[0].key[7].hold_mode=V31_HOLD_CC; p[0].key[7].hold_toggle=1; v31_midi_toggle[0][7][1]=1;
    p[0].key[8].mode=V3_KEY_PC; p[0].key[8].toggle=1; v31_midi_toggle[0][8][0]=1;
    v31_midi_toggle[0][9][0]=1;
    assert(switch_router_active_toggle_mask(0)==((1U<<1)|(1U<<7)));
    assert(!switch_router_active_toggle_mask(1) && !switch_router_active_toggle_mask(2));
    p[0].key[1].hold_mode=V31_HOLD_CC; p[0].key[1].hold_toggle=1; v31_midi_toggle[0][1][1]=1;
    v31_midi_toggle[0][1][0]=0;
    assert(switch_router_active_toggle_mask(0)&(1U<<1));
    v31_midi_toggle[0][1][1]=0;
    assert(!(switch_router_active_toggle_mask(0)&(1U<<1)));
}
''')
