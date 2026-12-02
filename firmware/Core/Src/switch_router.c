/*
 * switch_router.c
 *
 *  Created on: 8 Jul 2021
 *      Author: D Harvie
 */
#include "main.h"
#include "switch_router.h"
#include "midi_defines.h"
#include "midi_cmds.h"
#include "flash_midi_settings.h"
#include "display.h"
#include "usbd_hid_custom.h"
#include "tempo_clock.h"
#include "v31_gesture.h"

void update_leds_on_bank_change(void);
static void v31_cancel_gestures(uint8_t suppress_held);

/*
 * Creating some constant arrays for the switches that can be scanned and handled
 * in a loop to simplify code and reduce duplication;
 */
typedef struct {
	GPIO_TypeDef *sw_gpio_port;
	uint16_t sw_gpio_pin;

	GPIO_TypeDef *led_gpio_port;
	uint16_t led_gpio_pin;
	uint8_t switch_toggle_state; // Each bit will be a flag for pages 0-7

} sw_t;

typedef struct {
	uint32_t systick_timout;
	uint8_t *pRomCmd;
} delayed_cmd_t;

#define SWITCH_DEBOUNCE_SAMPLES 8U
#define SWITCH_QUEUE_SIZE 32U
typedef struct {
	uint32_t tick;
	uint8_t key, down;
} switch_edge_t;
static switch_edge_t switch_queue[SWITCH_QUEUE_SIZE];
static volatile uint8_t switch_head, switch_tail, switch_overflow;
static volatile uint8_t switch_stable[V3_SWITCHES_PER_PROFILE];
static uint8_t switch_samples[V3_SWITCHES_PER_PROFILE];
// Flag to indicate if USB is suspended. If so, we shouldn't update LEDs or read switches in the main loop
// because the main loop might keep running even if USB is suspended (if low_power_enable is 0)
static volatile uint8_t is_app_suspended = 0;
static uint8_t settings_mode = 0;
static uint8_t settings_row = 0;
/* MIDI CC state belongs to the configured action, not to the physical LED. */
static uint8_t v31_midi_toggle[V3_PROFILE_COUNT][V3_SWITCHES_PER_PROFILE][2];
static v31_gesture_t v31_gestures[V3_SWITCHES_PER_PROFILE];
static uint32_t v31_seen_settings_revision;


extern uint8_t f_sys_config_complete;

/* Compatibility name retained while the display/settings code is migrated.
 * In v3 it is a CUS profile index only: 0 = CUS-1, 1 = CUS-2. */
uint8_t switch_current_page = 0;
sw_t a_sw_obj[] = {
		/* V3 layout: 1 2 3 4 5 / 6 7 8 9 0.
		 * Factory labels: 1 2 3 4/CHG / A B C D/SET. */
		{ SW_1_GPIO_Port, SW_1_Pin, LED_1_GPIO_Port, LED_1_Pin, 0 },
		{ SW_2_GPIO_Port, SW_2_Pin, LED_2_GPIO_Port, LED_2_Pin, 0 },
		{ SW_3_GPIO_Port, SW_3_Pin, LED_3_GPIO_Port, LED_3_Pin, 0 },
		{ SW_4_GPIO_Port, SW_4_Pin, LED_4_GPIO_Port, LED_4_Pin, 0 },
		{ SW_5_GPIO_Port, SW_5_Pin, LED_5_GPIO_Port, LED_5_Pin, 0 },
		{ SW_A_GPIO_Port, SW_A_Pin, LED_A_GPIO_Port, LED_A_Pin, 0 },
		{ SW_B_GPIO_Port, SW_B_Pin, LED_B_GPIO_Port, LED_B_Pin, 0 },
		{ SW_C_GPIO_Port, SW_C_Pin, LED_C_GPIO_Port, LED_C_Pin, 0 },
		{ SW_D_GPIO_Port, SW_D_Pin, LED_D_GPIO_Port, LED_D_Pin, 0 },
		{ SW_E_GPIO_Port, SW_E_Pin, LED_E_GPIO_Port, LED_E_Pin, 0 }
};

#define MAX_DELAYED_CMDS (32)

delayed_cmd_t delayed_cmds[MAX_DELAYED_CMDS];


/*
 * This scans the switch ports each ms for changes in the systick interrupt context.
 * We can't use port interrupts, as some of the pins are on non-interrupt pins.
 *
 * Switch changes are then handled in the main loop.
 */
