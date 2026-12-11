#include "t90b.h"

#if T90B_HEAT_PROBE
#define HEATER_DUTY_LIMIT_PCT T90B_HEAT_PROBE_MAX_DUTY
#define HEAT_PROBE_CUTOFF_C 100
#define HEAT_PROBE_TARGET_C 100
#else
#define HEATER_DUTY_LIMIT_PCT 20U
#endif

#if T90B_HEAT_TOGGLE_TEST
/* PID gains use thousandths of a PWM percentage point. */
#define PID_SCALE          1000
#define PID_KP             2000
#define PID_KI_PER_SEC      500
#define PID_KD_SECONDS      100
#define PID_D_FILTER_MS     750
#define PID_LIMIT          ((int32_t)HEATER_DUTY_LIMIT_PCT * PID_SCALE)
#define PID_I_DIVISOR      (10000 / PID_KI_PER_SEC)
#define PID_INTEGRAL_LIMIT (25 * PID_SCALE * PID_I_DIVISOR)
/* Forecast 1.5 s at up to 2 C/s, extending to 3 s at 5 C/s. */
#define PID_LOOKAHEAD_MIN_MS 1500
#define PID_LOOKAHEAD_MAX_MS 3000
#define PID_SLOW_RATE_DC     20 /* Forecast ramp start, dc/s. */
#define PID_FAST_RATE_DC     50 /* Full forecast horizon, dc/s. */
#define PID_RATE_FILTER_MS   300
/* Thermocouple + sampling delay: the reading trails the real tip by this much. */
#define PID_SENSOR_DELAY_MS   300
/* Rate feedback: output reduction per dc/s of tip rise rate. */
#define PID_BRAKE_PER_DC_RATE 500
/* Only integrate inside this error band; outside, windup poisons arrival. */
#define PID_I_BAND_DC 80
#define PID_TAPER_PER_C      30
#define PID_FINE_BAND_DC   20
#define PID_BOOST_KP       30000
#define THERMAL_TRIP_MARGIN_DC 100
#define RISE_CHECK_MS      12000U
#define RISE_MIN_DC        20
#define RISE_CHECK_DUTY    60U
#define PID_HOLD_BIAS      (4 * PID_SCALE)
#if T90B_HEAT_PRESETS
#define PID_MAINTAIN_ENTER_DC 150
#define PID_MAINTAIN_FULL_DC 50
#define PID_RECOVERY_DC 200
#define PID_MAINTAIN_INCREASE_PER_MS 15
#define PID_MAINTAIN_KP 1500
#define PID_MAINTAIN_PCT_PER_C 3
#define PID_MAINTAIN_HEADROOM (6 * PID_SCALE)
#define PID_MAINTAIN_RATE_GAIN 200
#define PID_MAINTAIN_RATE_LIMIT (3 * PID_SCALE)
#define PID_MAINTAIN_FAST_RISE_DC 25
#define PID_MAINTAIN_FAST_BRAKE 300
#define PID_MAINTAIN_SHED_DC 20
#define PID_COAST_PCT_PER_C 8
#define PID_COAST_GUARD_DC 15 /* Degrees left where the forecast forces a coast. */
#define THERMAL_LIMIT_JUMP_DC 80
#endif
/* A tip cannot physically move more than a few degrees per sample window;
 * reject lone conversion spikes (PWM/ADC noise) instead of tripping on them. */
#define SENSOR_SPIKE_DC 120
#define SENSOR_SPIKE_CONFIRM_DC 60
#define SENSOR_SPIKE_MAX_REJECTS 3
#define SENSOR_FILTER_RESET 0xFFU

