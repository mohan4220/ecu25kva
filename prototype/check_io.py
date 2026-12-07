#!/usr/bin/env python3
"""The prototype's schematic against the firmware that drives it (decisions
log 54, 55). Every check starts from what the firmware reads or drives and
follows the netlist from that MCU pin, so it checks the circuit the code
actually uses:

- analog inputs: read_inputs' ADC channel -> the pin (ST's pin data) -> the
  divider, amplifier or shunt there, against board.h's constant; the NTC
  pull-up and load against sensors.c (the sensor models are built from it);
- switch inputs: the buffer on each pad decides its polarity, against the
  `!` read_inputs applies;
- outputs: the main relay, the boost cutoff, the EGR bridge and the
  metering valve, each drive path and its sense;
- crank and cam: which edge the timer captures;
- injectors: which cylinder each low side fires, by Bosch's pinout, and
  which bank and shunt it is on, against the injector stage.

The pins and alternate functions themselves are build.py --check's.
Run: .venv/Scripts/python prototype/check_io.py (kicad-cli on PATH)
"""
import os
import re
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(HERE, "..", "firmware")
sys.path.insert(0, os.path.join(HERE, "..", "hw"))
sys.path.insert(0, HERE)
import check_netlist  # noqa: E402
import stm32_pins  # noqa: E402

Fail = check_netlist.Fail
INA181_GAIN = {"INA181A1": 20, "INA181A2": 50, "INA181A3": 100, "INA181A4": 200}
# Bosch 0 462 YU4 15D (refs/bosch-pinout-md1cs162.md): low-side pin -> cylinder
BOSCH_LOW_SIDE_CYL = {73: 1, 29: 2, 7: 3}
# where each analog input must come from: a divider's top net, an
# amplifier's +IN, a shunt (two channels with one ratio, rail and EGR, could
# otherwise swap unseen). The ECU pin is Bosch's.
SOURCE = {"v_clt": "/COOLANT_T_IN",              # 33
          "v_bts": "/BOOST_T_IN",                # 79
          "v_rail": "/RAIL_P_IN",                # 35
          "v_egr": "/EGR_POS_IN",                # 37
          "v_oil": "/OIL_P_IN",                  # 80
          "v_boost": "/BOOST_P_IN",              # 41
          "v_sync": "/SYNC_IN_09",               # 09
          "v_bat": "/V_BAT_1R",                  # 04
          "v_5v": "/5V_MAIN",
          "v_boost_rail": "/injector/BOOST_100V",
          "i_egr": "/metering_egr/EGR_ISNS",
          "i_mu": "/metering_egr/ISNS_MU_SENSE"}
# what each switch input means when it is 1 (ecu.h): 'on' an active-high
# input, 'closed' / 'open' a contact to ground
SWITCH_SENSE = {"ignition": "on", "wif": "on", "stop_sw": "closed", "diag_sw": "closed",
                "droop_sw": "closed", "clt_low": "open"}


def ohms(value):
    """'2.49k' -> 2490, '50mOhm 1%' -> 0.05, '24.9k' -> 24900"""
    m = re.match(r"\s*([\d.]+)\s*(mOhm|R|k|K|M)?", value)
    if not m:
        raise Fail(f"not a resistance: {value!r}")
    return float(m.group(1)) * {None: 1, "R": 1, "mOhm": 1e-3, "k": 1e3, "K": 1e3, "M": 1e6}[m.group(2)]


def read(*parts):
    return open(os.path.join(FW, *parts), encoding="utf-8").read()


def defines(text, names):
    """#define NAME <arithmetic of literals> -> its value"""
    out = {}
    for n in names:
        m = re.search(r"^#define %s\s+(.*?)\s*(?:/\*.*)?$" % n, text, re.M)
        if not m:
            raise Fail(f"no #define {n}")
        expr = re.sub(r"(?<=[\d.])[fFuU]\b", "", m.group(1))
        if not re.fullmatch(r"[\d.\s+\-*/()]+", expr):
            raise Fail(f"{n}: not plain arithmetic: {m.group(1)}")
        out[n] = eval(expr, {"__builtins__": {}})
    return out