void sw_scan(void){
	if (!f_sys_config_complete) return;
	const uint32_t now = HAL_GetTick();
	for (uint8_t i = 0U; i < V3_SWITCHES_PER_PROFILE; ++i) {
		const uint8_t down = !(a_sw_obj[i].sw_gpio_port->IDR & a_sw_obj[i].sw_gpio_pin);
		if (down == switch_stable[i]) { switch_samples[i] = 0U; continue; }
		if (++switch_samples[i] < SWITCH_DEBOUNCE_SAMPLES) continue;
		switch_samples[i] = 0U;
		switch_stable[i] = down;
		const uint8_t next = (switch_head + 1U) % SWITCH_QUEUE_SIZE;
		if (next == switch_tail) { switch_overflow = 1U; continue; }
		switch_queue[switch_head] = (switch_edge_t){ now, i, down };
		switch_head = next;
	}
}

static uint8_t pop_switch_edge(switch_edge_t *event)
{
	const uint32_t primask = __get_PRIMASK();
	__disable_irq();
	uint8_t result = 0U;
	if (switch_overflow) {
		switch_tail = switch_head;
		switch_overflow = 0U;
		result = 2U;
	} else if (switch_tail != switch_head) {
		*event = switch_queue[switch_tail];
		switch_tail = (switch_tail + 1U) % SWITCH_QUEUE_SIZE;
		result = 1U;
	}
	if (!primask) __enable_irq();
	return result;
}

static inline uint8_t get_sw_toggle_state(sw_t *sw){
	return sw->switch_toggle_state & (1 << switch_current_page);
}

static inline void toggle_sw_state(sw_t *sw){
	sw->switch_toggle_state ^= (1 << switch_current_page);
}


static uint8_t key_press_count[256] = {0};
static uint8_t mod_press_count[8] = {0};

static void update_keyboard_state(uint8_t mod_byte, uint8_t key_code, uint8_t is_pressed) {
    // Modifiers
    for(int i=0; i<8; i++) {
        if((mod_byte >> i) & 1) {
            if(is_pressed) {
                if(mod_press_count[i] < 255) mod_press_count[i]++;
            } else {
                if(mod_press_count[i] > 0) mod_press_count[i]--;
            }
        }
    }
    
    // Key Code
    if(key_code != 0) {
       if(is_pressed) {
            if(key_press_count[key_code] < 255) key_press_count[key_code]++;
       } else {
            if(key_press_count[key_code] > 0) key_press_count[key_code]--;
       }
    }
    
    // Build Report
    uint8_t report[8] = {0};
    
    // Mod Byte
    for(int i=0; i<8; i++) {
        if(mod_press_count[i] > 0) report[0] |= (1<<i);
    }
    
    // Keys (max 6)
    int k = 0;
    for(int i=0; i<256 && k < 6; i++) {
        if(key_press_count[i] > 0) {
            report[2+k] = i;
            k++;
        }
    }
    
    HID_SendReport_FS(report, 8);
}

void sw_led_init(void){
	// Init all delayed cmds to off
	for(int i=0; i<MAX_DELAYED_CMDS; i++){
		delayed_cmds[i].systick_timout = UINT32_MAX;
	}

	// Init all the LEDs based on current page (0) and settings
	update_leds_on_bank_change();
}


/*
 * Functions for the command duration, i.e. delay until switching a cmd/note/pb off.
 */
int get_available_delayed_cmd_slot(void){
	for(int i=0; i<MAX_DELAYED_CMDS; i++){
		if(delayed_cmds[i].systick_timout == UINT32_MAX){
			return i;
		}
	}

	return -1;
}

void handle_delayed_cmds(void){
	for(int i=0; i<MAX_DELAYED_CMDS; i++){
		if(delayed_cmds[i].systick_timout < HAL_GetTick()){
			uint8_t* pRom = delayed_cmds[i].pRomCmd;
			switch(*pRom & 0xF0){
			case CMD_PB_NIBBLE:
				midiCmd_send_pb_command_from_rom(pRom, MIDI_CONTROL_OFF);
			case CMD_NOTE_NIBBLE:
				midiCmd_send_note_command_from_rom(pRom, MIDI_CONTROL_OFF);
				break;
			case CMD_KEY_NIBBLE:
				update_keyboard_state(pRom[1], pRom[2], 0); // Release
				break;
			default:
				break;
			}
			delayed_cmds[i].systick_timout = UINT32_MAX;
		}
	}
}

