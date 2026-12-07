#!/usr/bin/env python3
"""The prototype's analog scaling, worked out from its schematic, against
the firmware's constants: board.h's dividers and current-sense gains, and
the NTC front end in sensors.c that the sensor models are built with
(model/ecu_params.m reads it). A changed resistor without the matching
constant fails here. The pins and ADC channels are build.py --check's.

Run: .venv/Scripts/python prototype/check_scaling.py (kicad-cli on PATH)
"""
import os
import re
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(HERE, "..", "firmware")
sys.path.insert(0, os.path.join(HERE, "..", "hw"))
import check_netlist  # noqa: E402

INA181_GAIN = {"INA181A1": 20, "INA181A2": 50, "INA181A3": 100, "INA181A4": 200}


def ohms(value):
    """'2.49k' -> 2490, '50mOhm 1%' -> 0.05, '24.9k' -> 24900"""
    m = re.match(r"\s*([\d.]+)\s*(mOhm|R|k|K|M)?", value)
    if not m:
        raise check_netlist.Fail(f"not a resistance: {value!r}")
    return float(m.group(1)) * {None: 1, "R": 1, "mOhm": 1e-3, "k": 1e3, "K": 1e3, "M": 1e6}[m.group(2)]


def constants(path, names):
    """#define NAME <arithmetic of literals> -> its value"""
    text = open(path, encoding="utf-8").read()
    out = {}
    for n in names:
        m = re.search(r"^#define %s\s+(.*?)\s*(?:/\*.*)?$" % n, text, re.M)
        if not m:
            raise check_netlist.Fail(f"{os.path.basename(path)}: no #define {n}")
        expr = re.sub(r"(?<=[\d.])[fFuU]\b", "", m.group(1))
        if not re.fullmatch(r"[\d.\s+\-*/()]+", expr):
            raise check_netlist.Fail(f"{n}: not plain arithmetic: {m.group(1)}")
        out[n] = eval(expr, {"__builtins__": {}})
    return out


def main():
    with tempfile.TemporaryDirectory() as td:
        text = check_netlist.export_netlist(os.path.join(td, "p.net"),
                                            os.path.join(HERE, "prototype.kicad_sch"))
    comps, nets = check_netlist.parse(text)
    net_of = {(r, p): n for n, pins in nets for r, p in pins}
    pins_of = {}
    for (r, p), n in net_of.items():
        pins_of.setdefault(r, {})[p] = n

    def resistor(a, b):
        hits = [r for r, p in pins_of.items()
                if r.startswith("R") and len(p) == 2 and sorted(p.values()) == sorted((a, b))]
        if len(hits) != 1:
            raise check_netlist.Fail(f"expected one resistor between {a} and {b}, found {hits}")
        return ohms(comps[hits[0]])

    def ic_on(net, pin):
        hits = [r for r, p in pins_of.items() if r.startswith("U") and p.get(pin) == net]
        if len(hits) != 1:
            raise check_netlist.Fail(f"expected one IC with pin {pin} on {net}, found {hits}")
        return hits[0]

    board = constants(os.path.join(FW, "stm32", "board.h"),
                      ["G_RATIO", "G_DIFF", "G_5V_MON", "G_VBAT", "G_SYNC", "G_BOOST_MON",
                       "A_PER_V_INJ", "A_PER_V_MU", "A_PER_V_EGR"])
    sens = constants(os.path.join(FW, "core", "sensors.c"), ["NTC_PULLUP", "NTC_LOAD"])
    rows, bad = [], 0

    def check(what, schematic, name, firmware):
        nonlocal bad
        ok = abs(schematic - firmware) <= 1e-6 * abs(firmware)
        bad += not ok
        rows.append(f"  {'ok  ' if ok else 'FAIL'}  {what}: schematic {schematic:.6g}, {name} {firmware:.6g}")

    def divider(top_a, top_b, bottom_b="GND"):
        top, bottom = resistor(top_a, top_b), resistor(top_b, bottom_b)
        return bottom / (top + bottom), top + bottom

    for pin, sig, ntc in (("33", "COOLANT_T", True), ("79", "BOOST_T", True),
                          ("35", "RAIL_P", False), ("37", "EGR_POS", False)):
        ratio, load = divider(f"/{sig}_IN", f"/sensors_analog/{sig}_CL")
        check(f"pin {pin} divider", ratio, "G_RATIO", board["G_RATIO"])
        if ntc:
            check(f"pin {pin} NTC pull-up to 5V_SENSOR_A", resistor(f"/{sig}_IN", "/5V_SENSOR_A"),
                  "NTC_PULLUP", sens["NTC_PULLUP"])
            check(f"pin {pin} load across the NTC", load, "NTC_LOAD", sens["NTC_LOAD"])
    check("pin 09 divider", divider("/SYNC_IN_09", "/sensors_analog/SYNC_CL")[0], "G_SYNC", board["G_SYNC"])
    check("5V_MAIN monitor", divider("/5V_MAIN", "/SENSOR_5V_MON")[0], "G_5V_MON", board["G_5V_MON"])
    check("battery monitor", divider("/VBAT_PROT", "/mcu_stm32/VBAT_MON")[0], "G_VBAT", board["G_VBAT"])
    top = resistor("/injector/BOOST_100V", "/injector/BOOST_MON_A") + resistor("/injector/BOOST_MON_A", "/BOOST_MON")
    bottom = resistor("/BOOST_MON", "GND")
    check("boost rail monitor", bottom / (top + bottom), "G_BOOST_MON", board["G_BOOST_MON"])

    # INA181: OUT 1, GND 2, IN+ 3, IN- 4, REF 5. A low-side shunt from IN+
    # to ground, IN- and REF on ground: amps per volt = 1 / (R x gain).
    for out, name in (("/ISNS_MU", "A_PER_V_MU"), ("/ISNS_EGR", "A_PER_V_EGR"),
                      ("/ISNS_INJ_A", "A_PER_V_INJ"), ("/ISNS_INJ_B", "A_PER_V_INJ")):
        u = ic_on(out, "1")
        gain = INA181_GAIN.get(comps[u])
        if gain is None or pins_of[u].get("4") != "GND" or pins_of[u].get("5") != "GND":
            raise check_netlist.Fail(f"{out}: {u} {comps[u]} is not a low-side INA181 with REF on ground")
        check(f"{out[1:]} shunt x {comps[u]}", 1 / (resistor(pins_of[u]["3"], "GND") * gain), name, board[name])

    # INA592: REF 1, -IN 2, +IN 3, V- 4, SENSE 5, OUT 6. REF on ground and
    # SENSE on OUT, the sensor on +IN and its ground on -IN: G = 1/2.
    for pin, net in (("80", "/OIL_P_IN"), ("41", "/BOOST_P_IN")):
        u = ic_on(net, "3")
        p = pins_of[u]
        half = comps[u] == "INA592" and p.get("1") == "GND" and p.get("5") == p.get("6")
        check(f"pin {pin} difference stage ({u} {comps[u]})", 0.5 if half else 0.0, "G_DIFF", board["G_DIFF"])

    print("\n".join(rows))
    print(f"  {len(rows) - bad}/{len(rows)} scaling constants agree with the prototype schematic")
    return 1 if bad else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except check_netlist.Fail as e:
        print(f"  FAIL  {e}")
        sys.exit(1)