static int32_t pid_request(heater_ctrl_t *ctrl, int32_t error_dc,
                           int16_t actual_dc, int32_t hold_bias, uint32_t now_ms) {
    int32_t proportional = error_dc * (PID_KP / 10);
    if (error_dc > PID_FINE_BAND_DC) {
        proportional += (error_dc - PID_FINE_BAND_DC) * (PID_BOOST_KP / 10);
    }
    if (!ctrl->pid_started) {
        ctrl->pid_started = true;
        ctrl->pid_sample_ms = now_ms;
        ctrl->pid_previous_dc = actual_dc;
        ctrl->pid_integral = 0;
        ctrl->pid_derivative = 0;
        ctrl->pid_rise_rate_dc = 0;
#if T90B_HEAT_PRESETS
        ctrl->pid_previous_request = 0;
        ctrl->pid_target_dc = (int32_t)actual_dc + error_dc;
        ctrl->pid_maintaining = false;
        ctrl->pid_recovery_pending = false;
#endif
    }
    const uint32_t elapsed_ms = now_ms - ctrl->pid_sample_ms;
    const bool new_sample = elapsed_ms > 0U && elapsed_ms <= T90B_SENSOR_TIMEOUT_MS;
    if (new_sample) {
        const int32_t dt = (int32_t)elapsed_ms;
        int32_t change_dc = (int32_t)actual_dc - ctrl->pid_previous_dc;
        if (change_dc > 5120) {
            change_dc = 5120;
        } else if (change_dc < -5120) {
            change_dc = -5120;
        }
        int32_t derivative = (PID_D_FILTER_MS * ctrl->pid_derivative -
                              (PID_KD_SECONDS * (PID_SCALE / 10)) * change_dc) /
                             (PID_D_FILTER_MS + dt);
        if (derivative > PID_LIMIT) {
            derivative = PID_LIMIT;
        } else if (derivative < -PID_LIMIT) {
            derivative = -PID_LIMIT;
        }
        ctrl->pid_derivative = derivative;
        /* Lightly filtered true rise rate (dc/s) for the approach forecast.
         * The spike filter upstream keeps outliers out of this estimate. */
        int32_t raw_rate = change_dc * 1000 / dt;
        if (raw_rate > 150) {
            raw_rate = 150;
        } else if (raw_rate < -150) {
            raw_rate = -150;
        }
        ctrl->pid_rise_rate_dc = (int16_t)(ctrl->pid_rise_rate_dc +
            (raw_rate - ctrl->pid_rise_rate_dc) * dt /
            (PID_RATE_FILTER_MS + dt));
        ctrl->pid_sample_ms = now_ms;
        ctrl->pid_previous_dc = actual_dc;
    }

    /* The derivative is negative while heating. Allow the stored heat to coast. */
#if T90B_HEAT_PRESETS
    const int32_t rise = ctrl->pid_derivative < 0 ? -ctrl->pid_derivative : 0;
#endif
    const int32_t rate_dc = ctrl->pid_rise_rate_dc;
    int32_t lookahead_ms = PID_LOOKAHEAD_MIN_MS;
    if (rate_dc >= PID_FAST_RATE_DC) {
        lookahead_ms = PID_LOOKAHEAD_MAX_MS;
    } else if (rate_dc > PID_SLOW_RATE_DC) {
        lookahead_ms += (rate_dc - PID_SLOW_RATE_DC) *
                        (PID_LOOKAHEAD_MAX_MS - PID_LOOKAHEAD_MIN_MS) /
                        (PID_FAST_RATE_DC - PID_SLOW_RATE_DC);
    }
    /* dc the tip will gain before the controller can even see the move. */
    const int32_t projected_rise =
        rate_dc * (lookahead_ms + PID_SENSOR_DELAY_MS) / 1000; /* dc */
    const int32_t headroom = (error_dc - projected_rise) * (PID_SCALE / 10);
    int32_t ceiling = 0;
    if (error_dc > 0) {
        ceiling = hold_bias + headroom * PID_TAPER_PER_C;
        if (ceiling < 0) {
            ceiling = 0;
        } else if (ceiling > PID_LIMIT) {
            ceiling = PID_LIMIT;
        }
    }

    int32_t damping = ctrl->pid_derivative;
#if T90B_HEAT_PRESETS
    bool guard_coast = false;
    const int32_t target_dc = (int32_t)actual_dc + error_dc;
    if (target_dc != ctrl->pid_target_dc) {
        ctrl->pid_target_dc = target_dc;
        ctrl->pid_maintaining = false;
        ctrl->pid_recovery_pending = false;
        ctrl->pid_integral = 0;
    }
    if (error_dc <= PID_MAINTAIN_ENTER_DC) {
        ctrl->pid_maintaining = true;
    }
    if (new_sample) {
        const bool sample_accepted = ctrl->sensor_rejects == 0U ||
                                     ctrl->sensor_rejects == SENSOR_FILTER_RESET;
        const bool below_recovery = sample_accepted && error_dc >= PID_RECOVERY_DC;
        if (below_recovery && ctrl->pid_recovery_pending) {
            ctrl->pid_maintaining = false;
        }
        ctrl->pid_recovery_pending = ctrl->pid_maintaining && below_recovery;
    }
    if (!ctrl->pid_maintaining) {
        if (error_dc - projected_rise <= PID_COAST_GUARD_DC) {
            /* Fast arrival still far from the preset: the forecast crosses
             * the guard zone. Cut, coast on stored heat, and resume at hold
             * power once the rate settles. */
            ceiling = 0;
            ctrl->pid_previous_request = hold_bias;
            guard_coast = true;
        } /* else: the taper ceiling above still applies. */
    } else {
        /* Blend toward the fine gains between 15 and 5 C below target. */
        const int32_t blend_width = PID_MAINTAIN_ENTER_DC - PID_MAINTAIN_FULL_DC;
        int32_t approach_weight = error_dc - PID_MAINTAIN_FULL_DC;
        if (approach_weight < 0) {
            approach_weight = 0;
        } else if (approach_weight > blend_width) {
            approach_weight = blend_width;
        }
        const int32_t fine_proportional = error_dc * (PID_MAINTAIN_KP / 10);
        proportional = fine_proportional +
            (proportional - fine_proportional) * approach_weight / blend_width;
        const int32_t coast_slope = PID_COAST_PCT_PER_C * (PID_SCALE / 10);
        const int32_t fine_slope = PID_MAINTAIN_PCT_PER_C * (PID_SCALE / 10);
        const int32_t slope = fine_slope +
            (coast_slope - fine_slope) * approach_weight / blend_width;
        const int32_t fine_weight = blend_width - approach_weight;
        const int32_t approach_brake = rate_dc > 0 ? rate_dc * PID_BRAKE_PER_DC_RATE : 0;
        const int32_t fine_brake = rate_dc > PID_MAINTAIN_FAST_RISE_DC
            ? (rate_dc - PID_MAINTAIN_FAST_RISE_DC) * PID_MAINTAIN_FAST_BRAKE : 0;
        int32_t coast_limit = hold_bias + error_dc * slope +
            (PID_MAINTAIN_HEADROOM * fine_weight -
             approach_brake * approach_weight - fine_brake * fine_weight) / blend_width;
        if (error_dc < -PID_MAINTAIN_SHED_DC) {
            coast_limit += (error_dc + PID_MAINTAIN_SHED_DC) * (coast_slope - fine_slope);
        }
        if (coast_limit < 0) {
            coast_limit = 0;
        } else if (coast_limit > PID_LIMIT) {
            coast_limit = PID_LIMIT;
        }
        ceiling = coast_limit;
        /* Around the target, use the same bounded rate feedback in both
         * directions. Keep stronger braking during the initial approach. */
        int32_t fine_damping = -rate_dc * PID_MAINTAIN_RATE_GAIN;
        if (fine_damping > PID_MAINTAIN_RATE_LIMIT) {
            fine_damping = PID_MAINTAIN_RATE_LIMIT;
        } else if (fine_damping < -PID_MAINTAIN_RATE_LIMIT) {
            fine_damping = -PID_MAINTAIN_RATE_LIMIT;
        }
        damping = (fine_damping * fine_weight - rise * approach_weight) / blend_width;
        const int32_t ramp_limit = ctrl->pid_previous_request +
            (new_sample
                 ? (int32_t)elapsed_ms * PID_MAINTAIN_INCREASE_PER_MS
                 : 0);
        if (ceiling > ramp_limit) {
            ceiling = ramp_limit;
        }
    }
#endif

    const int32_t pd = proportional + damping + hold_bias;
    if (new_sample) {
        int32_t integral = ctrl->pid_integral;
        if (error_dc > -PID_I_BAND_DC && error_dc < PID_I_BAND_DC) {
            /* Bidirectional integral trimmed to the near-target band: it
             * learns the true holding duty of this tip, above or below the
             * built-in estimate. */
            int32_t integral_step = error_dc * (int32_t)elapsed_ms;
#if T90B_HEAT_PRESETS
            if (ctrl->pid_maintaining) {
                integral_step /= 2;
            }
#endif
            integral += integral_step;
            if (integral > PID_INTEGRAL_LIMIT) {
                integral = PID_INTEGRAL_LIMIT;
            } else if (integral < -PID_INTEGRAL_LIMIT) {
                integral = -PID_INTEGRAL_LIMIT;
            }
        }
        const int32_t integral_request = pd + integral / PID_I_DIVISOR;
        bool block_negative_windup = false;
#if T90B_HEAT_PRESETS
        block_negative_windup = ctrl->pid_maintaining &&
            integral < ctrl->pid_integral && (ceiling == 0 || integral_request < 0);
#endif
        if (!block_negative_windup &&
            (integral <= ctrl->pid_integral || integral_request <= ceiling)) {
            ctrl->pid_integral = integral;
        }
    }
    const int32_t request = pd + ctrl->pid_integral / PID_I_DIVISOR;
    const int32_t limited_request = request > ceiling ? ceiling : request;
#if T90B_HEAT_PRESETS
    /* Guard coasts already primed the ramp: keep that resume point. */
    if (!guard_coast) {
        ctrl->pid_previous_request = limited_request > 0 ? limited_request : 0;
    }
#endif
    return limited_request / PID_SCALE;
}
#endif