// Sets the cmd point to switch off and the delay timeout into the delayed cmds table
void set_cmd_duration_delay(uint8_t *pRom){
	int slot = get_available_delayed_cmd_slot();
	if(slot >= 0){
		delayed_cmds[slot].pRomCmd = pRom;
		delayed_cmds[slot].systick_timout = HAL_GetTick() + midiCmd_get_delay(pRom);
	}
}

void handle_cmd_sw_down(uint8_t *pRom, uint8_t toggleState){
	/*
	 * Assume success by default since this was the behavior before adding this status.
	 */
	int8_t status = 0;

	switch(*pRom & 0xF0){
	case CMD_PC_NIBBLE:
		status = midiCmd_send_pc_command_from_rom(pRom);
		break;
	case CMD_CC_NIBBLE:
		if(midiCmd_get_cmd_toggle(pRom)){
			status = midiCmd_send_cc_command_from_rom(pRom, toggleState);
		} else {
			// Not toggling, so set command and either set a duration or not
			status = midiCmd_send_cc_command_from_rom(pRom, MIDI_CONTROL_ON);
		}
		break;
	case CMD_PB_NIBBLE:
		if(midiCmd_get_cmd_toggle(pRom)){
			status = midiCmd_send_pb_command_from_rom(pRom, toggleState);
		} else {
			// Not toggling, so set command and either set a duration or not
			status = midiCmd_send_pb_command_from_rom(pRom, MIDI_CONTROL_ON);
			if(midiCmd_get_delay(pRom) != 0){
				set_cmd_duration_delay(pRom);
			}
		}
		break;
	case CMD_NOTE_NIBBLE:
		if(midiCmd_get_cmd_toggle(pRom)){
			status = midiCmd_send_note_command_from_rom(pRom, toggleState);
		} else {
			// Not toggling, so set command and either set a duration or not
			status = midiCmd_send_note_command_from_rom(pRom, MIDI_CONTROL_ON);
			if(midiCmd_get_delay(pRom) != 0){
				set_cmd_duration_delay(pRom);
			}
		}
		break;
	case CMD_KEY_NIBBLE:
    {
        // Key Mode Logic
        // Mode is stored in the lower nibble of Byte 0
        uint8_t key_mode = pRom[0] & 0x0F;
        uint32_t delay_val = midiCmd_get_delay(pRom);

		if(midiCmd_get_cmd_toggle(pRom)){
			// Toggle Logic (Valid for Normal Mode 0 only mostly?)
			update_keyboard_state(pRom[1], pRom[2], toggleState);
		} else {
            // Momentary / Manual Logic based on Mode
            if (key_mode == 1) { // Down Only
                if (delay_val > 0) HAL_Delay(delay_val); // Blocking Pre-Delay
                update_keyboard_state(pRom[1], pRom[2], 1); // Press
            } 
            else if (key_mode == 2) { // Up Only
                if (delay_val > 0) HAL_Delay(delay_val); // Blocking Pre-Delay
                update_keyboard_state(pRom[1], pRom[2], 0); // Release
            }
            else { // Mode 0: Normal Momentary (Pulse)
                // Immediate Press
			    update_keyboard_state(pRom[1], pRom[2], 1); 
                // Auto Release after Duration
			    if(delay_val != 0){
				    set_cmd_duration_delay(pRom);
			    }
            }
		}
    }
		break;
	case CMD_START_NIBBLE:
		status = midiCmd_send_start_command();
		break;
	case CMD_STOP_NIBBLE:
		status = midiCmd_send_stop_command();
		break;
	case CMD_TAP_TEMPO_NIBBLE:
		tempoClock_tap();
		break;
	default:
		break;
	}

	if (status == ERROR_BUFFERS_FULL) {
		Error("Buffers full");
 	}
}