class Board:
    """The netlist, with each pin's net and function."""

    def __init__(self, text):
        self.comps, _ = check_netlist.parse(text)
        self.pins, self.fn = {}, {}
        i = text.index("(nets")
        for block in re.split(r'\n\s*\(net\s', text[i:])[1:]:
            name = re.search(r'\(name "([^"]*)"\)', block).group(1)
            for m in re.finditer(r'\(node\s+\(ref "([^"]+)"\)\s+\(pin "([^"]+)"\)'
                                 r'(?:\s+\(pinfunction "([^"]*)"\))?', block):
                self.pins.setdefault(m.group(1), {})[m.group(2)] = name
                self.fn[(m.group(1), m.group(2))] = m.group(3) or ""

    def mcu_net(self, pin):
        """'PA0' -> the net on that MCU pin"""
        hits = [n for p, n in self.pins["U301"].items() if self.fn[("U301", p)].startswith(pin + "_")]
        if len(hits) != 1:
            raise Fail(f"MCU pin {pin}: {len(hits)} nets")
        return hits[0]

    def on(self, net, ref_prefix="", fn_prefix=""):
        """parts with a pin on net: [(ref, pin function)]"""
        return [(r, self.fn[(r, p)]) for r, ps in self.pins.items() for p, n in ps.items()
                if n == net and r.startswith(ref_prefix) and self.fn[(r, p)].startswith(fn_prefix)]

    def pin_of(self, ref, fn_prefix):
        hits = [n for p, n in self.pins[ref].items() if self.fn[(ref, p)].startswith(fn_prefix)]
        if len(hits) != 1:
            raise Fail(f"{ref}: no single pin {fn_prefix}")
        return hits[0]

    def resistors(self, net):
        """resistors on net: [(ref, far net, ohms)]"""
        out = []
        for r, ps in self.pins.items():
            if r.startswith("R") and len(ps) == 2 and net in ps.values():
                far = [n for n in ps.values() if n != net]
                out.append((r, far[0] if far else net, ohms(self.comps[r])))
        return out

    def resistor(self, a, b):
        hits = [v for r, far, v in self.resistors(a) if far == b]
        if len(hits) != 1:
            raise Fail(f"expected one resistor between {a} and {b}, found {len(hits)}")
        return hits[0]


