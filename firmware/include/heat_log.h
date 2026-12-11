#ifndef T90B_HEAT_LOG_H
#define T90B_HEAT_LOG_H

#include "t90b.h"

typedef struct {
    uint16_t tip, ntc, vin; /* UINT16_MAX means conversion unavailable. */
    uint8_t adc_stage;
} heat_log_adc_t;

enum {
    HEAT_ADC_OK, HEAT_ADC_SETTLE, HEAT_ADC_INIT, HEAT_ADC_VIN, HEAT_ADC_NTC,
    HEAT_ADC_TIP
};

heat_log_adc_t board_heat_log_adc(void);
void heat_log_poll(const t90b_state_t *ui, const heater_ctrl_t *heater,
                   uint32_t now_ms, int16_t raw_tip_dc, uint8_t prior_req,
                   bool was_heating, bool manual, heat_log_adc_t adc);

#ifdef HOST_TEST
uint32_t *heat_log_test_storage(void);
bool heat_log_test_erase(unsigned page);
bool heat_log_test_program(uint32_t *address, uint32_t word);
#endif

#endif
