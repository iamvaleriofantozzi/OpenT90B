#include "heat_log.h"

#if T90B_HEAT_PRESETS
#define LOG_PAGE_SIZE 2048U
#define LOG_PAGES 4U
#define LOG_MAGIC 0x314C3954U /* T9L1 */
#define LOG_HEADER_SIZE 36U
#define LOG_MAX_SAMPLES 94U
#define LOG_RECORD_SIZE (LOG_HEADER_SIZE + LOG_MAX_SAMPLES * 10U + 8U)
#define LOG_PRE_MS 8000U
#define LOG_POST_MS 2000U
#define LOG_SAMPLE_MS 110U

enum { LOG_FAULT = 1, LOG_LIMIT_SPIKE, LOG_MANUAL, LOG_AFTER };

typedef struct {
    uint32_t ms;
    int16_t raw_dc, used_dc;
    uint8_t request;
} log_sample_t;

typedef struct {
    uint32_t ms;
    int16_t limit_dc;
    uint16_t preset;
    heat_log_adc_t adc;
    uint8_t kind, faults, error, prior_req;
} log_event_t;

/* The display's short HEAT TRACE buffer stays independent. */
static log_sample_t samples[LOG_MAX_SAMPLES];
static unsigned sample_next, sample_count;
static unsigned previous_faults;
static log_event_t followup;
static uint32_t record[LOG_RECORD_SIZE / 4U], deferred[LOG_RECORD_SIZE / 4U];
static uint32_t post[(LOG_HEADER_SIZE + 20U * 8U + 8U) / 4U];
static unsigned deferred_size, post_size;

static uint32_t *log_storage(void) {
#ifdef HOST_TEST
    return heat_log_test_storage();
#else
    extern uint32_t _heat_log_start[];
    return _heat_log_start;
#endif
}

#ifndef HOST_TEST
#define FLASH_REG(offset) (*(volatile uint32_t *)(0x40022000UL + (offset)))
#define FLASH_KEY FLASH_REG(0x04)
#define FLASH_STS FLASH_REG(0x0C)
#define FLASH_CTRL FLASH_REG(0x10)
#define FLASH_ADD FLASH_REG(0x14)
#define FLASH_BUSY 1U
#define FLASH_ERRORS 0x5CU
#define FLASH_CLEAR 0x7CU
#define FLASH_LOCK (1U << 7)
#define FLASH_START (1U << 6)
#define FLASH_ERASE (1U << 1)
#define FLASH_PROGRAM 1U

static bool flash_wait(void) {
    for (unsigned i = 0; i < 1000000U; ++i) {
        if ((FLASH_STS & FLASH_BUSY) == 0U) {
            return (FLASH_STS & FLASH_ERRORS) == 0U;
        }
    }
    return false;
}

static bool flash_unlock(void) {
    if (FLASH_STS & FLASH_BUSY) {
        return false;
    }
    if (FLASH_CTRL & FLASH_LOCK) {
        FLASH_KEY = 0x45670123U;
        FLASH_KEY = 0xCDEF89ABU;
    }
    return (FLASH_CTRL & FLASH_LOCK) == 0U;
}
#endif

static bool erased(const uint32_t *begin, const uint32_t *end) {
    while (begin < end) {
        if (*begin++ != UINT32_MAX) {
            return false;
        }
    }
    return true;
}

static bool erase_page(unsigned page) {
#ifdef HOST_TEST
    return heat_log_test_erase(page);
#else
    uint32_t *address = log_storage() + page * (LOG_PAGE_SIZE / 4U);
    FLASH_STS = FLASH_CLEAR;
    FLASH_CTRL = FLASH_ERASE;
    FLASH_ADD = (uintptr_t)address;
    FLASH_CTRL = FLASH_ERASE | FLASH_START;
    return flash_wait() && erased(address, address + LOG_PAGE_SIZE / 4U);
#endif
}

static bool program_word(uint32_t *address, uint32_t word) {
#ifdef HOST_TEST
    return heat_log_test_program(address, word);
#else
    FLASH_STS = FLASH_CLEAR;
    FLASH_CTRL = FLASH_PROGRAM;
    *(volatile uint32_t *)address = word;
    return flash_wait() && *(volatile uint32_t *)address == word;
#endif
}

static void put16(uint8_t *out, uint16_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static uint32_t log_crc(const uint8_t *data, unsigned size) {
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8U; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
        }
    }
    return ~crc;
}