def main():
    with tempfile.TemporaryDirectory() as td:
        text = check_netlist.export_netlist(os.path.join(td, "p.net"),
                                            os.path.join(HERE, "prototype.kicad_sch"))
    b = Board(text)
    board_h, app = read("stm32", "board.h"), read("stm32", "app_main.c")
    rows, bad = [], 0

    def check(what, ok, detail=""):
        nonlocal bad
        bad += not ok
        rows.append(f"  {'ok  ' if ok else 'FAIL'}  {what}{': ' + detail if detail else ''}")

    def same(what, schematic, name, firmware):
        check(what, abs(schematic - firmware) <= 1e-6 * abs(firmware),
              f"schematic {schematic:.6g}, {name} {firmware:.6g}")

    # ---- which pin each analog input is: board.h's scan order and channels, ST's pin data
    port_pin = {m: f"P{p}{n}" for m, p, n in re.findall(r"#define (P_\w+) PIN\('([A-G])', (\d+)\)", board_h)}
    assigned = [pin for pin, fn in stm32_pins.ASSIGN.values() if fn.startswith("ADC")]

    def adc_pin(adc, ch):
        hits = [p for p in assigned if f"{adc}_IN{ch}" in stm32_pins.PINDATA[p]["signals"]]
        if len(hits) != 1:
            raise Fail(f"{adc}_IN{ch}: on {hits}")
        return hits[0]

    an = {}
    for adc, enum_end, lst in (("ADC2", "AN_N2", "ADC2_CHANNELS"), ("ADC3", "AN_N3", "ADC3_CHANNELS")):
        names = re.search(r"enum \{([^}]*\b%s)\s*\}" % enum_end, board_h).group(1)
        names = [s.strip() for s in names.split(",")][:-1]
        chans = [int(x) for x in re.search(r"#define %s \{([^}]*)\}" % lst, board_h).group(1).split(",")]
        for name, ch in zip(names, chans):
            if ch != 18:                                    # VREFINT, internal
                an[name] = b.mcu_net(adc_pin(adc, ch))
    read_lines = {f: (a, op, k) for f, _, a, op, k in
                  re.findall(r"io\.(\w+)\s*=\s*(adc3?_pin_v)\((AN_\w+)\)\s*([*/])\s*(\w+);", app)}
    jch = int(re.search(r"(\d+)u << ADC_JSQR_JSQ1_Pos", read("stm32", "adc.c")).group(1))
    consts = defines(board_h, sorted({k for _, _, k in read_lines.values()} | {"A_PER_V_MU", "A_PER_V_INJ"}))
    sens = defines(read("core", "sensors.c"), ["NTC_PULLUP", "NTC_LOAD"])

    def divider_node(pin_net):
        """the pin's net, or the filter node one series resistor away"""
        if any(far == "GND" for _, far, _ in b.resistors(pin_net)):
            return pin_net
        series = [far for _, far, v in b.resistors(pin_net) if v <= 2.2e3]
        if len(series) != 1:
            raise Fail(f"{pin_net}: no divider and no single series resistor")
        return series[0]

    # ---- analog inputs: each field's circuit, its constant, and where it comes from
    NTC_PIN = {"v_clt": "33", "v_bts": "79"}

    def shunt_amp(field, pin_net, label, k):
        u = [r for r, f in b.on(pin_net, "U", "OUT") if r != "U301"]
        if len(u) != 1 or b.comps[u[0]] not in INA181_GAIN:
            raise Fail(f"{field}: {pin_net} is not an INA181 output")
        u = u[0]
        src = b.pin_of(u, "IN+")
        check(f"{field} ({label}): {u} {b.comps[u]} low side",
              b.pin_of(u, "IN-") == "GND" and b.pin_of(u, "REF") == "GND")
        same(f"{field} ({label}): shunt x gain", 1 / (b.resistor(src, "GND") * INA181_GAIN[b.comps[u]]),
             k, consts[k])
        return src

    sources = {}
    for field, (a, op, k) in sorted(read_lines.items()):
        pin_net = an[a]
        if op == "*":                                       # a shunt amplifier on the pin
            sources[field] = shunt_amp(field, pin_net, a, k)
            continue
        node = divider_node(pin_net)
        amp = [r for r, far, v in b.resistors(node) if far != pin_net and b.on(far, "U", "OUT")]
        if amp and not any(far == "GND" for _, far, _ in b.resistors(node)):    # an INA592 stage
            out = [far for r, far, v in b.resistors(node) if far != pin_net][0]
            u = [r for r, f in b.on(out, "U", "OUT")][0]
            half = (b.comps[u] == "INA592" and b.pin_of(u, "REF") == "GND"
                    and b.pin_of(u, "SENSE") == b.pin_of(u, "OUT"))
            same(f"{field} ({a}): {u} {b.comps[u]}", 0.5 if half else 0.0, k, consts[k])
            sources[field] = b.pin_of(u, "+IN")
            continue
        bottom = b.resistor(node, "GND")
        tops = [(far, v) for r, far, v in b.resistors(node) if far not in ("GND", pin_net)]
        if len(tops) != 1:
            raise Fail(f"{field}: {node} has {len(tops)} resistors up")
        src, top = tops[0]
        while True:                                         # a chain of series resistors up
            up = [(far, v) for r, far, v in b.resistors(src) if far != node and len(b.on(src)) == 2]
            if len(up) != 1:
                break
            node, src, top = src, up[0][0], top + up[0][1]
        same(f"{field} ({a}): divider", bottom / (top + bottom), k, consts[k])
        sources[field] = src
        if field in NTC_PIN:
            pin = NTC_PIN[field]
            same(f"pin {pin} NTC pull-up to 5V_SENSOR_A", b.resistor(src, "/5V_SENSOR_A"),
                 "NTC_PULLUP", sens["NTC_PULLUP"])
            same(f"pin {pin} load across the NTC", top + bottom, "NTC_LOAD", sens["NTC_LOAD"])
    if "adc_mu_amps()" not in app:
        raise Fail("read_inputs no longer reads i_mu through adc_mu_amps()")
    sources["i_mu"] = shunt_amp("i_mu", b.mcu_net(adc_pin("ADC2", jch)), f"ADC2_IN{jch}, injected", "A_PER_V_MU")
    for field in sorted(set(sources) | set(SOURCE)):
        check(f"{field} comes from {SOURCE.get(field, '(not in SOURCE)')}",
              sources.get(field) == SOURCE.get(field), f"the firmware reads {sources.get(field, 'nothing')}")

    # ---- switch inputs: an NPN on the pad inverts; a pull-up on its input makes it a contact
    for field, inv, macro in re.findall(r"io\.(\w+)\s*=\s*\(uint8_t\)(!?)pin_get\((P_\w+)\)", app):
        pad = b.mcu_net(port_pin[macro])
        q = [r for r, f in b.on(pad, "Q", "C")]
        npn = (len(q) == 1 and b.pin_of(q[0], "E") == "GND"
               and any(far == "/3V3_MCU" for _, far, _ in b.resistors(pad)))
        base_in = [far for _, far, _ in b.resistors(b.pin_of(q[0], "B")) if far != "GND"] if q else []
        contact = bool(base_in) and any(far == "/5V_MAIN" for _, far, _ in b.resistors(base_in[0]))
        sense = SWITCH_SENSE[field]
        kind_ok = (sense == "on") != contact                # 'on' is an active input, the rest contacts
        want_inv = sense in ("on", "open")                  # the buffer inverts: on/open read low
        check(f"{field} ({macro}): {'contact to ground' if contact else 'active-high'} through an "
              f"inverting buffer, 1 = {sense}, read {'!' if inv else ''}pin_get",
              npn and kind_ok and want_inv == (inv == "!"),
              "" if npn else "no NPN with a pull-up on the pad")

    # ---- outputs
    sets = dict((m, (inv, f)) for m, inv, f in re.findall(r"pin_set\((P_\w+),\s*(!?)io\.(\w+)\)", app))
    relay = b.mcu_net(port_pin["P_RLY_MAIN"])
    buf = [r for r, f in b.on(relay, "U", "A")]
    ok = (len(buf) == 1 and b.comps[buf[0]].startswith("SN74AHCT1G125") and b.pin_of(buf[0], "~{OE}") == "GND"
          and any(b.pin_of(q, "S") == "GND" for q, f in b.on(b.pin_of(buf[0], "Y"), "Q", "G")))
    check("main_relay (P_RLY_MAIN): buffer always enabled, to a low-side FET: high = relay on",
          ok and sets.get("P_RLY_MAIN") == ("", "main_relay"))
    dis = b.mcu_net(port_pin["P_BOOST_DIS"])
    d = [far for _, far, _ in b.resistors(dis)]
    en = [b.pin_of(r, "K") for r, f in b.on(d[0], "D", "A")] if d else []
    ok = bool(en) and any(b.comps[r] == "TPS40210" for r, f in b.on(en[0], "U", "DIS/EN"))
    check("boost_dis (P_BOOST_DIS): through a diode to the TPS40210's DIS/EN: high = stopped",
          ok and sets.get("P_BOOST_DIS") == ("", "boost_dis"))
    egr_en = b.mcu_net(port_pin["P_EGR_EN"])
    sd = [far for _, far, _ in b.resistors(egr_en)]
    drivers = [r for r, f in b.on(sd[0], "U", "~{SD}")] if sd else []
    check("EGR_EN: both half-bridge drivers' shutdown inputs: high = driving",
          len(drivers) == 2 and "pin_set(P_EGR_EN, ce != 0)" in app)
    legs = {}
    for macro in ("P_EGR_IN1", "P_EGR_IN2"):
        u = [r for r, f in b.on(b.mcu_net(port_pin[macro]), "U", "IN")]
        legs[macro] = b.pin_of(u[0], "VS") if u and b.comps[u[0]].startswith("AUIRS2184") else None
    positive = re.search(r"TIM1->CCR1 = e > 0 \? ce : 0;", app) and re.search(r"TIM1->CCR2 = e < 0 \? ce : 0;", app)
    check("egr_duty > 0 (+ opens, ecu.h) drives pin 59, Bosch's O_T_EGRPOS, against pin 81",
          legs == {"P_EGR_IN1": "/EGR_HIGH_59", "P_EGR_IN2": "/EGR_LOW_81"} and bool(positive), f"{legs}")
    u = [r for r, f in b.on(b.mcu_net(port_pin["P_MU_PWM"]), "U", "LIN")]
    ok = bool(u) and b.pin_of(u[0], "HIN") == "GND" and any(
        b.pin_of(q, "S") == "/metering_egr/ISNS_MU_SENSE" for q, f in b.on(b.pin_of(u[0], "LO"), "Q", "G"))
    check("meter_duty (P_MU_PWM, PWM mode 1): the low-side driver to the FET over the shunt: high = coil on",
          ok and "6u << TIM_CCMR2_OC4M_Pos" in app)

    # ---- crank and cam: the edge the timer captures
    fall = defines(board_h, ["CRANK_FALLING", "CAM_FALLING"])
    u = [r for r, f in b.on(b.mcu_net(port_pin["P_CRANK"]), "U", "OUT")]
    plus = [far for _, far, _ in b.resistors(b.pin_of(u[0], "IN+"))
            if re.fullmatch(r"/CRANK_(HI|LO)_\d+", far)] if u else []
    check("crank: the comparator does not invert (IN+ from pin 52, VR High): a tooth's centre is a "
          "falling edge, CRANK_FALLING 1", plus == ["/CRANK_HI_52"] and fall["CRANK_FALLING"] == 1, f"{plus}")
    cam = [far for _, far, v in b.resistors(b.mcu_net(port_pin["P_CAM"])) if v <= 2.2e3]
    pulled = bool(cam) and any(far.startswith("/5V_SENSOR") for _, far, _ in b.resistors(cam[0]))
    check("cam: an open-collector sensor pulled up: its active edge is falling, CAM_FALLING 1",
          pulled and fall["CAM_FALLING"] == 1)

    # ---- injectors: cylinder k fires low side ls_bit[k]; inj_bank_of(k)
    logic = read("stm32", "inj_logic.c")
    order = re.search(r"ls_bit\[INJ_NCYL\]\s*=\s*\{([^}]*)\}", logic).group(1).replace(" ", "").split(",")
    bank_b = int(re.search(r"inj_bank_of\(int k\)\s*\{\s*return k == (\d) \? 1 : 0;", logic).group(1))
    shunt_ch = defines(board_h, ["ADC1_CH_BANK_A", "ADC1_CH_BANK_B"])
    shunt_net = {0: b.mcu_net(adc_pin("ADC1", int(shunt_ch["ADC1_CH_BANK_A"]))),
                 1: b.mcu_net(adc_pin("ADC1", int(shunt_ch["ADC1_CH_BANK_B"])))}
    for k, gate in enumerate(order):
        macro = "P_INJ_LS" + gate[-1]
        u = [r for r, f in b.on(b.mcu_net(port_pin[macro]), "U", "LIN")]
        q = [r for r, f in b.on(b.pin_of(u[0], "LO"), "Q", "G")] if u else []
        drain = b.pin_of(q[0], "D") if q else ""
        pin = int(re.search(r"_(\d+)$", drain).group(1)) if re.search(r"_(\d+)$", drain) else None
        sense = b.pin_of(q[0], "S") if q else ""
        amp = [r for r, f in b.on(sense, "U", "IN+")]
        bank = 1 if k == bank_b else 0
        check(f"cylinder {k + 1}: {macro} -> {drain} (Bosch pin {pin}: cylinder "
              f"{BOSCH_LOW_SIDE_CYL.get(pin)}), shunt of bank {'AB'[bank]}",
              BOSCH_LOW_SIDE_CYL.get(pin) == k + 1 and bool(amp) and b.pin_of(amp[0], "OUT") == shunt_net[bank])

    print("\n".join(rows))
    print(f"  {len(rows) - bad}/{len(rows)} prototype I/O checks agree with the firmware")
    return 1 if bad else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Fail as e:
        print(f"  FAIL  {e}")
        sys.exit(1)
