"""Host-side checks for boot, USB callbacks and performance LED ownership."""
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

FW = Path(__file__).resolve().parents[1] / 'firmware'
USB_LIB = 'Middlewares/ST/STM32_USB_Device_Library/'


def source(name):
    return (FW / name).read_text()


def function(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[brace:end]


def run_c(code):
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / 'test'
        build = subprocess.run(['cc', '-std=c99', '-x', 'c', '-', '-o', str(binary)],
                               input=code, text=True, capture_output=True)
        if build.returncode:
            raise AssertionError(build.stderr)
        result = subprocess.run([str(binary)], text=True, capture_output=True)
        if result.returncode:
            raise AssertionError(result.stderr or f'host test exited {result.returncode}')


class BootUsbLedRegressions(unittest.TestCase):
    def test_usb_starts_only_after_local_init_and_owns_pullup(self):
        boot = function(source('Core/Src/main.c'), 'int main(void)')
        self.assertLess(boot.index('charge_mode_run();'), boot.index('MX_USB_DEVICE_Init();'))
        self.assertLess(boot.index('tempoClock_init();'), boot.index('MX_USB_DEVICE_Init();'))
        self.assertNotIn('HAL_GPIO_WritePin(USB_ID_GPIO_Port', boot)
        conf = source('USB_DEVICE/Target/usbd_conf.c')
        self.assertIn('HAL_GPIO_WritePin(USB_ID_GPIO_Port, USB_ID_Pin,', conf)
        self.assertIn('state ? GPIO_PIN_SET : GPIO_PIN_RESET', conf)

    def test_usb_suspend_resume_preserves_pending_tx_and_has_no_ui_side_effects(self):
        conf = source('USB_DEVICE/Target/usbd_conf.c')
        callbacks = []
        for event in ('Suspend', 'Resume'):
            # The callback registration #if lies between the signature and body.
            signature = f'void HAL_PCD_{event}Callback(PCD_HandleTypeDef *hpcd)'
            callbacks.append(signature + function(conf, signature))
        run_c('''
#include <assert.h>
#include <stdint.h>
#define USBD_STATE_SUSPENDED 3
#define USBD_STATE_CONFIGURED 2
typedef struct { int dev_state, old; } USBD_HandleTypeDef;
typedef struct { void *pData; } PCD_HandleTypeDef;
static int pending = 1, ui_calls = 0;
void USBD_LL_Suspend(USBD_HandleTypeDef *d) { d->old = d->dev_state; d->dev_state = 3; }
void USBD_LL_Resume(USBD_HandleTypeDef *d) { d->dev_state = d->old; }
void USBD_MIDI_NotifyLinkDown(void) { pending = 0; }
void USBD_HID_NotifyLinkDown(void) {}
void setIsSuspended(int value) { assert(!value); }
void ssd1306_SetDisplayOn(int value) { ui_calls++; }
void update_leds_on_bank_change(void) { ui_calls++; }
''' + '\n'.join(callbacks) + '''
int main(void) {
    USBD_HandleTypeDef d = {USBD_STATE_CONFIGURED, 0};
    PCD_HandleTypeDef p = {&d};
    HAL_PCD_SuspendCallback(&p);
    assert(d.dev_state == USBD_STATE_SUSPENDED && pending);
    HAL_PCD_SuspendCallback(&p);
    HAL_PCD_ResumeCallback(&p);
    assert(d.dev_state == USBD_STATE_CONFIGURED && pending && !ui_calls);
}
''')

    def test_charge_boot_rejects_short_low_and_accepts_held_key(self):
        main = source('Core/Src/main.c')
        match = re.search(r'const uint8_t boot_charge_mode\s*=\s*(.*?);', main, re.S)
        expression = match.group(1)
        implementation = ''
        if 'boot_charge_requested()' in expression:
            signature = 'static uint8_t boot_charge_requested(void)'
            implementation = signature + function(main, signature)
        run_c('''
#include <assert.h>
#include <stdint.h>
#define SW_5_GPIO_Port 0
#define SW_5_Pin 10
#define GPIO_PIN_RESET 0
static unsigned elapsed, pattern;
void HAL_Delay(unsigned ms) { elapsed += ms; assert(elapsed <= 100); }
int HAL_GPIO_ReadPin(int p, int n) {
    assert(p == SW_5_GPIO_Port && n == SW_5_Pin);
    if (pattern == 0) return elapsed >= 5;  /* startup glitch */
    if (pattern == 1) return 0;             /* genuinely held */
    if (pattern == 2) return 1;             /* idle */
    return elapsed == 32;                   /* a break inside the hold */
}
''' + implementation + '\nstatic int requested(void) { return ' + expression + '; }' + '''
int main(void) {
    for (pattern = 0; pattern < 4; pattern++) {
        elapsed = 0;
        assert(requested() == (pattern == 1));
    }
}
''')

    def test_usb_bus_reset_deinitializes_midi_endpoints(self):
        core = source(USB_LIB + 'Core/Src/usbd_core.c')
        midi = source(USB_LIB + 'Class/MIDI/Src/usbd_midi.c')
        reset = function(core, 'USBD_StatusTypeDef USBD_LL_Reset(')
        init = function(midi, 'static uint8_t USBD_MIDI_Init(')
        deinit = function(midi, 'static uint8_t USBD_MIDI_DeInit (')
        self.assertRegex(reset, r'if \(pdev->pClassData\)\s*\{\s*pdev->pClass->DeInit')
        self.assertIn('pdev->pClassData = midi_tx_queue;', init)
        self.assertIn('pdev->pClassData = NULL;', deinit)
        self.assertIn('USBD_MIDI_NotifyLinkDown();', deinit)
        for endpoint in ('IN', 'OUT'):
            self.assertIn(f'USBD_LL_CloseEP(pdev,MIDI_{endpoint}_EP);', deinit)

    def test_led_latches_without_changing_midi_tag_semantics(self):
        router = source('Core/Src/switch_router.c')
        self.assertIn('toggle ? (*toggle_state ? 0U : 127U) : 127U', router)
        decoder = source('Core/Src/v31_gesture.c').replace('#include "v31_gesture.h"', '')
        signatures = ('static inline uint8_t get_sw_toggle_state(sw_t *sw)',
                      'static inline void toggle_sw_state(sw_t *sw)',
                      'void sw_scan(void)',
                      'static uint8_t pop_switch_edge(switch_edge_t *event)',
                      'static uint32_t v31_hold_time_ms(uint8_t hold_time)',
                      'void handle_switches(void)')
        body = '\n'.join(s + function(router, s) for s in signatures)
        queue = router.split('#define SWITCH_DEBOUNCE_SAMPLES', 1)[1].split('// Flag to indicate', 1)[0]
        run_c(source('Core/Inc/v31_gesture.h') + decoder + '''
#include <assert.h>
#include <stdint.h>
#define V3_SWITCHES_PER_PROFILE 2
''' + '#define SWITCH_DEBOUNCE_SAMPLES' + queue + '''
typedef struct { uint16_t IDR; } GPIO_TypeDef;
typedef struct {
    GPIO_TypeDef *sw_gpio_port;
    uint16_t sw_gpio_pin;
    uint8_t switch_toggle_state;
} sw_t;
typedef struct { uint8_t hold_mode, hold_time; } v3_key_setting_t;
static const struct profile { v3_key_setting_t key[2]; } p = {{{0, 2}, {1, 0}}};
const struct profile *v3_settings_profile(int i) { return &p; }
static int settings_mode, is_app_suspended, switch_current_page, sends, edits, a, b;
static int f_sys_config_complete = 1;
static uint32_t tick, v31_seen_settings_revision;
static GPIO_TypeDef gpio = {3};
static sw_t a_sw_obj[] = {{&gpio, 1, 0}, {&gpio, 2, 0}};
static v31_gesture_t v31_gestures[2];
static uint8_t led[2];
uint32_t HAL_GetTick(void) { return tick; }
uint32_t v31_settings_revision(void) { return 0; }
uint32_t __get_PRIMASK(void) { return 0; }
void __enable_irq(void) {}
void __disable_irq(void) {}
void switch_router_sync_inputs(void) { assert(0); }
void handle_settings_press(int i) { edits++; }
void handle_delayed_cmds(void) {}
void handle_v31_gesture_action(int i, v31_gesture_action_t action) {
    if (action) sends++;
    a += (action == V31_GESTURE_ACTION_A);
    b += (action == V31_GESTURE_ACTION_B);
}
void set_led(int i, int state) { led[i] = !!state; }
''' + body + '''
static void sample(unsigned n) {
    for (; n; n--) { tick++; sw_scan(); }
}
static void edge(int i, int is_released) {
    const uint16_t bit = 1U << i;
    if (is_released) gpio.IDR |= bit; else gpio.IDR &= ~bit;
    sample(SWITCH_DEBOUNCE_SAMPLES);
    handle_switches();
}
int main(void) {
    gpio.IDR = 2; sample(7); gpio.IDR = 3; sample(1);
    handle_switches(); assert(!sends && !led[0]);
    edge(0, 0); edge(0, 1);
    assert(led[0] && !led[1] && sends == 1);
    edge(1, 0); assert(led[1] && sends == 1);
    edge(0, 0); edge(0, 1);
    assert(!led[0] && led[1] && sends == 2);
    sample(500); handle_switches();
    assert(a == 2 && b == 1);
    edge(1, 1); assert(sends == 3);
    settings_mode = 1;
    edge(0, 0); edge(0, 1);
    assert(!led[0] && led[1] && sends == 3 && edits == 1);
}
''')

    def test_expression_discharge_does_not_write_shared_port_odr(self):
        exp = source('Core/Src/expression.c')
        self.assertNotRegex(exp, r'GPIO[AB]->ODR\s*[&|]?=')
        self.assertNotRegex(exp, r'\b(?:set_led|set_all_leds|toggle_sw_state)\s*\(')
        self.assertIn('display_performance_expression(', exp)


if __name__ == '__main__':
    unittest.main()