void heater_init(heater_ctrl_t *ctrl) {
    if (!ctrl) {
        return;
    }
    ctrl->armed = false;
    ctrl->target_sound_pending = false;
    ctrl->tripped = false;
    ctrl->last_sensor_ms = 0U;
    ctrl->trip_reason = FAULT_NONE;
    ctrl->duty_pct = 0U;
#if T90B_HEAT_TOGGLE_TEST
    ctrl->pid_started = false;
    ctrl->sensor_rejects = SENSOR_FILTER_RESET;
#endif
#if T90B_HEAT_PRESETS
    ctrl->cooldown_low_dc = 0;
    ctrl->thermal_limit_pending = false;
#endif
    board_set_heater_pwm(0U);
}

void heater_trip(heater_ctrl_t *ctrl, uint32_t reason) {
    if (!ctrl) {
        return;
    }
    ctrl->armed = false;
    ctrl->tripped = true;
    ctrl->trip_reason |= reason;
    ctrl->duty_pct = 0U;
#if T90B_HEAT_TOGGLE_TEST
    ctrl->pid_started = false;
#endif
    board_set_heater_pwm(0U);
}

bool heater_rearm(heater_ctrl_t *ctrl, uint32_t faults, bool sensor_valid, uint32_t now_ms) {
    if (!ctrl) {
        return false;
    }
    if (faults != FAULT_NONE || !sensor_valid) {
        return false;
    }
    ctrl->tripped = false;
    ctrl->trip_reason = FAULT_NONE;
    ctrl->armed = true;
#if T90B_HEAT_TOGGLE_TEST
    ctrl->checking_rise = false;
    ctrl->sensor_rejects = SENSOR_FILTER_RESET;
#if T90B_HEAT_PRESETS
    ctrl->thermal_limit_pending = false;
#endif
#elif T90B_HEAT_PROBE
    ctrl->armed_since_ms = now_ms;
#endif
    ctrl->last_sensor_ms = now_ms;
    return true;
}