void handle_cmd_sw_up(uint8_t *pRom, uint8_t toggleState){
	/*
	 * Assume success by default since this was the behavior before adding this status.
	 */
	int8_t status = 0;

	switch(*pRom & 0xF0){
	case CMD_PC_NIBBLE:
		break;
	case CMD_CC_NIBBLE:
		if(!midiCmd_get_cmd_toggle(pRom)){
			status = midiCmd_send_cc_command_from_rom(pRom, MIDI_CONTROL_OFF);
		}
		break;
	case CMD_PB_NIBBLE:
		if(!midiCmd_get_cmd_toggle(pRom)) {
			if(midiCmd_get_delay(pRom) == 0) {
				// No cmd duration delay, so immediately release
				status = midiCmd_send_pb_command_from_rom(pRom, MIDI_CONTROL_OFF);
			}
		}
		break;
	case CMD_NOTE_NIBBLE:
		if(!midiCmd_get_cmd_toggle(pRom)) {
			if(midiCmd_get_delay(pRom) == 0) {
				// No cmd duration delay, so immediately release
				status = midiCmd_send_note_command_from_rom(pRom, MIDI_CONTROL_OFF);
			}
		}
		break;
	case CMD_KEY_NIBBLE:
		if(!midiCmd_get_cmd_toggle(pRom)) {
			if(midiCmd_get_delay(pRom) == 0) {
				// No cmd duration delay, so immediately release
				update_keyboard_state(pRom[1], pRom[2], 0); // Release
			}
		}
		break;
	case CMD_START_NIBBLE:
		break;
	case CMD_STOP_NIBBLE:
		break;
	case CMD_TAP_TEMPO_NIBBLE:
		break;
	default:
		break;
	}

	if (status == ERROR_BUFFERS_FULL) {
		Error("Buffers full");
 	}
}

void set_led(uint8_t sw_no, uint8_t state){
	GPIO_PinState pinState = (state) ? GPIO_PIN_RESET : GPIO_PIN_SET;
	HAL_GPIO_WritePin(a_sw_obj[sw_no].led_gpio_port, a_sw_obj[sw_no].led_gpio_pin, pinState);

}

void update_leds_on_bank_change(void){
	for(int i=0; i<V3_SWITCHES_PER_PROFILE; i++)
		set_led(i, get_sw_toggle_state(&a_sw_obj[i]));
}

void switch_router_sync_inputs(void)
{
	/* Boot-selection switches may still be held when scanning is enabled.  Use
	 * the current levels as the baseline so boot gestures do not emit MIDI. */
	const uint32_t primask = __get_PRIMASK();
	__disable_irq();
	switch_head = switch_tail = switch_overflow = 0U;
	for (uint8_t i = 0U; i < V3_SWITCHES_PER_PROFILE; ++i) {
		switch_stable[i] = !(a_sw_obj[i].sw_gpio_port->IDR & a_sw_obj[i].sw_gpio_pin);
		switch_samples[i] = 0U;
	}
	v31_cancel_gestures(1U);
	v31_seen_settings_revision = v31_settings_revision();
	if (!primask) __enable_irq();
}

static uint32_t v31_hold_time_ms(uint8_t hold_time)
{
	return hold_time == 0U ? 500U : hold_time == 1U ? 1000U : 2000U;
}

static void v31_cancel_gestures(uint8_t suppress_held)
{
	for (uint8_t sw = 0U; sw < V3_SWITCHES_PER_PROFILE; sw++) {
		uint8_t held = suppress_held &&
			(HAL_GPIO_ReadPin(a_sw_obj[sw].sw_gpio_port, a_sw_obj[sw].sw_gpio_pin) == GPIO_PIN_RESET);
		v31_gesture_reset(&v31_gestures[sw], held);
	}
}

uint16_t switch_router_active_toggle_mask(uint8_t profile)
{
	if (profile >= V3_PROFILE_COUNT) return 0U;
	const v3_profile_settings_t *settings = v3_settings_profile(profile);
	uint16_t mask = 0U;
	for (uint8_t i = 0U; i < V3_SWITCHES_PER_PROFILE; ++i) {
		const v3_key_setting_t *key = &settings->key[i];
		if ((key->mode == V3_KEY_CC && key->toggle && v31_midi_toggle[profile][i][0]) ||
		    (key->hold_mode == V31_HOLD_CC && key->hold_toggle && v31_midi_toggle[profile][i][1]))
			mask |= (uint16_t)(1U << i);
	}
	return mask;
}

static void handle_v31_action(uint8_t sw, uint8_t action)
{
	const v3_key_setting_t *key = &v3_settings_profile(switch_current_page)->key[sw];
	uint8_t mode = action == 0U ? key->mode :
		(key->hold_mode == V31_HOLD_CC ? V3_KEY_CC : V3_KEY_PC);
	uint16_t number = action == 0U ? key->number : key->hold_number;
	uint8_t toggle = action == 0U ? key->toggle : key->hold_toggle;
	uint8_t channel = action == 0U ? key->channel : key->hold_channel;
	uint8_t *toggle_state = &v31_midi_toggle[switch_current_page][sw][action];
	uint8_t display_value = 0U;
	int8_t status = 0;

	if (mode == V3_KEY_CC) {
		display_value = toggle ? (*toggle_state ? 0U : 127U) : 127U;
		status = midiCmd_send_cc(channel, number, display_value);
		if (status != ERROR_BUFFERS_FULL && toggle) *toggle_state ^= 1U;
	} else if (mode == V3_KEY_PC) {
		status = midiCmd_send_pc(channel, number);
	} else if (action == 0U && mode == V3_KEY_MIDI_CLOCK) {
		tempoClock_tap();
		number = tempoClock_bpm();
		display_value = tempoClock_is_running();
	}

	display_performance_key(sw == V3_SW_0 ? 0U : sw + 1U, mode, number,
			display_value);
	/* A full queue drops this event and deliberately leaves its CC toggle state
	 * unchanged, so the next successful message is not inverted. */
}

