#include "t90b.h"
#if T90B_HEAT_PRESETS
#include "heat_log.h"
#endif

#if T90B_FAULT_TEST
_Static_assert(!T90B_HEATER_ENABLED, "Fault test requires heater disabled");
#endif

#if T90B_BUZZER_TEST
_Static_assert(!T90B_HEATER_ENABLED && T90B_HEATER_OFF_TEST,
               "Buzzer test requires the heater output forced off");

typedef struct {
    uint16_t frequency_hz;
    uint16_t duration_ms;
} buzzer_note_t;

static const buzzer_note_t single_beep[] = {{2700U, 100U}};
static const buzzer_note_t double_beep[] = {{2700U, 100U}, {0U, 100U}, {2700U, 100U}};
/* Original platform jingle in F major, with offbeat accents. */
static const buzzer_note_t arcade[] = {
    {698, 210}, {0, 105}, {1047, 105}, {1175, 210}, {880, 105}, {932, 105},
    {1047, 315}, {0, 105}, {784, 105}, {880, 210}, {659, 105}, {698, 210},
    {587, 105}, {1175, 210}, {0, 105}, {1047, 105}, {932, 105}, {880, 210},
    {784, 210}, {659, 105}, {784, 105}, {1047, 210}, {0, 105}, {1047, 105},
    {932, 105}, {880, 105}, {1047, 210}, {1397, 525},
};

int main(void) {
    board_init();
    board_buzzer_init();

    const buzzer_note_t *notes = 0;
    unsigned count = 0U;
    unsigned index = 0U;
    unsigned selection = 0U;
    uint32_t note_start = 0U;
    bool sounding = false;
    for (;;) {
        btn_event_t a;
        btn_event_t b;
        board_poll_inputs(&a, &b, 0, 0, 0, 0);
        if (a == BTN_SHORT || b == BTN_SHORT) {
            selection = (a == BTN_SHORT ? 1U : 0U) + (b == BTN_SHORT ? 2U : 0U);
            switch (selection) {
            case 1U:
                notes = single_beep;
                count = sizeof(single_beep) / sizeof(single_beep[0]);
                break;
            case 2U:
                notes = double_beep;
                count = sizeof(double_beep) / sizeof(double_beep[0]);
                break;
            default:
                notes = arcade;
                count = sizeof(arcade) / sizeof(arcade[0]);
                break;
            }
            index = 0U;
            note_start = board_millis();
            sounding = true;
            board_buzzer_tone(notes[index].frequency_hz);
        }
        if (index < count) {
            const uint32_t elapsed = board_millis() - note_start;
            const uint32_t duration = notes[index].duration_ms * (selection == 3U ? 4U : 1U);
            if (elapsed >= duration) {
                index++;
                note_start = board_millis();
                sounding = index < count;
                board_buzzer_tone(sounding ? notes[index].frequency_hz : 0U);
            } else if (sounding && selection == 3U && elapsed + 70U >= duration) {
                board_buzzer_tone(0U);
                sounding = false;
            }
        }
        board_buzzer_test_render(selection);
        board_watchdog_reload();
        board_delay_ms(5U);
    }
}
#else
int main(void) {
    t90b_state_t ui;
    heater_ctrl_t heater;
    t90b_prefs_t prefs;
    const uint8_t *flash_prefs = (const uint8_t *)T90B_PREFS_PAGE;
    uint8_t factory_flag = 0U;

    board_init();
    heater_init(&heater);

    prefs_load_defaults(&prefs);
    if (prefs_validate_block(flash_prefs + 0x14U, 0x1CU)) {
        factory_flag = flash_prefs[0x14U + 5U];
    }

    ui_init(&ui, factory_flag, &prefs);
#if !T90B_FAULT_TEST
    board_buzzer_init();
    if ((ui.prefs.audio_flags & (AUDIO_GLOBAL | AUDIO_STARTUP)) == (AUDIO_GLOBAL | AUDIO_STARTUP)) {
        board_audio_play(AUDIO_STARTUP);
    }
#endif

    for (;;) {
        btn_event_t btn_a = BTN_NONE;
        btn_event_t btn_b = BTN_NONE;
        uint32_t faults = FAULT_NONE;
        int16_t tip_temp_dc = 250;
        uint16_t vin_mv = 20000U;
        bool motion = false;

        board_poll_inputs(&btn_a, &btn_b, &faults, &tip_temp_dc, &vin_mv, &motion);
        uint32_t now_ms = board_millis();
#if T90B_FAULT_TEST
        if (btn_a == BTN_SHORT && btn_b == BTN_NONE) {
            heater_rearm(&heater, faults, faults == FAULT_NONE, now_ms);
        }
        if (btn_b == BTN_SHORT && btn_a == BTN_NONE && heater.armed) {
            /* Simulate a 600 ms sampling gap while presenting a new ADC sample. */
            heater.last_sensor_ms = now_ms - 600U;
        }
        heater_record_sample(&heater, faults, now_ms);
        board_render_fault_test(faults, heater.trip_reason, heater.armed);
#else
        ui.faults = faults;
        ui.tip_temp_dc = tip_temp_dc;
        ui.vin_mv = vin_mv;
        ui.motion_detected = motion;
        const uint8_t previous_audio = ui.prefs.audio_flags;
#if T90B_HEAT_PRESETS
        const uint8_t prior_req = heater.duty_pct;
        const bool was_heating = heater.armed;
        const bool manual_capture = was_heating && btn_a == BTN_NONE && btn_b == BTN_LONG;
#endif
        audio_flag_t sound = heater_ui_step(&heater, &ui, now_ms, btn_a, btn_b);
#if T90B_HEAT_PRESETS
        heat_log_poll(&ui, &heater, now_ms, tip_temp_dc, prior_req, was_heating,
                      manual_capture, board_heat_log_adc());
#endif
        const uint8_t audio = ui.prefs.audio_flags;
        if ((previous_audio & audio) != previous_audio) {
            board_audio_play(0);
        }
        if (sound == 0 && (btn_a != BTN_NONE || btn_b != BTN_NONE)) {
            sound = AUDIO_KEYS;
        }
        if (sound != 0 && (audio & (AUDIO_GLOBAL | sound)) == (AUDIO_GLOBAL | sound)) {
            board_audio_play(sound);
        }
        board_render_ui(&ui);
#endif
        board_watchdog_reload();
#if T90B_HEAT_PRESETS
        board_meter_wait(ui.screen == UI_SCREEN_MAIN_HEAT, ui.vin_mv);
#else
        board_delay_ms(50U);
#endif
    }
}
#endif