static unsigned record_size(unsigned payload) {
    return LOG_HEADER_SIZE + ((payload + 3U) & ~3U) + 4U;
}

static bool append_record(uint32_t *data, unsigned size) {
    const unsigned words_per_page = LOG_PAGE_SIZE / 4U;
    unsigned latest_page = 0U;
    unsigned cursor[LOG_PAGES];
    uint32_t latest_sequence = 0U;
    bool found = false;
    uint32_t *storage = log_storage();

    for (unsigned page = 0; page < LOG_PAGES; ++page) {
        const uint32_t *base = storage + page * words_per_page;
        unsigned offset = 0;
        while (offset + LOG_HEADER_SIZE / 4U < words_per_page &&
               base[offset] == LOG_MAGIC) {
            const unsigned payload = base[offset + 2U] & 0xFFFFU;
            const unsigned size_words = record_size(payload) / 4U;
            if (size_words > words_per_page - offset || record_size(payload) > LOG_RECORD_SIZE) {
                break;
            }
            const uint8_t *bytes = (const uint8_t *)(base + offset);
            if (log_crc(bytes + 4U, LOG_HEADER_SIZE - 4U + payload) !=
                base[offset + size_words - 1U]) {
                break;
            }
            const uint32_t sequence = base[offset + 1U];
            if (!found || (int32_t)(sequence - latest_sequence) > 0) {
                found = true;
                latest_page = page;
                latest_sequence = sequence;
            }
            offset += size_words;
        }
        cursor[page] = erased(base + offset, base + words_per_page) ? offset : words_per_page;
    }

    const unsigned size_words = size / 4U;
    bool rotate = cursor[latest_page] + size_words > words_per_page;
    const unsigned page = rotate && found ? (latest_page + 1U) % LOG_PAGES : latest_page;
    uint32_t *base = storage + page * words_per_page;
    const bool need_erase = rotate && !erased(base, base + words_per_page);
    uint32_t *dest = base + (rotate ? 0U : cursor[page]);
    data[1] = latest_sequence + 1U;
    const unsigned payload = data[2] & 0xFFFFU;
    data[size_words - 1U] = log_crc(((uint8_t *)data) + 4U, LOG_HEADER_SIZE - 4U + payload);

#ifndef HOST_TEST
    if (!flash_unlock()) {
        return false;
    }
#endif
    bool ok = !need_erase || erase_page(page);
    for (unsigned i = 1U; ok && i < size_words; ++i) {
        if (data[i] != UINT32_MAX) {
            ok = program_word(dest + i, data[i]);
        }
    }
    /* The magic is the commit marker. Interrupted records remain invisible. */
    if (ok) {
        ok = program_word(dest, LOG_MAGIC);
    }
#ifndef HOST_TEST
    if ((FLASH_STS & FLASH_BUSY) == 0U) {
        FLASH_CTRL = FLASH_LOCK;
    }
#endif
    return ok;
}