/* Check the previous sample before accepting a replacement after a stall. */
void heater_record_sample(heater_ctrl_t *ctrl, uint32_t faults, uint32_t now_ms) {
    if (faults != FAULT_NONE) {
        heater_trip(ctrl, faults);
        return;
    }
    if (ctrl->armed && now_ms - ctrl->last_sensor_ms > T90B_SENSOR_TIMEOUT_MS) {
        heater_trip(ctrl, FAULT_SENSOR);
        return;
    }
    ctrl->last_sensor_ms = now_ms;
}

uint8_t heater_step(heater_ctrl_t *ctrl, bool heat_requested, int16_t target_c,
                    int16_t actual_dc, uint32_t faults, uint32_t now_ms) {
    if (!ctrl) {
        return 0U;
    }
    if (faults != FAULT_NONE) {
        heater_trip(ctrl, faults);
        return 0U;
    }
    if (ctrl->armed && now_ms - ctrl->last_sensor_ms > T90B_SENSOR_TIMEOUT_MS) {
        heater_trip(ctrl, FAULT_SENSOR);
        return 0U;
    }
    if (ctrl->tripped || !ctrl->armed || !heat_requested) {
        ctrl->duty_pct = 0U;
#if T90B_HEAT_TOGGLE_TEST
        ctrl->pid_started = false;
#endif
        board_set_heater_pwm(0U);
        return 0U;
    }
    const int32_t error_dc = (int32_t)target_c * 10 - actual_dc;
#if T90B_HEAT_TOGGLE_TEST
    /* Scale the 100 C holding estimate with heat loss to a nominal 25 C room. */
    const int32_t hold_bias = PID_HOLD_BIAS * (target_c - 25) / 75;
    int32_t requested_pct = pid_request(ctrl, error_dc, actual_dc, hold_bias, now_ms);
#if T90B_HEAT_PRESETS
    if (ctrl->thermal_limit_pending) {
        requested_pct = 0;
    }
#endif
#else
    const int32_t requested_pct = (error_dc / 10) * 2;
#endif
    if (requested_pct <= 0) {
        ctrl->duty_pct = 0U;
    } else if (requested_pct > (int32_t)HEATER_DUTY_LIMIT_PCT) {
        ctrl->duty_pct = HEATER_DUTY_LIMIT_PCT;
    } else {
        ctrl->duty_pct = (uint8_t)requested_pct;
    }
#if !T90B_HEATER_ENABLED
    ctrl->duty_pct = 0U;
#endif
    board_set_heater_pwm(ctrl->duty_pct);
    return ctrl->duty_pct;
}


