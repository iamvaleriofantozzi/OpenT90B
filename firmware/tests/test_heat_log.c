#include "heat_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define PAGE_WORDS 512U
#define PAGES 4U
#define MAGIC 0x314C3954U

static uint32_t storage[PAGE_WORDS * PAGES];
static unsigned erasures, failed_commit;

uint32_t *heat_log_test_storage(void) { return storage; }
void board_watchdog_reload(void) {}
void board_set_heater_pwm(uint8_t duty) { assert(duty == 0U); }

bool heat_log_test_erase(unsigned page) {
    assert(page < PAGES);
    memset(storage + page * PAGE_WORDS, 0xFF, PAGE_WORDS * sizeof(uint32_t));
    ++erasures;
    return true;
}

bool heat_log_test_program(uint32_t *address, uint32_t word) {
    assert(address >= storage && address < storage + PAGE_WORDS * PAGES);
    assert(*address == UINT32_MAX);
    if (failed_commit && word == MAGIC) {
        --failed_commit;
        return false;
    }
    *address = word;
    return true;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    memset(storage, 0xFF, sizeof(storage));
    t90b_state_t ui = {.preset_c = 300, .tip_temp_dc = 3000};
    heater_ctrl_t heater = {.thermal_limit_dc = 3100, .armed = true, .duty_pct = 14};
    heat_log_adc_t adc = {2800, 1900, 2400, HEAT_ADC_OK};
    for (uint32_t ms = 100U; ms < 8500U; ms += 127U) {
        heat_log_poll(&ui, &heater, ms, 3000, 14U, true, false, adc);
    }
    assert(storage[0] == UINT32_MAX);

    /* A one-sample ADC error persists immediately, before the next reading. */
    ui.faults = FAULT_SENSOR;
    ui.tip_temp_dc = 0;
    heater.armed = false;
    heater.duty_pct = 0U;
    adc.tip = UINT16_MAX;
    adc.adc_stage = HEAT_ADC_TIP;
    heat_log_poll(&ui, &heater, 8500U, 0, 14U, true, false, adc);
    assert(storage[0] == MAGIC);

    ui.faults = FAULT_NONE;
    ui.tip_temp_dc = 2998;
    for (uint32_t ms = 8634U; ms <= 10600U; ms += 127U) {
        heat_log_poll(&ui, &heater, ms, 2998, 0U, false, false, adc);
    }

    /* A limit outlier keeps its raw conversion and the actual PID input. */
    heater.armed = true;
    heater.thermal_limit_pending = true;
    heat_log_poll(&ui, &heater, 10730U, 3124, 12U, true, false, adc);
    heater.thermal_limit_pending = false;
    heater.duty_pct = 12U;
    heat_log_poll(&ui, &heater, 10864U, 2998, 0U, true, true, adc);

    /* A torn write has no commit marker. The following fault rotates pages. */
    heater.armed = false;
    heater.duty_pct = 0U;
    ui.faults = FAULT_NTC;
    failed_commit = 1U;
    heat_log_poll(&ui, &heater, 11200U, 0, 12U, true, false, adc);
    assert(failed_commit == 0U);
    ui.faults = FAULT_NONE;
    heat_log_poll(&ui, &heater, 11327U, 2998, 0U, false, false, adc);
    ui.faults = FAULT_SENSOR | FAULT_NTC | FAULT_PD;
    heat_log_poll(&ui, &heater, 11454U, 0, 0U, false, false, adc);
    assert(storage[PAGE_WORDS] == MAGIC);

    FILE *dump = fopen(argv[1], "wb");
    assert(dump && fwrite(storage, sizeof(storage), 1U, dump) == 1U);
    assert(fclose(dump) == 0);

    /* Repeated faults fill and wrap the physical journal. */
    for (uint32_t ms = 12000U; ms < 60000U; ms += 127U) {
        ui.faults = ui.faults ? FAULT_NONE : FAULT_VOL_LOW;
        heat_log_poll(&ui, &heater, ms, 3000, 0U, false, false, adc);
    }
    assert(erasures > 0U);
    dump = fopen(argv[2], "wb");
    assert(dump && fwrite(storage, sizeof(storage), 1U, dump) == 1U);
    assert(fclose(dump) == 0);
    return 0;
}