static unsigned encode(uint32_t *data, unsigned capacity, log_event_t event, uint32_t now) {
    unsigned used = LOG_HEADER_SIZE;
    unsigned count = 0U;
    uint32_t previous_ms = 0U;
    int16_t previous_raw = 0, previous_used = 0;
    for (unsigned i = 0; i < sample_count; ++i) {
        const unsigned index = (sample_next + LOG_MAX_SAMPLES - sample_count + i) % LOG_MAX_SAMPLES;
        const log_sample_t *sample = &samples[index];
        const bool after = (int32_t)(sample->ms - event.ms) > 0;
        if (event.kind == LOG_AFTER ? !after || sample->ms - event.ms > LOG_POST_MS
                                   : after || now - sample->ms > LOG_PRE_MS) {
            continue;
        }
        if (used + 10U + 7U > capacity) {
            break;
        }
        uint8_t *out = (uint8_t *)data;
        if (count == 0U) {
            data[3] = sample->ms;
            out[used++] = 0U;
        } else {
            const uint32_t delta_ms = sample->ms - previous_ms;
            if (delta_ms < 255U) {
                out[used++] = (uint8_t)delta_ms;
            } else {
                out[used++] = 255U;
                put16(out + used, (uint16_t)delta_ms);
                used += 2U;
            }
        }
        const int32_t delta_dc = (int32_t)sample->raw_dc - previous_raw;
        if (count != 0U && delta_dc >= -127 && delta_dc <= 127) {
            out[used++] = (uint8_t)delta_dc;
        } else {
            out[used++] = 0x80U;
            put16(out + used, (uint16_t)sample->raw_dc);
            used += 2U;
        }
        if (sample->raw_dc == sample->used_dc) {
            out[used++] = sample->request;
        } else if (count != 0U && sample->used_dc == previous_used) {
            out[used++] = sample->request | 0x80U;
        } else {
            out[used++] = 0xFFU;
            out[used++] = sample->request;
            put16(out + used, (uint16_t)sample->used_dc);
            used += 2U;
        }
        previous_ms = sample->ms;
        previous_raw = sample->raw_dc;
        previous_used = sample->used_dc;
        ++count;
    }
    if (count == 0U) {
        return 0U;
    }
    data[2] = (used - LOG_HEADER_SIZE) | (count << 16) | ((uint32_t)event.kind << 24);
    data[4] = event.ms;
    put16(((uint8_t *)data) + 20U, event.preset);
    put16(((uint8_t *)data) + 22U, (uint16_t)event.limit_dc);
    put16(((uint8_t *)data) + 24U, event.adc.tip);
    put16(((uint8_t *)data) + 26U, event.adc.ntc);
    put16(((uint8_t *)data) + 28U, event.adc.vin);
    ((uint8_t *)data)[30] = event.faults | (uint8_t)(event.error << 6);
    ((uint8_t *)data)[31] = event.adc.adc_stage;
    data[8] = event.prior_req;
    const unsigned size = record_size(used - LOG_HEADER_SIZE);
    while (used < size - 4U) {
        ((uint8_t *)data)[used++] = 0xFFU;
    }
    return size;
}

void heat_log_poll(const t90b_state_t *ui, const heater_ctrl_t *heater,
                   uint32_t now_ms, int16_t raw_tip_dc, uint8_t prior_req,
                   bool was_heating, bool manual, heat_log_adc_t adc) {
    const unsigned faults = ui->faults & 0x3FU;
    const unsigned new_faults = faults & ~previous_faults;
    previous_faults = faults;
    const bool spike = heater->thermal_limit_pending;
    const bool event = new_faults != 0U || spike || manual;
    const unsigned last = (sample_next + LOG_MAX_SAMPLES - 1U) % LOG_MAX_SAMPLES;
    if (event || sample_count == 0U || now_ms - samples[last].ms >= LOG_SAMPLE_MS) {
        samples[sample_next] = (log_sample_t){now_ms, raw_tip_dc, ui->tip_temp_dc, heater->duty_pct};
        sample_next = (sample_next + 1U) % LOG_MAX_SAMPLES;
        if (sample_count < LOG_MAX_SAMPLES) {
            ++sample_count;
        }
    }

    const bool safe_to_write = heater->duty_pct == 0U && (!heater->armed || spike);
    if (followup.kind != 0U && now_ms - followup.ms >= LOG_POST_MS) {
        post_size = encode(post, sizeof(post), followup, now_ms);
        followup.kind = 0U;
    }
    if (safe_to_write && (event || deferred_size != 0U || post_size != 0U)) {
        board_set_heater_pwm(0U);
        board_watchdog_reload();
    }
    if (event) {
        const log_event_t trigger = {
            .ms = now_ms, .preset = ui->preset_c,
            .limit_dc = heater->thermal_limit_dc,
            .adc = adc, .kind = new_faults != 0U ? LOG_FAULT : (spike ? LOG_LIMIT_SPIKE : LOG_MANUAL),
            .faults = (uint8_t)faults, .error = (uint8_t)ui->heat_error, .prior_req = prior_req,
        };
        if (safe_to_write) {
            const unsigned size = encode(record, sizeof(record), trigger, now_ms);
            if (size != 0U && append_record(record, size)) {
                followup = trigger;
                followup.kind = LOG_AFTER;
            }
        } else if (manual && was_heating) {
            deferred_size = encode(deferred, sizeof(deferred), trigger, now_ms);
            followup = trigger;
            followup.kind = LOG_AFTER;
        }
    } else if (safe_to_write) {
        if (deferred_size != 0U && append_record(deferred, deferred_size)) {
            deferred_size = 0U;
        }
        if (post_size != 0U && append_record(post, post_size)) {
            post_size = 0U;
        }
    }
}
#endif
