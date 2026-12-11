#!/usr/bin/env python3
"""Export T90B heat-log records from FLASH.BIN as CSV."""

import argparse
import csv
from pathlib import Path
import struct
import sys
import zlib

FLASH_SIZE = 0x20000
LOG_START = 0x1D000
LOG_END = 0x1F000
PAGE_SIZE = 2048
HEADER_SIZE = 36
KINDS = {1: "fault", 2: "limit_spike", 3: "manual", 4: "after"}
FAULTS = ("NO_TIP", "ADC_SENSOR", "NTC", "VOL_LOW", "THERMAL", "PD")
ADC_STAGES = ("ok", "settle", "init", "vin", "ntc", "tip")
HEAT_ERRORS = ("", "overtemp", "no_rise")
COLUMNS = (
    "sequence", "kind", "trigger_ms", "ms_from_trigger", "set_c", "limit_c",
    "faults", "heat_error", "adc_stage", "adc_tip", "adc_ntc", "adc_vin",
    "req_before_trigger_pct", "raw_tip_c", "pid_tip_c", "req_pct",
)


def signed_time(now, start):
    return ((now - start + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def decode_samples(payload, count, start):
    offset = 0
    now = start
    raw_dc = used_dc = 0
    for _ in range(count):
        elapsed = payload[offset]
        offset += 1
        if elapsed == 255:
            elapsed, = struct.unpack_from("<H", payload, offset)
            offset += 2
        now = (now + elapsed) & 0xFFFFFFFF
        delta = payload[offset]
        offset += 1
        if delta == 0x80:
            raw_dc, = struct.unpack_from("<h", payload, offset)
            offset += 2
        else:
            raw_dc += delta if delta < 128 else delta - 256
        req = payload[offset]
        offset += 1
        if req == 255:
            req, used_dc = struct.unpack_from("<Bh", payload, offset)
            offset += 3
        elif req & 0x80:
            req &= 0x7F
        else:
            used_dc = raw_dc
        if req > 100:
            raise ValueError("PWM fuori intervallo")
        yield now, raw_dc, used_dc, req
    if offset != len(payload):
        raise ValueError("Dimensione payload incoerente")


def decode_records(image):
    if len(image) == FLASH_SIZE:
        image = image[LOG_START:LOG_END]
    if len(image) != LOG_END - LOG_START:
        raise ValueError("Serve un dump integrale da 128 KiB o la sezione log da 8 KiB")

    records = []
    for page_start in range(0, len(image), PAGE_SIZE):
        offset = page_start
        page_end = offset + PAGE_SIZE
        while offset + HEADER_SIZE + 4 <= page_end:
            if image[offset:offset + 4] != b"T9L1":
                break
            seq, length, count, kind, start, trigger, preset, limit_dc = struct.unpack_from(
                "<IHBBIIHh", image, offset + 4
            )
            payload_start = offset + HEADER_SIZE
            payload_end = payload_start + length
            crc_start = (payload_end + 3) & ~3
            if crc_start + 4 > page_end or kind not in KINDS or not 1 <= count <= 94:
                break
            expected, = struct.unpack_from("<I", image, crc_start)
            if zlib.crc32(image[offset + 4:payload_end]) != expected:
                break
            tip, ntc, vin, flags, adc_stage, prior = struct.unpack_from("<HHHBBB", image, offset + 24)
            names = "|".join(name for bit, name in enumerate(FAULTS) if flags & (1 << bit))
            error = flags >> 6
            common = (
                KINDS[kind], trigger, preset, f"{limit_dc / 10:.1f}", names,
                HEAT_ERRORS[error] if error < len(HEAT_ERRORS) else error,
                ADC_STAGES[adc_stage] if adc_stage < len(ADC_STAGES) else adc_stage,
                *("" if value == 0xFFFF else value for value in (tip, ntc, vin)), prior,
            )
            try:
                samples = list(decode_samples(image[payload_start:payload_end], count, start))
            except (IndexError, ValueError, struct.error):
                break
            records.append((seq, common, samples))
            offset = crc_start + 4
    if not records:
        return
    newest = records[0][0]
    for seq, _, _ in records:
        if signed_time(seq, newest) > 0:
            newest = seq
    for seq, common, samples in sorted(records, key=lambda record: signed_time(record[0], newest)):
        kind, trigger, *metadata = common
        for now, raw, used, req in samples:
            yield (
                seq, kind, trigger, signed_time(now, trigger), *metadata,
                f"{raw / 10:.1f}", f"{used / 10:.1f}", req,
            )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dump", type=Path, nargs="?", help="FLASH.BIN o sezione log da 8 KiB")
    args = parser.parse_args()
    dump = args.dump
    if dump is None:
        mounted = list(Path("/Volumes").glob("*/FLASH.BIN"))
        if len(mounted) != 1:
            parser.error("specifica il percorso di FLASH.BIN")
        dump, = mounted
    try:
        rows = list(decode_records(dump.read_bytes()))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    writer = csv.writer(sys.stdout)
    writer.writerow(COLUMNS)
    writer.writerows(rows)
    if not rows:
        print("Nessun record T90B valido nel dump.", file=sys.stderr)


if __name__ == "__main__":
    main()