static void handle_v31_gesture_action(uint8_t sw, v31_gesture_action_t action)
{
	if (action == V31_GESTURE_ACTION_A) handle_v31_action(sw, 0U);
	else if (action == V31_GESTURE_ACTION_B) handle_v31_action(sw, 1U);
}

static void handle_settings_press(uint8_t sw)
{
	if (sw == V3_SW_2) { switch_current_page = 0; settings_row = 0; }
	else if (sw == V3_SW_3) { switch_current_page = 1; settings_row = 0; }
	else if (sw == V3_SW_5 && settings_row > 0) settings_row--;
	else if (sw == V3_SW_0 && settings_row < 31) settings_row++;
	else if (sw == V3_SW_7) v3_settings_change(switch_current_page, settings_row, -1);
	else if (sw == V3_SW_8) v3_settings_change(switch_current_page, settings_row, 1);
	display_show_settings(switch_current_page, settings_row);
}

void switch_router_set_settings_mode(uint8_t enabled)
{
	if (settings_mode != enabled) switch_router_sync_inputs();
	settings_mode = enabled;
	settings_row = 0;
	if (enabled) display_show_settings(switch_current_page, settings_row);
}

uint8_t switch_router_is_settings_mode(void)
{
	return settings_mode;
}

void handle_switches(void){
	if(is_app_suspended) return;
	uint32_t revision = v31_settings_revision();
	if (revision != v31_seen_settings_revision) switch_router_sync_inputs();

	switch_edge_t edge = {0};
	for (uint8_t n = 0U; n < SWITCH_QUEUE_SIZE; ++n) {
		const uint8_t result = pop_switch_edge(&edge);
		if (!result) break;
		if (result == 2U) {
			switch_router_sync_inputs();
			break;
		}
		const uint8_t i = edge.key;
		if (!edge.down) {
			if (!settings_mode) {
				const v3_key_setting_t *key = &v3_settings_profile(switch_current_page)->key[i];
				handle_v31_gesture_action(i, v31_gesture_release(&v31_gestures[i],
						edge.tick, revision, v31_hold_time_ms(key->hold_time)));
			}
			continue;
		}
		if (settings_mode) { handle_settings_press(i); continue; }

		/* This LED is local feedback for a physical press.  It is intentionally
		 * independent from A/B MIDI toggle state and expression activity. */
		toggle_sw_state(&a_sw_obj[i]);
		set_led(i, get_sw_toggle_state(&a_sw_obj[i]));
		const v3_key_setting_t *key = &v3_settings_profile(switch_current_page)->key[i];
		handle_v31_gesture_action(i, v31_gesture_press(&v31_gestures[i],
				edge.tick, revision, key->hold_mode != 0U));
	}
	if (!settings_mode) {
		for (uint8_t i = 0U; i < V3_SWITCHES_PER_PROFILE; i++) {
			/* Read time before the debounced state: a release already queued by
			 * SysTick owns its timestamp and must take precedence over polling. */
			const uint32_t now = HAL_GetTick();
			if (!switch_stable[i]) continue;
			const v3_key_setting_t *key = &v3_settings_profile(switch_current_page)->key[i];
			handle_v31_gesture_action(i, v31_gesture_poll(&v31_gestures[i],
					now, revision, v31_hold_time_ms(key->hold_time)));
		}
	}
	handle_delayed_cmds();
}


void set_all_leds(uint8_t state){
	for(int i=0; i<V3_SWITCHES_PER_PROFILE; i++){
		set_led(i, state);
	}
}

void setIsSuspended(uint8_t suspended){
	is_app_suspended = suspended;
	if(suspended){
		set_all_leds(0);
	}
}

uint8_t switch_router_is_suspended(void)
{
	return is_app_suspended;
}