#if T90B_HEAT_TOGGLE_TEST
/* Reject lone conversion spikes (PWM/ADC noise) before control and trip logic.
 * A sample far from the last accepted one is held back; the next sample either
 * confirms a real shift (accepted with it) or the held reading stands. Samples
 * that stay inconsistent for several consecutive reads trip a sensor fault. */
static void sensor_filter_step(heater_ctrl_t *ctrl, t90b_state_t *ui) {
    if (ui->faults != FAULT_NONE) {
        ctrl->sensor_rejects = SENSOR_FILTER_RESET;
        return;
    }
    if (ctrl->sensor_rejects == SENSOR_FILTER_RESET) {
        ctrl->sensor_rejects = 0U;
        ctrl->sensor_last_dc = ui->tip_temp_dc;
        return;
    }
    int32_t delta = (int32_t)ui->tip_temp_dc - ctrl->sensor_last_dc;
    if (delta < 0) {
        delta = -delta;
    }
    if (delta <= SENSOR_SPIKE_DC) {
        ctrl->sensor_rejects = 0U;
        ctrl->sensor_last_dc = ui->tip_temp_dc;
        return;
    }
    if (ctrl->sensor_rejects == 0U) {
        ctrl->sensor_rejects = 1U;
        ctrl->sensor_reject_dc = ui->tip_temp_dc;
        ui->tip_temp_dc = ctrl->sensor_last_dc; /* Hold the last valid reading. */
        return;
    }
    int32_t follow = (int32_t)ui->tip_temp_dc - ctrl->sensor_reject_dc;
    if (follow < 0) {
        follow = -follow;
    }
    if (follow <= SENSOR_SPIKE_CONFIRM_DC) {
        /* Confirmed: accept the real temperature shift. */
        ctrl->sensor_rejects = 0U;
        ctrl->sensor_last_dc = ui->tip_temp_dc;
        return;
    }
    if (ctrl->sensor_rejects + 1U >= SENSOR_SPIKE_MAX_REJECTS) {
        ui->faults |= FAULT_SENSOR;
        heater_trip(ctrl, FAULT_SENSOR);
        return;
    }
    ++ctrl->sensor_rejects;
    ui->tip_temp_dc = ctrl->sensor_last_dc;
}

static void record_heat_trace(t90b_state_t *ui, uint32_t now_ms, int16_t tip_dc, uint8_t prior_duty) {
    ui->heat_trace[ui->heat_trace_next] = (heat_trace_sample_t){now_ms, tip_dc, prior_duty};
    ui->heat_trace_next = (uint8_t)((ui->heat_trace_next + 1U) % HEAT_TRACE_COUNT);
    if (ui->heat_trace_count < HEAT_TRACE_COUNT) {
        ++ui->heat_trace_count;
    }
}
#endif

