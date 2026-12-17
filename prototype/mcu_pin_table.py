#!/usr/bin/env python3
"""All 100 pins of the prototype's STM32G474VET6 (LQFP-100), as the table
in docs/mcu-design-guide.md section 3.

    pin number, name, type    ST's open pin data (prototype/lib, the XML CubeMX reads)
    function                  prototype/stm32_pins.py ASSIGN
    AF number                 ST's GPIO data (prototype/lib), as build.py --check reads it
    ADC channel               board.h's channel lists, found on the pin in ST's data
    net                       the prototype schematic's label (gen_sheet_mcu_stm32.py)
    firmware                  FW below: board.h names and their use in app_main.c,
                              inj_hw.c, can.c, clock.c, usb.c

Run:
    .venv/Scripts/python.exe prototype/mcu_pin_table.py           # print the table
    .venv/Scripts/python.exe prototype/mcu_pin_table.py --check   # the guide's copy is current
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from stm32_pins import ASSIGN, XML  # noqa: E402

GPIO_XML = os.path.join(HERE, "lib", "GPIO-STM32G47x_gpio_v1_0_Modes.xml")
BOARD = open(os.path.join(ROOT, "firmware", "stm32", "board.h"), encoding="utf-8").read()
GUIDE = os.path.join(ROOT, "docs", "mcu-design-guide.md")
BEGIN = "<!-- pin table: prototype/mcu_pin_table.py -->"
END = "<!-- end of pin table -->"

# the schematic's net where it is not the signal's own name (gen_sheet_mcu_stm32.RENAME)
NET = {"SWDIO": "JTAG_TMS", "SWCLK": "JTAG_TCK"}

# signal -> (direction, how the firmware uses it). "adc" marks an analog pin:
# its ADC and channel come from board.h and ST's data, not from this table.
FW = {
    "V_BAT_1R_SNS": ("analog in", "adc", "`AN_VBAT` -> `io.v_bat` = V / `G_VBAT` (10/130)"),
    "V_BAT_2R_SNS": ("analog in", "adc", "`AN_VBAT2`: sampled, not used (decisions log 55)"),
    "ISNS_INJ_A":   ("analog in", "adc", "`inj_hw.c`: continuous, watchdogs AWD1/AWD2, bank A"),
    "ISNS_INJ_B":   ("analog in", "adc", "`inj_hw.c`: continuous, watchdogs AWD1/AWD2, bank B"),
    "ISNS_MU":      ("analog in", "adc", "injected, TIM20 TRGO mid on-time -> `io.i_mu` (1 A/V)"),
    "ISNS_EGR":     ("analog in", "adc", "`AN_I_EGR` -> `io.i_egr` (2.5 A/V)"),
    "BOOST_P":      ("analog in", "adc", "`AN_BOOST` -> `io.v_boost` = V / 0.5"),
    "BOOST_T":      ("analog in", "adc", "`AN_BOOST_T` -> `io.v_bts` = V / `G_RATIO`"),
    "COOLANT_T":    ("analog in", "adc", "`AN_CLT` -> `io.v_clt` = V / `G_RATIO`"),
    "EGR_POS":      ("analog in", "adc", "`AN_EGR_POS` -> `io.v_egr` = V / `G_RATIO`"),
    "OIL_P":        ("analog in", "adc", "`AN_OIL` -> `io.v_oil` = V / 0.5"),
    "RAIL_P":       ("analog in", "adc", "`AN_RAIL` -> `io.v_rail` = V / `G_RATIO`"),
    "BARO":         ("analog in", "adc", "`AN_BARO`: sampled, not used"),
    "SENSOR_5V_MON": ("analog in", "adc", "`AN_5V` -> `io.v_5v` = V / 0.6"),
    "SYNC":         ("analog in", "adc", "`AN_SYNC` -> `io.v_sync` = V / `G_SYNC`: no function yet"),
    "BOOST_MON":    ("analog in", "adc", "`AN_BOOST_MON` -> `io.v_boost_rail`"),
    "VBAT_MON":     ("analog in", "adc", "not sampled (decisions log 55)"),
    "CRANK_EDGE":   ("in", "TIM2", "capture, falling edge -> `ecu_crank_edge`"),
    "CAM_EDGE":     ("in", "TIM2", "capture, falling edge -> `ecu_cam_edge`"),
    "INJ_LS_1":     ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_LS_2":     ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_LS_3":     ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_HS_A":     ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_HS_B":     ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_HS_A_BAT": ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "INJ_HS_B_BAT": ("out", "GPIO", "gate: `inj_hw.c` `write_gates`, priority 0"),
    "MU_PWM":       ("out", "TIM20", "PWM 1 kHz, CCR4 <- `io.meter_duty`"),
    "EGR_IN1":      ("out", "TIM1", "PWM 1 kHz while `io.egr_duty` > 0"),
    "EGR_IN2":      ("out", "TIM1", "PWM 1 kHz while `io.egr_duty` < 0"),
    "EGR_EN":       ("out", "GPIO", "high only while the bridge drives"),
    "SW_COOLANT":   ("in", "GPIO", "`io.clt_low` = not pad"),
    "SW_DROOP":     ("in", "GPIO", "`io.droop_sw` = pad"),
    "IN_AUDIO_ABORT": ("in", "GPIO", "set as input, not read"),
    "IN_OVERRIDE_SS": ("in", "GPIO", "set as input, not read"),
    "IN_IGNITION":  ("in", "GPIO", "`io.ignition` = not pad"),
    "IN_WIF":       ("in", "GPIO", "`io.wif` = not pad"),
    "SW_DIAG":      ("in", "GPIO", "`io.diag_sw` = pad: no function yet"),
    "SW_STOP":      ("in", "GPIO", "`io.stop_sw` = pad"),
    "RLY_MAIN":     ("out", "GPIO", "<- `io.main_relay`"),
    "RLY_BUZZER":   ("out", "GPIO", "held low: nothing drives it"),
    "BOOST_DIS":    ("out", "GPIO", "<- `io.boost_dis` (high = boost stopped)"),
    "WDT_KICK":     ("out", "GPIO", "<- `io.wdg`, toggled every 5 ms"),
    "WDT_FAULT":    ("in", "GPIO", "set as input, not read"),
    "LED_STATUS":   ("out", "GPIO", "1 Hz stopped, 5 Hz turning, 2 Hz on HSI, on in SHUTDOWN"),
    "CAN1_TX":      ("out", "FDCAN1", "J1939, 250 kbit/s, 29-bit (`can.c`)"),
    "CAN1_RX":      ("in", "FDCAN1", "J1939, 250 kbit/s, 29-bit (`can.c`)"),
    "CAN2_TX":      ("out", "FDCAN2", "service link, 1 Mbit/s, 11-bit (`can.c`)"),
    "CAN2_RX":      ("in", "FDCAN2", "service link, 1 Mbit/s, 11-bit (`can.c`)"),
    "USB_DM":       ("in/out", "USB", "full-speed device, CDC (`usb.c`, TinyUSB)"),
    "USB_DP":       ("in/out", "USB", "full-speed device, CDC (`usb.c`, TinyUSB)"),
    "OSC_IN":       ("in", "RCC", "8 MHz crystal Y301 (`clock.c`)"),
    "OSC_OUT":      ("out", "RCC", "8 MHz crystal Y301 (`clock.c`)"),
    "SWDIO":        ("in/out", "debug", "SWD; firmware leaves it alone"),
    "SWCLK":        ("in", "debug", "SWD; firmware leaves it alone"),
    "SWO":          ("out", "debug", "trace out to J301 pin 6"),
    "JTAG_TDI":     ("in", "debug", "on the debug header; not used by SWD"),
}

# pins with no signal in ASSIGN that the schematic still connects (gen_sheet_mcu_stm32.chip)
SPECIAL = {
    "PG10-NRST": ("reset", "~RESET", "in", "TPS3850 RESET; 100 nF to GND"),
    "PB8-BOOT0": ("boot strap", "BOOT0", "in", "10 k to GND: boot from flash"),
    "VDD": ("power", "3V3_MCU", "supply", "100 nF at each pin"),
    "VSS": ("ground", "GND", "supply", ""),
    "VBAT": ("power", "3V3_MCU", "supply", "no backup battery; 100 nF"),
    "VDDA": ("analog power", "3V3_A", "supply", "ferrite from 3V3_MCU; 1 uF + 100 nF"),
    "VREF+": ("ADC reference", "3V3_A", "supply", "1 uF + 100 nF"),
    "VSSA": ("analog ground", "GND", "supply", ""),
}

# unused pins whose reset state is not the plain one (stm32_pins.RESET_PULLED; gpio.c pins_safe)
UNUSED = {"PB4": "pulled up at reset (NJTRST); its dead-battery pull-down released by `pins_safe`"}


def package():
    """(position, name, type) for every pin of the package, repeated names kept"""
    ns = {"m": "http://dummy.com"}
    root = ET.parse(XML).getroot()
    pins = [(int(p.get("Position")), p.get("Name"), p.get("Type"),
             {s.get("Name") for s in p.findall("m:Signal", ns)})
            for p in root.findall("m:Pin", ns)]
    return sorted(pins)


def af_numbers():
    af = {}
    for p in ET.parse(GPIO_XML).getroot().iter():
        if p.tag.endswith("GPIO_Pin"):
            for sig in p:
                if sig.tag.endswith("PinSignal"):
                    for v in sig.iter():
                        if v.tag.endswith("PossibleValue") and v.text and v.text.startswith("GPIO_AF"):
                            af[(p.get("Name"), sig.get("Name"))] = int(re.match(r"GPIO_AF(\d+)", v.text).group(1))
    return af


def adc_channels():
    """ADC name -> the channels the firmware converts (board.h)"""
    out = {}
    for adc in ("ADC2", "ADC3"):
        out[adc] = [int(x) for x in re.search(r"#define %s_CHANNELS \{([^}]*)\}" % adc, BOARD).group(1).split(",")]
    out["ADC1"] = [int(re.search(r"#define ADC1_CH_BANK_%s (\d+)u" % b, BOARD).group(1)) for b in "AB"]
    return out


def table():
    af = af_numbers()
    used = adc_channels()
    by_pin = {pin: sig for sig, (pin, _) in ASSIGN.items()}
    rows = ["| Pin | Name | Function (AF) | Net | Dir | Firmware |",
            "| ---: | --- | --- | --- | --- | --- |"]
    errors = []
    for pos, name, _, signals in package():
        sig = by_pin.get(name)
        if sig is not None:
            direction, periph, use = FW[sig]
            fn = ASSIGN[sig][1]
            if periph == "adc":
                hits = [f"{adc} IN{ch}" for adc, chs in used.items() for ch in chs
                        if f"{adc}_IN{ch}" in signals]
                if len(hits) > 1:
                    errors.append(f"{name}: converted twice, {hits}")
                func = hits[0] if hits else fn.replace("_", " ") + " (not converted)"
                if not hits and "not sampled" not in use:
                    errors.append(f"{name}: no ADC converts it, but the table says {use!r}")
            elif periph in ("GPIO",):
                func = "GPIO" + ("" if fn.startswith("GPIO") else f" ({fn} not used)")
            elif periph in ("TIM1", "TIM2", "TIM20", "FDCAN1", "FDCAN2"):
                n = af.get((name, fn))
                if n is None:
                    errors.append(f"{name}: ST lists no AF for {fn}")
                func = f"{fn} (AF{n})"
            else:
                func = fn
            if periph not in ("adc", "GPIO", "USB", "RCC", "debug") and not fn.startswith(periph):
                errors.append(f"{name}: {fn} is not on {periph}")
            rows.append(f"| {pos} | {name} | {func} | {NET.get(sig, sig)} | {direction} | {use} |")
        elif name in SPECIAL:
            what, net, direction, note = SPECIAL[name]
            rows.append(f"| {pos} | {name} | {what} | {net} | {direction} | {note} |")
        else:
            rows.append(f"| {pos} | {name} | unused | not connected | - | {UNUSED.get(name, 'left as reset leaves it')} |")
    if len(rows) != 102:
        errors.append(f"{len(rows) - 2} pins, not 100")
    missing = set(ASSIGN) - set(FW)
    if missing:
        errors.append(f"signals with no firmware note: {sorted(missing)}")
    if errors:
        sys.exit("mcu_pin_table: " + "; ".join(errors))
    return "\n".join(rows)


def main():
    t = table()
    if "--check" not in sys.argv:
        print(t)
        return
    text = open(GUIDE, encoding="utf-8").read()
    m = re.search(re.escape(BEGIN) + r"\n(.*?)\n" + re.escape(END), text, re.S)
    if not m:
        sys.exit(f"mcu_pin_table: no table between the markers in {GUIDE}")
    if m.group(1).strip() != t:
        sys.exit("mcu_pin_table: the guide's pin table is out of date: run this script and paste its output")
    print("  pin table: the guide's 100 rows match ST's data, stm32_pins.py and board.h")


if __name__ == "__main__":
    main()