audio_flag_t heater_ui_step(heater_ctrl_t *ctrl, t90b_state_t *ui, uint32_t now_ms,
                    btn_event_t btn_a, btn_event_t btn_b) {
#if T90B_HEAT_PRESETS
    const int16_t target_c = (int16_t)ui->preset_c;
#elif T90B_HEAT_PROBE
    const int16_t target_c = HEAT_PROBE_TARGET_C;
#endif
    const ui_screen_t previous_screen = ui->screen;
    const bool was_armed = ctrl->armed;
    const bool start_requested = ui->screen == UI_SCREEN_STANDBY &&
                                 btn_a == BTN_SHORT && btn_b == BTN_NONE;
#if T90B_HEAT_TOGGLE_TEST
    heat_error_t heat_error = HEAT_ERR_NONE;
    int16_t heat_error_reference_dc = 0;
#if T90B_HEAT_PRESETS
    const int16_t raw_tip_dc = ui->tip_temp_dc;
    const int16_t prior_tip_dc = ctrl->sensor_rejects == SENSOR_FILTER_RESET
        ? raw_tip_dc : ctrl->sensor_last_dc;
#endif
    sensor_filter_step(ctrl, ui);
    /* Check the response to the previous command before issuing the next one. */
    if (ctrl->armed && ctrl->duty_pct >= RISE_CHECK_DUTY && ui->faults == FAULT_NONE) {
        if (!ctrl->checking_rise || ui->tip_temp_dc >= ctrl->rise_start_dc + RISE_MIN_DC) {
            ctrl->checking_rise = true;
            ctrl->rise_start_dc = ui->tip_temp_dc;
            ctrl->rise_start_ms = now_ms;
        } else if (now_ms - ctrl->rise_start_ms >= RISE_CHECK_MS) {
            heat_error = HEAT_ERR_NO_RISE;
            heat_error_reference_dc = ctrl->rise_start_dc;
        }
    } else {
        ctrl->checking_rise = false;
    }
    int32_t trip_dc = target_c * 10 + THERMAL_TRIP_MARGIN_DC;
#if T90B_HEAT_PRESETS
    if (next_heat_preset(ui->preset_c) == 0U) {
        ui->faults |= FAULT_SENSOR;
    }
    if (start_requested) {
        ctrl->cooldown_low_dc = ui->tip_temp_dc;
    }
    if (ctrl->cooldown_low_dc > target_c * 10) {
        /* Track cooling after starting with heat left over from a higher preset. */
        if (ui->tip_temp_dc < ctrl->cooldown_low_dc) {
            ctrl->cooldown_low_dc = ui->tip_temp_dc;
        }
        if (ctrl->cooldown_low_dc > target_c * 10) {
            trip_dc = ctrl->cooldown_low_dc + THERMAL_TRIP_MARGIN_DC;
            const int32_t max_trip_dc = T90B_PRESET_MAX_C * 10 + THERMAL_TRIP_MARGIN_DC;
            if (trip_dc > max_trip_dc) {
                trip_dc = max_trip_dc;
            }
        }
    }
    /* A sudden jump across the limit during maintenance cuts output until
     * the next sample. The PID sees the last credible temperature. */
    ctrl->thermal_limit_dc = (int16_t)trip_dc;
    const bool confirming_limit = ctrl->thermal_limit_pending;
    ctrl->thermal_limit_pending = false;
    if (ctrl->armed && ui->faults == FAULT_NONE && raw_tip_dc >= trip_dc) {
        if (ctrl->pid_maintaining && !confirming_limit && prior_tip_dc < trip_dc &&
            (int32_t)raw_tip_dc - prior_tip_dc >= THERMAL_LIMIT_JUMP_DC) {
            ctrl->thermal_limit_pending = true;
            ctrl->sensor_last_dc = prior_tip_dc;
            ctrl->sensor_rejects = 0U;
            ui->tip_temp_dc = prior_tip_dc;
        } else {
            ui->tip_temp_dc = raw_tip_dc;
        }
    } else if (confirming_limit && ctrl->sensor_rejects != 0U) {
        ui->faults |= FAULT_SENSOR;
    }
    const int16_t trace_tip_dc = ctrl->thermal_limit_pending ? raw_tip_dc : ui->tip_temp_dc;
#else
    const int16_t trace_tip_dc = ui->tip_temp_dc;
#endif
    if (ui->tip_temp_dc >= trip_dc && (ctrl->armed || start_requested)) {
        heat_error = HEAT_ERR_OVERTEMP;
        heat_error_reference_dc = (int16_t)trip_dc;
    }
    if (start_requested && !(ctrl->trip_reason & FAULT_THERMAL)) {
        ui->heat_trace_next = 0U;
        ui->heat_trace_count = 0U;
        ui->heat_trace_page = 0U;
    }
    if (!(ctrl->trip_reason & FAULT_THERMAL) &&
        (heat_error != HEAT_ERR_NONE || (ctrl->armed && ui->faults == FAULT_NONE))) {
        record_heat_trace(ui, now_ms, trace_tip_dc, ctrl->duty_pct);
    }
    if (heat_error != HEAT_ERR_NONE) {
        if (!(ctrl->trip_reason & FAULT_THERMAL)) {
            ui->heat_trip_ms = now_ms;
            ui->heat_after_pending = true;
            ui->heat_error = heat_error;
            ui->heat_error_tip_dc = ui->tip_temp_dc;
            ui->heat_error_reference_dc = heat_error_reference_dc;
            ui->heat_error_target_c = target_c;
        }
        ui->faults |= FAULT_THERMAL;
    }
    if (ctrl->trip_reason & FAULT_THERMAL) {
        if (ui->heat_after_pending && ui->faults == FAULT_NONE) {
            record_heat_trace(ui, now_ms, ui->tip_temp_dc, ctrl->duty_pct);
            ui->heat_after_pending = false;
        }
        if (btn_b == BTN_SHORT && btn_a == BTN_NONE) {
            ui->heat_trace_page = (uint8_t)((ui->heat_trace_page + 1U) %
                                          (ui->heat_trace_count + 1U));
        }
        if (btn_a == BTN_SHORT && btn_b == BTN_NONE &&
            ui->tip_temp_dc < target_c * 10 && ui->faults == FAULT_NONE) {
            ctrl->trip_reason &= ~FAULT_THERMAL;
            ui->heat_error = HEAT_ERR_NONE;
            btn_a = BTN_NONE; /* Acknowledge. A separate press starts heating. */
        } else {
            ui->faults |= FAULT_THERMAL;
        }
    }
#endif
    heater_record_sample(ctrl, ui->faults, now_ms);
    if (was_armed && !ctrl->armed && ui->faults == FAULT_NONE) {
        ui->faults = FAULT_SENSOR;
    }

#if T90B_HEAT_TOGGLE_TEST
    if (ctrl->armed && btn_a == BTN_SHORT && btn_b == BTN_NONE) {
        ctrl->armed = false;
        ui->screen = UI_SCREEN_STANDBY;
        btn_a = BTN_NONE;
    }
#endif
    ui_step(ui, now_ms, btn_a, btn_b);
    if (start_requested && ui->screen == UI_SCREEN_MAIN_HEAT) {
        heater_rearm(ctrl, ui->faults, ui->faults == FAULT_NONE, now_ms);
    }
#if T90B_HEAT_PROBE && !T90B_HEAT_TOGGLE_TEST
    if (ctrl->armed && (now_ms - ctrl->armed_since_ms >= T90B_HEAT_PROBE_DURATION_MS ||
                        ui->tip_temp_dc >= HEAT_PROBE_CUTOFF_C * 10)) {
        ctrl->armed = false;
        ui->screen = UI_SCREEN_STANDBY;
    }
#endif
    const bool heat_requested = ui->screen == UI_SCREEN_MAIN_HEAT ||
                                ui->screen == UI_SCREEN_SETPOINT ||
                                (!T90B_HEAT_PRESETS && ui->screen == UI_SCREEN_SLEEP);
    if (!heat_requested) {
        ctrl->armed = false;
    }
#if !T90B_HEAT_PROBE
    const int16_t target_c = (int16_t)(ui->screen == UI_SCREEN_SLEEP
                                      ? ui->prefs.sleep_temp_c
                                      : ui->prefs.setpoint_c);
#endif
    ui->heater_duty_pct = heater_step(ctrl, heat_requested, target_c,
                                      ui->tip_temp_dc, ui->faults, now_ms);

    const bool active_heat = T90B_HEATER_ENABLED && ctrl->armed &&
                             ui->faults == FAULT_NONE &&
                             (ui->screen == UI_SCREEN_MAIN_HEAT ||
                              ui->screen == UI_SCREEN_SETPOINT);
    if (!active_heat) {
        ctrl->target_sound_pending = false;
    } else if (start_requested && ui->screen == UI_SCREEN_MAIN_HEAT) {
        ctrl->target_sound_pending = ui->tip_temp_dc < target_c * 10;
    }
    if (ctrl->target_sound_pending && ui->tip_temp_dc >= target_c * 10) {
        ctrl->target_sound_pending = false;
        return AUDIO_TARGET;
    }
    if (previous_screen != UI_SCREEN_SLEEP && ui->screen == UI_SCREEN_SLEEP) {
        return AUDIO_SLEEP;
    }
    return 0;
}
