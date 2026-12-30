#!/usr/bin/env python3
"""Draw a schematic for every circuit block, as SVG and PNG.

Each drawing mirrors the netlist of the same name in sim/blocks/, so the
picture and the thing that gets simulated cannot drift apart.

    .venv/bin/python sim/draw_schematics.py

SVGs are post-processed to use `currentColor` instead of black, so they
read correctly on both light and dark backgrounds when embedded in the
handbook. PNGs are fixed dark-on-white, for pasting into slides.
"""
import pathlib
import re

import schemdraw
import schemdraw.elements as elm
import schemdraw.dsp as dsp

OUT = pathlib.Path(__file__).resolve().parent.parent / "docs" / "handbook" / "circuits"
OUT.mkdir(parents=True, exist_ok=True)

schemdraw.config(lw=1.6, fontsize=11.5)


def battery_sense(d):
    """ECU pins 04/06 -- 6-40 V rail scaled into a 3.3 V ADC.

    Draws the ADOPTED divider only, using the netlist's own designators
    for it: R3/R4 in battery_sense.cir (120k/10k, sized for the 3.3 V
    ADC). The netlist also runs a REJECTED comparison divider, R1/R2
    (75k/10k, inherited from a 5 V-ADC-era assumption) -- that one is
    not drawn, because it isn't the circuit on the board. Using R1/R2
    here, as an earlier version of this drawing did, collided with the
    netlist's own R1/R2 and pointed a reader at the wrong resistors.
    Spec sec.4's front-end table gives 120k/10k for pins 04/06, which
    matches R3/R4 exactly."""
    d += elm.Dot(open=True).label("BATT\n6-40 V", "left")
    d += elm.Line().right().length(0.6)
    d += (r3 := elm.Resistor().right().label("R3\n120k"))
    d += (node := elm.Dot())
    d += elm.Line().right().length(1.4)
    d += elm.Dot(open=True).label("MCU ADC", "right")
    d += elm.Resistor().down().at(node.center).label("R4\n10k")
    d += elm.Ground()
    d += elm.Label().at((node.center[0] - 2.3, node.center[1] - 4.6)).label(
        "R3/R4: the adopted divider (spec sec.4, pins 04/06).\n"
        "battery_sense.cir also carries a rejected R1/R2 75k/10k\n"
        "divider, sized for a 5 V ADC -- not drawn here.")
    return "Battery voltage sense -- pins 04 / 06"


def discrete_input(d):
    """The NPN buffer of discrete_input.cir (redesigned 22 Sep 2026), on
    eight ECU pins. 20, 24, 71 and 21 switch to battery (active high);
    43, 23, 14 and 25 close to ground and have the dashed 10k pull-up to
    5V_MAIN (the netlist's Rpu5). Pin 21, water in fuel, has 3.3k / 1.5k
    in place of R1 / R2 (decisions log 26). The board is eight copies of
    this channel (hw/gen_sheet_discrete_io.py, buffered_input).

    It replaced 47k / 68k / 220n into a 3.0 V zener: that needs a clamp
    conducting all the time inside the pad's ratings, and no part does."""
    d += elm.Dot(open=True).label("ECU pin", "left")
    d += elm.Line().right().length(1.2)
    d += (a := elm.Dot())
    d += elm.Resistor().up().at(a.center).linestyle("--").label("Rpu5\n10k")
    d += elm.Vdd().label("5V_MAIN")
    d += elm.Resistor().right().at(a.center).label("R1\n10k")
    d += (b := elm.Dot())
    d += elm.Resistor().down().at(b.center).label("R2\n4.7k", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(b.center).length(1.9)
    d += (b2 := elm.Dot())
    d += elm.Capacitor().down().at(b2.center).label("C1\n4.7u", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(b2.center).length(1.9)
    d += (b3 := elm.Dot())
    # BAV199-Q lower half: anode to ground, so it holds the base above
    # about -1 V on reverse battery, inside the transistor's VEBO of 6 V
    d += elm.Diode().down().at(b3.center).reverse().label("Dneg\nBAV199", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(b3.center).length(1.7)
    d += (q := elm.BjtNpn(circle=True).anchor("base"))
    d += elm.Label().at((q.center[0] + 0.95, q.center[1] - 0.55)).label("Q\nPMBT3904", halign="left")
    d += elm.Line().down().at(q.emitter).length(0.4)
    d += elm.Ground()
    d += elm.Line().up().at(q.collector).length(0.6)
    d += (c := elm.Dot())
    d += elm.Resistor().up().at(c.center).label("Rpu\n10k")
    d += elm.Vdd().label("3V3_MCU")
    d += elm.Line().right().at(c.center).length(1.4)
    d += elm.Dot(open=True).label("MCU pad", "right")

    d += elm.Label().at((-1.0, -4.9)).label(
        "12 V inputs, pins 20 / 24 / 71 / 21: input high -> Q on -> pad LOW\n"
        "contacts to ground, pins 43 / 23 / 14 / 25 (dashed 10k): contact closed\n"
        "    -> input low -> Q off -> pad HIGH. The pad sees only 3.3 V or ~0.03 V.\n"
        "Pin 21, water in fuel: R1 3.3k, R2 1.5k -- the sensor's 1-4.7k load.\n"
        "(R1 || R2) x C1: 15 ms debounce, 4.8 ms on pin 21; 1.1 mA through R1 at 12 V.",
        halign="left", valign="top")
    return "Switch input buffer -- pins 20 / 24 / 71 / 21 and 43 / 23 / 14 / 25"


def main_relay(d):
    """ECU pins 50 / 71 under Bosch's wiring -- main_relay.cir.

    The coil sits on Term. 30; two FETs in parallel pull pin 50: the
    MCU's, and the WAKE FET gated from pin 71 through 10k / 22k with a
    12 V zener. The turn-off clamp is a TVS to ground, NOT a diode to
    the board's supply -- that diode was a sneak path (part B)."""
    d += elm.Dot(open=True).label("Term. 30  (always live)", "top")
    d += elm.Line().right().length(0.6)
    d += (coil := elm.Inductor().down())
    d += (drain := elm.Dot())
    d += elm.Label().at((coil.center[0] - 1.6, coil.center[1])).label(
        "main relay\ncoil, 1.2 H\n160R")
    d += elm.Label().at((drain.center[0] - 1.4, drain.center[1] + 0.3)).label(
        "pin 50")

    # TVS straight down from pin 50
    d += elm.Zener().down().at(drain.center).label("SMAJ48CA\nTVS", loc="bottom")
    d += elm.Ground()

    # MCU FET on the drain rail, placed like the wake FET below
    d += elm.Line().right().at(drain.center).length(1.5)
    d += (d1 := elm.Dot())
    d += (q1 := elm.NFet(bulk=False).at(d1.center).anchor("drain"))
    d += elm.Ground().at(q1.source)
    d += elm.Line().right().at(q1.gate).length(0.5).label(
        "MCU\nRLY_MAIN", loc="bottom")

    # WAKE FET at the end of the rail
    d += elm.Line().right().at(d1.center).length(4.0)
    d += (d2 := elm.Dot())
    d += (q2 := elm.NFet(bulk=False).at(d2.center).anchor("drain"))
    d += elm.Ground().at(q2.source)
    d += elm.Line().right().at(q2.gate).length(0.6)
    d += (g := elm.Dot())
    d += elm.Zener().down().at(g.center).reverse().label("12 V", loc="right")
    d += elm.Ground()
    d += elm.Resistor().right().at(g.center).label("10k", loc="top")
    d += elm.Dot(open=True).label("pin 71\nignition", "right")
    d += elm.Label().at((g.center[0] + 0.2, g.center[1] - 2.6)).label(
        "22k gate-to-ground\nin parallel (not drawn)")
    return "Main relay -- pin 71 wakes, pin 50 holds, TVS clamp"


def sensor_ratiometric(d):
    """Rail pressure, ECU pin 35 (its own return, pin 08) -- a 0.5-4.5 V
    ratiometric sensor. R1/R2/C1, the clamp and Rpc are
    sensor_ratiometric.cir's: D1/D2 are the two halves of a BAV199-Q, to
    3V3_MCU and from ground (they replaced a 3.3 V zener, LOWV-CLAMP), and
    Rpc 1k sits between the clamp and the pad so a harness fault goes
    through the clamp, not the pad's own ESD diode. On the board this tail
    ends every analog channel (hw/gen_sheet_sensors_analog.py, adc_tail);
    pins 41 and 80 reach it through an INA592, pins 33, 79 and 37 through
    100k/160k."""
    d += elm.Dot(open=True).label("SENSOR\n0.5-4.5 V\npin 35", "left")
    d += elm.Line().right().length(0.6)
    d += elm.Resistor().right().label("R1\n10k")
    d += (node := elm.Dot())
    d += elm.Resistor().down().at(node.center).label("R2\n16k", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(node.center).length(1.9)
    d += (n2 := elm.Dot())
    d += elm.Capacitor().down().at(n2.center).label("C1\n22n", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n2.center).length(1.9)
    d += (n3 := elm.Dot())
    d += elm.Diode().up().at(n3.center).label("D1", loc="bottom")
    d += elm.Vdd().label("3V3_MCU")
    d += elm.Diode().down().at(n3.center).reverse().label("D2", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n3.center).length(0.6)
    d += elm.Resistor().right().label("Rpc\n1k")
    d += elm.Dot(open=True).label("MCU ADC", "right")
    d += elm.Label().at((-1.6, -4.6)).label(
        "D1 / D2: one BAV199-Q, fault-only -- 4.5 V full scale is 2.77 V here.\n"
        "The board ends every analog channel with this C1 / clamp / Rpc tail:\n"
        "pins 41 and 80 reach it through an INA592, 33 / 79 / 37 through 100k / 160k.",
        halign="left", valign="top")
    return "Ratiometric sensor front-end -- pin 35, rail pressure"


def battery_input(d):
    """The input both pulse blocks share: the electronics feed after the
    EMI filter. On the board it runs pin 04 -> F101 5 A -> EMI filter ->
    this TVS -> the reverse-battery FET (hw/gen_sheet_power_input.py). The
    netlists fold the fuse and the filter into the pulse's source
    resistance, so neither is drawn here; F101 used to be drawn dashed
    between the filter and the TVS, where the board does not have it."""
    d += elm.Dot(open=True).label("pin 04 -> F101 5 A\n-> EMI filter ->", "left")
    d += elm.Line().right().length(1.0)
    d += (tvs := elm.Dot())
    d += elm.DiodeShockley().down()
    d += elm.Ground()
    # loc= on this rotated element lands on top of C1's label: explicit
    # coordinate to the LEFT of the diode, C1 pushed out to 2.3 pitch.
    d += elm.Label().at((tvs.center[0] - 2.5, tvs.center[1] - 1.5)).label(
        "D1  TVS\nSMCJ43CA")
    d += elm.Line().right().at(tvs.center).length(2.3)
    d += (c1node := elm.Dot())
    d += elm.Capacitor().down().label("C1\n10u")
    d += elm.Ground()
    return c1node


def transient_clamp(d):
    """Battery input protection -- ISO 7637-2 pulse 2a, on the electronics
    feed (pin 04) between the EMI filter and the reverse-battery FET. D1 is
    an SMCJ43CA since 20 Sep 2026 (it was an SMBJ33CA: see load_dump).
    FB1 does not belong on this drawing -- it is emi_filter's own ferrite,
    one stage upstream; drawing a second FB1 here was the bug (see F2 in
    the 2026-09-18 power-chain review)."""
    c1node = battery_input(d)
    d += elm.Line().right().at(c1node.center).length(1.6)
    d += elm.Dot(open=True).label("to reverse-\nbattery FET", "right")
    d += elm.Label().at((-1.6, -4.6)).label(
        "pulse 2a: +112 V through 2R for 50 us -- clamped at 73.3 V, 1.37x inside the\n"
        "LM5164's 100 V, so every part on VBAT_PROT is rated 80 V or more.\n"
        "F101 is not a netlist element; its I2t, from the series current, is 2.5 %\n"
        "of its 2.30 A2s melting I2t.",
        halign="left", valign="top")
    return "Transient clamp -- battery input, ISO 7637-2 pulse 2a"


def load_dump(d):
    """Battery input protection -- ISO 7637-2 pulse 5b, same physical stage
    as transient_clamp, a much longer and more energetic pulse. FB1 is
    deliberately not drawn here -- see transient_clamp's docstring.
    This block is why D1 changed: the SMBJ33CA's 33 V standoff sat below
    the 40 V dump, so it conducted and absorbed ~38 J; the SMCJ43CA stays
    off."""
    c1node = battery_input(d)
    d += elm.Line().right().at(c1node.center).length(1.6)
    d += elm.Dot(open=True).label("to reverse-\nbattery FET", "right")
    d += elm.Label().at((-1.6, -4.6)).label(
        "pulse 5b: Us* = 40 V through 0.5R for 400 ms -- the node holds 39.6 V and\n"
        "D1 stays off: its 43 V standoff clears the dump, so it absorbs 0 J.\n"
        "The SMBJ33CA it replaced (33 V standoff) conducted here: ~38 J, ~76x its rating.",
        halign="left", valign="top")
    return "Load dump -- battery input, ISO 7637-2 pulse 5b"


def negative_pulses(d):
    """Battery input protection -- ISO 7637-2 pulses 1 and 3a, the NEGATIVE
    excursions. Same physical stage as transient_clamp/load_dump (TVS/C1
    reused unchanged), plus the negative clamp on the buck's VIN that this
    block led to (20-22 Sep 2026): D103, a Schottky from ground, and Q2, an
    N-FET low-side ideal diode switched by a TLV3201-Q1 comparator through a
    UCC27517A-Q1 driver (netlist: Dneg_cl1, Scl1 with ACLAMP and its 100 ns
    delay). The reverse-battery FET is drawn as its 8 mR still-on bookend:
    no turn-off time is sourced, so that is the honest case. The netlist
    also runs the FET-already-open bookend, as a comparison only; it is
    not drawn.

    loc= on the rotated diode lands unpredictably -- same trap transient_clamp
    and load_dump already work around, worked around the same way here."""
    c1node = battery_input(d)
    d += elm.Line().right().at(c1node.center).length(0.8)
    d += elm.Resistor().right().label("Rfet_on 8m\n(reverse FET,\nstill on)")
    d += (vin := elm.Dot())
    d += elm.Schottky().down().at(vin.center).reverse().label("D103", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(vin.center).length(2.4)
    d += (qn := elm.Dot())
    d += (q := elm.NFet(bulk=False).right().anchor("drain").at(qn.center))
    d += elm.Ground().at(q.source)
    d += elm.Line().right().at(q.gate).length(0.5)
    d += elm.Label().at((q.gate[0] + 0.6, q.gate[1] + 0.25)).label(
        "Q2: TLV3201-Q1 +\nUCC27517A-Q1,\non below -100 mV", halign="left", valign="top")
    d += elm.Line().right().at(qn.center).length(3.2)
    d += elm.Dot(open=True).label("buck VIN\n(LM5164)", "right")

    d += elm.Label().at((-1.6, -4.6)).label(
        "pulse 1: -150 V / 10R / 2 ms -- pulse 3a: -220 V / 50R / 0.1 ms x5\n"
        "buck VIN with the clamp: -0.18 V and -0.12 V, inside the LM5164's -0.3 V;\n"
        "D103 alone reaches -0.53 V, and the TVS alone let it fall to -40.7 V.\n"
        "The TVS now carries nothing; the clamp recovers after each pulse.",
        halign="left", valign="top")
    return "Negative transients -- battery input, ISO 7637-2 pulses 1 / 3a"


def injector_boost(d):
    """ECU pins 03/05 high side, 73/07/29 low side. The netlist is a
    turn-on-only step response (ideal source straight onto L/R): neither
    switch nor the sense resistor is a netlist element, so both are
    dashed."""
    d += elm.Dot(open=True).label("BOOST RAIL\n~100 V", "left")
    d += elm.Line().right().length(0.7)
    d += (hs := elm.Switch().right().linestyle("--").label("high side\npin 03 / 05"))
    d += elm.Line().right().length(0.5)
    d += elm.Dot(open=True).label("INJECTOR", "top")
    d += elm.Inductor().right().label("L\n200u")
    d += elm.Resistor().right().label("R\n0.5")
    d += elm.Line().right().length(0.5)
    d += elm.Switch().right().linestyle("--").label("low side\npin 73 / 07 / 29")
    d += elm.Line().right().length(0.5)
    d += (sense := elm.Dot())
    d += elm.Resistor().down().linestyle("--").label("R_sense\ncurrent fb")
    d += elm.Ground()
    d += elm.Label().at((hs.center[0] + 0.3, hs.center[1] - 2.6)).label(
        "dashed: on the board, not in this netlist -- R above already\n"
        "lumps whatever series resistance the real drive path adds")
    return "Injector drive -- bank high side, per-cylinder low side"


def injector_turnoff(d):
    """ECU pins 73/07/29 -- low-side switch, recirculation into the boost
    cap (Cres, the same reservoir boost_converter.cir sizes)."""
    d += elm.Dot(open=True).label("BOOST RAIL\n~100 V", "left")
    d += elm.Line().right().length(0.5)
    d += (rail := elm.Dot())
    d += elm.Capacitor().down().at(rail.center).label("Cres\n2x82u series", loc="bottom")
    d += elm.Ground()

    d += elm.Line().right().at(rail.center).length(0.6)
    d += elm.Switch().right().label("high side\nbank shared")
    d += (hi := elm.Dot())
    d += elm.Line().right().length(0.4)
    d += elm.Dot(open=True).label("INJECTOR", "top")
    d += elm.Inductor().right().label("L\n200u")
    d += elm.Resistor().right().label("R\n0.5")
    d += (lo := elm.Dot())
    d += elm.Line().right().length(0.4)
    d += elm.Switch().right().label("low side\npin 73 / 07 / 29")
    d += elm.Line().right().length(0.4)
    d += elm.Ground()

    # D_fw -- ground back into "hi", the loop's return path. Not the new
    # part this block adds: it is the freewheel that makes hold-phase
    # chopping possible. On the board (hw/gen_sheet_injector.py, Tag
    # INJ-RECIRC) it is a discrete 150 V 20 A ultrafast diode, anode to
    # ground, cathode to the bank node; hold is chopped on the high side.
    # Dropped straight down from "hi" so it never crosses the main chain.
    d += elm.Line().down().at(hi.center).length(1.7)
    d += elm.Diode().down().reverse()
    d += elm.Ground()
    # loc= on a rotated element lands unpredictably (the trap every other
    # diode/switch label in this file works around) -- explicit coordinate,
    # clear of both the diode and the ground symbol below it.
    d += elm.Label().at((hi.center[0] + 0.45, hi.center[1] - 3.2)).label(
        "D_fw\nfreewheel for\nhold chopping", halign="left")

    # D_recirc -- "lo" back into the boost cap. THIS is the new part this
    # block exists to add. Routed above the main chain, clear of the
    # "INJECTOR" label, then down into the same node Cres hangs off.
    d += elm.Line().up().at(lo.center).length(2.8)
    d += (rc_top := elm.Dot())
    d += (drc := elm.Diode().left().reverse())
    d += elm.Line().left().tox(rail.center)
    d += elm.Line().down().toy(rail.center)
    d += elm.Label().at((drc.center[0] - 0.3, rc_top.center[1] + 0.45)).label(
        "D_recirc")

    # Well clear of D_fw's own diode and ground symbol below "hi" -- the
    # first attempt put this text straight through them.
    d += elm.Label().at((hi.center[0] + 3.0, lo.center[1] - 6.2)).label(
        "18 A -> ~0 A in 33 us, 25x faster than freewheeling to the battery\n"
        "rail bump +7.3 V per event against the 8.3 V the peak phase draws:\n"
        "a net loss, so peak turn-offs cannot push the rail up. A hold-current\n"
        "cut-off into the same cap reaches 102.3 V; the boost cutoff trips from 105 V.")
    return "Injector turn-off -- recirculation into the boost cap"


def relay_driver(d):
    """ECU pin 69, the buzzer relay -- low-side FET with flyback diode.
    Pin 50 (the main relay) has a TVS instead: see main_relay. The coil's
    other end is on the main-relay line (Bosch terminal diagram); on the
    board (hw/gen_sheet_discrete_io.py) the flyback diode, "100V 1A fast",
    returns to VBAT_PROT and the gate is driven from the MCU through a
    5 V AHCT buffer. Pin 69 is the drain, not the gate."""
    d += (top := elm.Dot())
    d += elm.Line().up().at(top.center).length(0.8)
    d += elm.Dot(open=True).label("13.5 V, main-relay line", "top")
    d += (coil := elm.Inductor().down().at(top.center))
    d += (drain := elm.Dot())
    # Placed by coordinate: loc= on a rotated element lands unpredictably
    d += elm.Label().at((coil.center[0] + 1.05, coil.center[1])).label(
        "relay coil\n1.2 H / 160R")

    # Flyback diode across the coil, cathode to the battery side. It sits to
    # the LEFT because the NFet symbol puts its gate on the right, and a gate
    # lead routed leftwards would cross back over the coil.
    d += elm.Line().left().at(top.center).length(1.8)
    d += elm.Diode().down().reverse().label("D1 flyback\n(to VBAT_PROT\non the board)", loc="left")
    d += elm.Line().right().tox(drain.center)

    d += elm.Line().right().at(drain.center).length(2.6)
    d += elm.Dot(open=True).label("pin 69", "right")

    # Low-side switch below the coil, gate out to the right
    d += (q := elm.NFet(bulk=False).at(drain.center).anchor("drain"))
    d += elm.Ground().at(q.source)
    d += elm.Line().right().at(q.gate).length(0.7).label("MCU via a 5 V\nAHCT buffer", loc="right")
    return "Relay driver -- pin 69 (buzzer relay)"


def egr_hbridge(d):
    """ECU pins 59 (EGR HIGH) / 81 (EGR LOW) -- H-bridge into a positional
    actuator, position feedback on pin 37.

    The driver is drawn as one Ic block, the same convention supervisor()
    uses for its supervisor IC: the block models the function, not a part.
    The board's bridge (metering_egr sheet, 22 Sep 2026, after this drawing
    was first made) is two AUIRS2184S half-bridge drivers and four 100 V
    FETs on VBAT_EGR, pin 06's own feed. The netlist models the four
    switches as generic switches plus body diodes, so they are not drawn
    as discrete symbols here. The motor and the kill-clamp pulldowns are
    real, modelled parts and are drawn solid; the position pot is the
    board's actual part but not this netlist's own element, so it is
    dashed per this file's convention (see e.g. injector_boost's R_sense)
    and cited to sensor_ratiometric.cir rather than redrawn.

    Trap from this file's own header, hit while building this one: the
    Motor element inherits the PREVIOUS element's direction unless given
    its own -- placed with an explicit `.right()` rather than relying on
    the drawing's current heading."""
    ic = elm.Ic(
        pins=[
            elm.IcPin(name="IN1", side="left", anchorname="in1"),
            elm.IcPin(name="IN2", side="left", anchorname="in2"),
            elm.IcPin(name="OUT1", side="right", anchorname="out1"),
            elm.IcPin(name="OUT2", side="right", anchorname="out2"),
            elm.IcPin(name="VBAT", side="bottom", slot="3/7", anchorname="vbat"),
            elm.IcPin(name="GND", side="bottom", slot="5/7", anchorname="gnd"),
        ],
        size=(4.6, 3.0),
    ).label("H-bridge driver\n(board: 2 x AUIRS2184S)", "top")
    d += ic
    in1 = ic.absanchors["in1"]
    in2 = ic.absanchors["in2"]
    out1 = ic.absanchors["out1"]
    out2 = ic.absanchors["out2"]
    d += elm.Ground().at(ic.absanchors["gnd"])
    # the battery feeds the bridge's high sides, as in the netlist (S1, S3);
    # on the board that feed is VBAT_EGR, from pin 06 through its own FET
    d += elm.Line().down().at(ic.absanchors["vbat"]).length(1.0)
    d += elm.Dot(open=True).label("VBAT_EGR\n(pin 06)", "bottom")

    # ---- kill-clamp pulldowns on IN1/IN2: the real modelled parts
    # (Rpd=470, kill FET keyed to the supervisor's RESET, same topology
    # supervisor.cir already validated). Drawn in full on IN1 only: IN2's
    # identical branch, dropped from the upper line, ran through IN1's. ----
    k1 = (in1[0] - 2.0, in1[1])
    d += elm.Line().left().at(in1).tox(k1[0])
    d += (kn1 := elm.Dot())
    d += elm.Resistor().down().at(kn1.center).length(1.2).label("Rpd\n470", loc="right")
    d += (kf1 := elm.NFet(bulk=False).right().anchor("drain"))
    d += elm.Ground().at(kf1.source)
    d += elm.Line().down().at(kf1.gate).length(0.5)
    d += elm.Dot(open=True).label("kill (RESET)", "bottom")
    d += elm.Line().left().at(kn1.center).length(1.3)
    d += elm.Dot(open=True).label("MCU pin 59\n(EGR HIGH)", "left")

    d += elm.Line().left().at(in2).tox(kn1.center[0] - 1.3)
    d += elm.Dot(open=True).label("MCU pin 81\n(EGR LOW)", "left")
    d += elm.Label().at((in2[0] - 1.65, in2[1] + 0.15)).label(
        "same Rpd 470 and\nkill FET as IN1", valign="bottom")

    # ---- the motor between OUT1/OUT2, nothing else on those nodes. Until
    # 8 Dec 2026 BATT+ was drawn on OUT1's node, which shorts that output
    # to the battery; the netlist never did (decisions log 56). Built from
    # explicit .tox()/.toy() legs rather than point-to-point lines. ----
    d += elm.Line().right().at(out1).length(1.8)
    d += (m := elm.Motor().right())
    d += elm.Line().right().at(m.end).length(0.8)
    d += (nodeB := elm.Dot())
    d += elm.Line().up().toy(out2[1])
    d += elm.Line().left().tox(out2[0])
    d += elm.Label().at((m.center[0], m.center[1] + 1.0)).label(
        "EGR actuator\nRm 3R / Lm 5mH (INFERRED)")

    # ---- position feedback: not this netlist's own front end ----
    d += elm.Line().down().at((m.center[0], m.center[1] - 0.7)).length(0.5).linestyle("--")
    d += elm.Potentiometer().down().linestyle("--").label(
        "position pot\n(pin 37)", loc="bottom")
    d += elm.Line().down().length(0.4).linestyle("--")
    d += elm.Dot(open=True).linestyle("--").label(
        "to pin 37's 100k/160k input", "right")

    d += elm.Label().at((-3.6, -6.0)).label(
        "The bridge block stands for the board's two AUIRS2184S drivers and four\n"
        "100 V FETs, which the netlist models as four switches with body diodes.\n"
        "Dashed: the position pot, a real part but not this netlist's element. Its\n"
        "loading of the 100k/160k input is 0.24 % of full scale at worst.",
        halign="left", valign="top")
    return "EGR actuator H-bridge -- pins 59 / 81, position feedback pin 37"


def emi_filter(d):
    """Power chain, after the fuse -- CISPR 25 differential input filter.
    On the board the order is pin 04 -> F101 5 A -> this filter -> TVS
    (hw/gen_sheet_power_input.py). Values are the netlist's elements: C1
    4.4u (two 2.2u parts; the netlist's header still says 4.7 uF), Lf
    0.47u (Wurth 744314047) with the sheet's 120R across it."""
    d += elm.Dot(open=True).label("pin 04\nvia F101 5 A", "left")
    d += elm.Line().right().length(0.5)
    d += elm.Inductor2().right().label("L1\n22u")
    d += (n1 := elm.Dot())
    d += elm.Inductor2().right().at(n1.center).label("Lf 0.47u\nwith Rf 120R across")
    d += (n2 := elm.Dot())
    d += elm.Line().right().length(3.4)
    d += elm.Dot(open=True).label("to TVS stage", "right")

    d += elm.Capacitor().down().at(n1.center).label("C1\n2 x 2.2u")
    d += elm.Ground()

    d.push()
    d += elm.Capacitor().down().at(n2.center).label("C2\n100n")
    d += elm.Ground()
    d.pop()

    # The damper branch sits well clear of C2: at 1.2 of pitch its label
    # landed on top of C2's, which is how the first render came out.
    d += elm.Line().right().at(n2.center).length(2.2)
    d += elm.Dot()
    d += elm.Capacitor().down().label("Cd\n1u")
    d += elm.Resistor().down().label("Rd\n2R2")
    d += elm.Ground()
    return "EMI input filter -- CISPR 25, differential mode"


def reverse_battery(d):
    """Power chain, after the TVS -- Q1, a P-FET with a passive gate, as
    hw/gen_sheet_power_input.py draws it since 22 Sep 2026: drain to the
    battery side, source to the load, 47k from gate to ground, a 12 V zener
    from gate (anode) to source (cathode). Vgs = -V(load), so it conducts
    whenever the load side is positive and turns off when that side is
    pulled to zero -- the switch model reverse_battery.cir runs (path B,
    against a Schottky). There is no controller IC: this node swings from
    +73.3 V (pulse 2a) to -47.8 V (pulse 1), and none checked spans both
    (LM74700-Q1 to +65 V, LM5050-1-Q1 from -0.3 V). An earlier version of
    this drawing showed a controller; the board never had one."""
    d += elm.Dot(open=True).label("from TVS\nstage", "left")
    d += elm.Line().right().length(1.0)
    # theta(-90) anchored at the drain: drain left, source right, gate below.
    d += (q := elm.PFet(bulk=False).theta(-90).anchor("drain"))
    d += elm.Line().right().at(q.source).length(1.4)
    d += (s := elm.Dot())
    d += elm.Line().right().length(1.4)
    d += elm.Dot(open=True).label("to buck VIN\n(VBAT_PROT)", "right")
    d += elm.Label().at((q.center[0], q.source[1] + 0.75)).label("Q1  SQD50P08-25L")

    d += elm.Line().down().at(q.gate).length(0.8)
    d += (g := elm.Dot())
    d += elm.Resistor().down().at(g.center).label("47k", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(g.center).tox(s.center)
    d += elm.Zener().up().toy(s.center).label("12 V", loc="bottom")

    d += elm.Label().at((-1.6, -6.2)).label(
        "On whenever the load side is positive, off when it is pulled to zero.\n"
        "No controller IC spans this node's +73.3 V to -47.8 V swing.\n"
        "Drop 24 mV at 3 A, against a Schottky's 0.47 V; a reversed\n"
        "battery (-14 V) is blocked.",
        halign="left", valign="top")
    return "Reverse-battery protection -- passive P-FET, not a Schottky"


def buck_preregulator(d):
    """Power chain stage 4 -- synchronous buck, 6-40 V to 5 V."""
    d += elm.Dot(open=True).label("VIN\n6-40 V", "left")
    d += elm.Line().right().length(0.5)
    d += (top := elm.Dot())
    d += (hs := elm.Switch().down())
    d += (sw := elm.Dot())
    d += (ls := elm.Switch().down())
    d += elm.Ground()

    # Placed by coordinate: loc= on a rotated element lands unpredictably,
    # and here it put "high side" straight through the VIN terminal label.
    d += elm.Label().at((hs.center[0] + 1.15, hs.center[1])).label("high side")
    d += elm.Label().at((ls.center[0] + 1.15, ls.center[1])).label("low side")
    d += elm.Label().at((sw.center[0] - 0.75, sw.center[1] + 0.3)).label("SW")

    d += elm.Inductor2().right().at(sw.center).label("L 33u")
    d += (out := elm.Dot())
    d += elm.Line().right().length(1.2)
    d += elm.Dot(open=True).label("5V_MAIN", "right")

    d += elm.Capacitor().down().at(out.center).label("Cout\n47u / 10m")
    d += elm.Ground()

    d += elm.Label().at((top.center[0] + 2.0, top.center[1] + 1.0)).label(
        "400 kHz -- above CISPR 25's 150 kHz band start")
    return "Buck pre-regulator -- 6-40 V to 5 V at 400 kHz"


def sensor_rail(d):
    """5V_SENSOR -- one tracker per group behind an overvoltage cut-off."""
    d += elm.Dot(open=True).label("VBAT_PROT", "left")
    d += elm.Line().right().length(0.5)
    d += (q := elm.Switch().right())
    d += elm.Label().at((q.center[0], q.center[1] + 0.7)).label(
        "Q201 + TPS48110-Q1\nopens above 40.5-42.1 V")
    d += (vs := elm.Dot())
    d += elm.Label().at((vs.center[0], vs.center[1] + 0.45)).label("VSNS")
    d += elm.Capacitor(polar=True).down().at(vs.center).label("47u 63V\nhold-up (HXC)")
    d += elm.Ground()
    d += elm.Line().right().at(vs.center).length(7.6)

    # 3.6 of pitch, because the captions are wider than the branches.
    for i, (name, pins) in enumerate((
            ("group A", "rail P -- pin 08"),
            ("group B", "boost + coolant -- 34"),
            ("group C", "EGR + oil -- 36"))):
        x = vs.center[0] + 1.6 + 3.6 * i
        d += elm.Line().down().at((x, vs.center[1])).length(0.4)
        d += (u := elm.Resistor().down())
        d += elm.Label().at((u.center[0] + 1.45, u.center[1])).label(
            "TPS7B4253\ntracks 5V_MAIN")
        d += elm.Line().down().length(0.4)
        d += elm.Dot(open=True).label(f"{name}\n{pins}", "bottom")
    return "5V_SENSOR -- a fault stays in its own group, and 73 V stays out"


def mcu_pdn(d):
    """Power chain stages 6-7 -- the 3V3_MCU decoupling network."""
    d += elm.Dot(open=True).label("5V_MAIN", "left")
    d += elm.Line().right().length(0.5)
    d += elm.Resistor().right().label("LDO\n5 V -> 3V3")
    d += (rail := elm.Dot().label("3V3_MCU", "top"))
    d += elm.Line().right().length(3.2)
    d += elm.Dot(open=True).label("S32K148\nVDD pins", "right")

    d += elm.Capacitor().down().at(rail.center).label("Cbulk 150u\n+ 22m series")
    d += elm.Ground()

    d.push()
    d += elm.Line().right().at(rail.center).length(1.6)
    d += elm.Dot()
    d += elm.Capacitor().down().label("10 x 100n\nat the pins")
    d += elm.Ground()
    d.pop()

    d += elm.Label().at((rail.center[0] + 1.0, rail.center[1] - 3.0)).label(
        "bulk ESR damps the 68 kHz peak -- low-ESR here makes it worse")
    return "3V3_MCU power distribution -- target 100 mOhm"


def vr_conditioner(d):
    """Crank speed input -- pins 52 / 74 / 30. Drawn as vr_conditioner.cir
    models it (Rsr 1k, Rlr 100k, a hysteretic switch at 0 V, +/-0.2 V).
    The note gives the board's parts from hw/gen_sheet_speed_inputs.py,
    which the block's later checks (DG-6-K amplitude, the +/-198 mV
    window, clamp current) are computed with."""
    d += elm.Dot(open=True).label("VR +\npin 52", "left")
    d += elm.Line().right().length(0.5)
    d += elm.Resistor().right().label("R1 1k")
    d += (n := elm.Dot())
    d += elm.Line().right().length(1.6)
    d += (cmp := elm.Dot())
    d += elm.Line().right().length(1.4)
    d += elm.Dot(open=True).label("MCU capture\nPTB2 / FTM1_CH0", "right")

    d += elm.Resistor().down().at(n.center).label("R2\n100k")
    d += elm.Ground()

    d += elm.Label().at((cmp.center[0] - 0.3, cmp.center[1] + 0.45)).label(
        "comparator, threshold 0 V, hysteresis +/-0.2 V", halign="left", valign="bottom")
    d += elm.Line().down().at(cmp.center).length(0.8)
    d += elm.Dot(open=True).label("VR -\npin 74", "bottom")
    d += elm.Label().at((-1.6, -4.4)).label(
        "Drawn as the netlist models it. On the board (TLV3201-Q1 comparator):\n"
        "4.7k, 1 nF and a BAV199-Q clamp per leg, both legs 100k to a mid-rail\n"
        "bias, 33k from the output back to IN+ (+/-198 mV), SMAJ48CA across the pair.\n"
        "DG-6-K sensor: 45 V at 1500 rpm; cranking at 150 rpm, widest gap, 0.51 V:\n"
        "2.6x the window.",
        halign="left", valign="top")
    return "Crank VR conditioner -- zero-cross, not a fixed threshold"


def cam_frontend(d):
    """ECU pins 45/46/44 -- cam Hall sensor, open-collector, into
    PTB3/FTM1_CH1. Drawn as network B (the transient/switching network):
    R1/R2/C1, the BAV199-Q clamp (D1/D2) and Rpc 1k are the same values as
    sensor_ratiometric.cir's own front end, with the sensor's open-collector
    output (S1, a switch to ground) in place of an analog source. The node
    is the harness line, pin 46. D1/D2 replaced a 3.3 V zener (LOWV-CLAMP)."""
    d += elm.Dot(open=True).label("5V_SENSOR\npin 45", "left")
    d += elm.Line().right().length(0.6)
    d += elm.Resistor().right().label("R1\n10k")
    d += (pin46 := elm.Dot().label("pin 46", "top"))
    d += elm.Line().right().length(1.6)
    d += (node := elm.Dot())

    d += elm.Resistor().down().at(node.center).length(1.6).label("R2\n16k",
                                                                   loc="bottom")
    d += elm.Ground()

    d += elm.Line().right().at(node.center).length(1.6)
    d += (n2 := elm.Dot())
    d += elm.Capacitor().down().at(n2.center).label("C1\n22n", loc="bottom")
    d += elm.Ground()

    d += elm.Line().right().at(n2.center).length(1.8)
    d += (n3 := elm.Dot())
    d += elm.Diode().up().at(n3.center).label("D1", loc="bottom")
    d += elm.Vdd().label("3V3_MCU")
    d += elm.Diode().down().at(n3.center).reverse().label("D2", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n3.center).length(0.6)
    d += elm.Resistor().right().label("Rpc\n1k")
    d += elm.Dot(open=True).label("MCU capture\nPTB3 / FTM1_CH1", "right")

    # The sensor itself: open-collector to ground, hanging from its own
    # pin-46 node between R1 and R2. (It used to branch 2.2 units left of
    # the R2 node, which ran its wire back along R1 and drew R1 shorted.)
    # It IS a real netlist element (S1/HALLSW), not a dashed/undrawn part,
    # so it is drawn solid.
    hall_x = pin46.center[0]
    d += elm.Line().down().at(pin46.center).length(1.0)
    d += (sw := elm.Switch().down())
    d += elm.Line().down().length(0.8)
    d += elm.Dot(open=True).label("pin 44, sensor gnd", "bottom")
    # loc= on this rotated element lands unpredictably (this file's own
    # trap, worked around everywhere else here too) -- explicit
    # coordinate, clear of both the switch glyph and the pin-44 label.
    d += elm.Label().at((sw.center[0] - 2.6, sw.center[1])).label(
        "Hall sensor\n(open collector)")

    d += elm.Label().at((hall_x - 4.4, node.center[1] - 5.6)).label(
        "R1/R2/C1, D1/D2 and Rpc: sensor_ratiometric.cir's values -- same divider\n"
        "ratio, same filter corner, same clamp tail. Pin 46 is not 5 V tolerant on\n"
        "this MCU (S32K1xx datasheet: VIH max = VDD + 0.3 V), so the 5 V pull-up\n"
        "is divided into the 3.3 V domain before PTB3, as every 5 V-rail input is.",
        halign="left", valign="top")
    return "Cam signal front-end -- pins 45 / 46 / 44"


def sensor_differential(d):
    """Shared sensor ground on pin 34 -- single-ended divider plus a
    differential front end, both reading the boost sensor's output (sa),
    against two different references. This redraws the block: the
    previous version drew two resistor dividers joined by a plain wire,
    which matched neither the netlist nor any plausible physical circuit
    (see the 2026-09-18 schematic-drift report).

    sensor_differential.cir models ONE divider (R1/R2, 10k/16k, identical
    to sensor_ratiometric's -- single-ended, referenced to ECU ground),
    kept as the comparison, plus a behavioral block (Bd) for the part the
    board uses on pins 41 and 80: TI INA592 in its native G = 1/2, with
    the datasheet's 88 dB minimum CMRR (SBOS914F), chosen 22 Sep 2026.
    Before that Bd was a 16/26 gain with an 80 dB figure and no part
    chosen. Drawn as a generic op-amp symbol: the INA592's gain resistors
    are inside the chip.

    Rg (gs to ECU ground) is the netlist's actual subject: the shared
    harness + connector resistance in pin 34's return path, swept
    0.01-2 ohm by the check. It is a real, modelled part and is drawn
    solid. Ib (0 to gs, 20 mA) is also a real, modelled netlist element,
    but it is NOT drawn: it doesn't stand for a part of this front end at
    all, it's a stimulus representing the coolant sensor's own return
    current, injected into gs because the two channels share splice V3.
    The dashed convention is for a real part the netlist omits; Ib is the
    opposite (a modelled element that isn't a part here), so dashing it
    would claim the wrong thing about it. Captioned instead, the same way
    the previous drawing captioned it."""
    d += (sa := elm.Dot(open=True).label("SENSOR OUT\npin 41 (sa)", "left"))
    d += elm.Line().right().length(0.6)
    d += elm.Resistor().right().label("R1\n10k")
    d += (nse := elm.Dot())
    d += elm.Line().right().length(1.2)
    d += elm.Dot(open=True).label("single-ended\n(comparison)", "right")
    d += elm.Resistor().down().at(nse.center).length(2.2).label("R2\n16k", loc="bottom")
    d += elm.Ground()

    d += (gs := elm.Dot(open=True).label("SENSOR GND\npin 34, shared (gs)", "left")
          .at((-3.2, -4.0)))
    d += elm.Line().right().at(gs.center).length(1.8)
    d += (gtap := elm.Dot())
    d += elm.Resistor().down().length(2.0).label(
        "Rg\nharness + contacts\n(swept 0.01-2 ohm)", loc="bottom")
    d += elm.Ground()
    d += elm.Label().at((gs.center[0] + 0.3, gs.center[1] - 3.8)).label(
        "Not drawn: Ib (netlist, 20 mA into gs) -- the coolant sensor's\n"
        "own return current, sharing this ground via splice V3. It is\n"
        "what moves gs; Rg is what decides how far it moves.")

    # The amp points right, with schemdraw's own signs: in1 is the
    # inverting input (upper), in2 the non-inverting one (lower). The
    # sensor (sa) goes to in2 and the shared ground (gs) to in1 -- the
    # wrong way round inverts the measurement. gs's wire runs above the
    # top of sa's, so the two never cross. (An earlier version let the
    # amp inherit "down": its inputs sat on the triangle's top edge and
    # both wires ran along that edge, so neither input could be read.)
    d += (amp := elm.Opamp().right().anchor("in2").at((1.6, 3.0)))
    d += elm.Line().up().at(sa.center).toy(amp.absanchors["in2"][1])
    d += elm.Line().right().tox(amp.absanchors["in2"][0])
    d += elm.Line().up().at(gs.center).toy(amp.absanchors["in1"][1])
    d += elm.Line().right().tox(amp.absanchors["in1"][0])
    d += elm.Line().right().at(amp.absanchors["out"]).length(1.2)
    d += elm.Dot(open=True).label("MCU ADC\n(the board's path)", "right")
    d += elm.Label().at((amp.absanchors["center"][0], amp.absanchors["center"][1] + 1.7)).label(
        "INA592 -- netlist's Bd: gain 1/2, CMRR 88 dB\n"
        "minimum (TI SBOS914F), on pins 41 and 80")
    return "Differential sensor front-end -- rejects shared-ground offset"


def boost_converter(d):
    """Injector boost rail and its reservoir. L, D and the switch are
    drawn because the converter physically has them, but the netlist below
    is charge-balance only -- a current source standing in for all three
    (see the RESULT NOTE), so all three are dashed."""
    d += elm.Dot(open=True).label("VBAT_INJ\n(pin 04)", "left")
    d += elm.Line().right().length(0.5)
    d += elm.Inductor2().right().linestyle("--").label("L")
    d += (sw := elm.Dot())
    d += elm.Diode().right().linestyle("--").label("D")
    d += (rail := elm.Dot().label("~100 V", "top"))
    d += elm.Line().right().length(1.5)
    d += elm.Dot(open=True).label("injector high side\npins 03 / 05", "right")

    d += elm.Switch().down().at(sw.center).linestyle("--")
    # loc= on this rotated element lands on top of the caption below --
    # pre-existing collision (the trap this file's other diodes/switches
    # already work around), fixed here rather than carried forward.
    d += elm.Label().at((sw.center[0] - 1.35, sw.center[1] - 1.0)).label(
        "boost\nswitch")
    d += elm.Ground()

    d += elm.Capacitor().down().at(rail.center).label("Cres 41u\n2x82u 80V series", loc="bottom")
    d += elm.Ground()

    d += elm.Label().at((sw.center[0] - 2.4, sw.center[1] - 4.2)).label(
        "reservoir supplies the 38 us peak phase only --\n"
        "hold current comes from the battery, 29x the charge",
        halign="left", valign="top")
    return "Injector boost rail -- the reservoir does the work"


def ntc_frontend(d):
    """A bare NTC, ECU pins 79 (charge air, in the boost sensor) and 33
    (coolant), drawn as built (hw/gen_sheet_sensors_analog.py, ntc_channel):
    2.49k 0.1 % from 5V_SENSOR_A, then 100k/160k into the same 22 nF /
    BAV199-Q / 1k tail as every analog channel. U2 was answered on
    22 Nov 2026 (decisions log 33): the element is a bare NTC.

    ntc_frontend.cir compares a 2.2k divider with a 100 uA source; its
    "as built" checks in run_sim.py use the 2.49k and the 260k load. The
    100k/160k is not an INA592 because the INA592's input would load the
    NTC with 18k +/-20 %."""
    d += elm.Dot(open=True).label("5V_SENSOR_A", "left")
    d += elm.Line().right().length(0.5)
    d += elm.Resistor().right().label("Rpu\n2.49k")
    d += (n := elm.Dot().label("pin 79 / 33", "top"))
    d += elm.Thermistor().down().at(n.center).label("NTC\n2.5k at 25 C", loc="bottom")
    d += elm.Line().down().length(0.3)
    d += elm.Dot(open=True).label("pin 34, sensor gnd", "bottom")

    d += elm.Line().right().at(n.center).length(0.5)
    d += elm.Resistor().right().label("100k")
    d += (n2 := elm.Dot())
    d += elm.Resistor().down().at(n2.center).label("160k", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n2.center).length(1.6)
    d += (n3 := elm.Dot())
    d += elm.Capacitor().down().at(n3.center).label("22n", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n3.center).length(1.6)
    d += (n4 := elm.Dot())
    d += elm.Diode().up().at(n4.center).label("BAV199", loc="bottom")
    d += elm.Vdd().label("3V3_MCU")
    d += elm.Diode().down().at(n4.center).reverse()
    d += elm.Ground()
    d += elm.Line().right().at(n4.center).length(0.6)
    d += elm.Resistor().right().label("1k")
    d += elm.Dot(open=True).label("MCU ADC", "right")

    d += elm.Label().at((-1.6, -4.9)).label(
        "A divider, not a current source: 88R (150 C) to 59k (-40 C) is 670:1, and a\n"
        "100 uA source would need 5.9 V at -40 C. The netlist studies a 2.2k pull-up;\n"
        "as built 2.49k and a 260k load the firmware takes out exactly. An open sensor\n"
        "reads 4.95 V and the coldest real one 4.71 V, either side of the 4.8 V limit.",
        halign="left", valign="top")
    return "NTC temperature front-end -- pins 79 and 33, as built"


def metering_unit_pwm(d):
    """Fuel metering unit driver -- ECU pin 88 is the valve's return, the
    FET's drain. The valve's other pin is on the main-relay line (Bosch
    terminal diagram; the netlist's header still says fused battery, 8F1,
    from the harness drawing). On the board (hw/gen_sheet_metering_egr.py)
    the freewheel diode's cathode goes to VBAT_PROT, the FET is an
    IPD90N10S4-06 and a 50 mR shunt with an INA181A1 measures the current
    the closed loop holds."""
    # The supply comes in from above, so the freewheel branch's top wire
    # does not run through its terminal (an earlier layout put the open
    # dot on that wire).
    d += (top := elm.Dot())
    d += elm.Line().up().at(top.center).length(0.8)
    d += elm.Dot(open=True).label("13.5 V, main-relay line (87)", "top")
    d += elm.Inductor().down().at(top.center)
    d += (drain := elm.Dot())
    d += elm.Label().at((top.center[0] + 0.45, top.center[1] - 1.5)).label(
        "metering unit\n3.75R nom., L unmeasured", halign="left")

    d += elm.Line().left().at(top.center).length(1.8)
    d += elm.Diode().down().reverse().label("D1 freewheel\n(to VBAT_PROT\non the board)", loc="left")
    d += elm.Line().right().tox(drain.center)

    d += elm.Line().right().at(drain.center).length(2.6)
    d += elm.Dot(open=True).label("pin 88", "right")

    d += (q := elm.NFet(bulk=False).at(drain.center).anchor("drain"))
    d += elm.Line().down().at(q.source).length(0.3)
    d += (sense := elm.Dot())
    d += elm.Resistor().down().label("R_sense\n50m")
    d += elm.Ground()
    d += elm.Line().right().at(q.gate).length(0.7).label(
        "MU_PWM from the MCU", loc="right")
    return "Fuel metering unit driver -- pin 88, low-side PWM"


def can_termination(d):
    """CAN split termination, both channels."""
    d += elm.Dot(open=True).label("CAN H\nyellow", "left")
    d += elm.Line().right().length(0.6)
    d += (h := elm.Dot())
    d += elm.Line().right().length(1.8)
    d += elm.Dot(open=True).label("transceiver", "right")

    d += elm.Resistor().down().at(h.center).label("60R", loc="left")
    d += (mid := elm.Dot().label("split", "right"))
    d += elm.Resistor().down().label("60R", loc="left")
    d += (l := elm.Dot())
    d += elm.Line().right().length(1.8)
    d += elm.Dot(open=True).label("transceiver", "right")
    d += elm.Line().left().at(l.center).length(0.6)
    d += elm.Dot(open=True).label("CAN L\ngreen", "left")

    d += elm.Line().right().at(mid.center).length(1.2)
    d += elm.Dot()
    d += elm.Capacitor().down().label("4n7")
    d += elm.Ground()
    d += elm.Label().at((mid.center[0] + 1.0, mid.center[1] - 2.4)).label(
        "120R differential either way -- the cap is what\n"
        "gives common-mode noise somewhere to go")
    return "CAN split termination -- 120R differential, low-Z common mode"


def supervisor(d):
    """Fail-safe kill path -- watches 3V3_MCU, RESET drives (through one
    inverting stage) a kill FET at each protected gate, in parallel with
    a standing 10k Rgs pulldown. Research memo 11's Recommendation.

    The supervisor's comparator + open-drain RESET stage is drawn as one
    Ic block (elm.Ic) rather than four separate primitives -- what the
    netlist's SWK switch model actually captures is the KILL FET alone
    conducting once RESET has already commanded it on, not a claim that
    the comparator/RESET/inverter chain adds zero delay (see the
    netlist's header). The inverting stage and the driver + protected
    FET are drawn dashed: real parts on the board, not their own
    netlist elements here.

    One gate node is drawn -- the mechanism is identical at all six
    protected gates (pin 88 metering, 73/07/29 injector low side, 03/05
    injector bank high side).

    Two traps this file's own comments already name, both hit while
    building this one: elements inherit the PREVIOUS element's
    direction (the NFet silently rotated 90 degrees until `.right()`
    was added explicitly -- the same class of bug sensor_differential's
    docstring already warns about for the op-amp's sign glyphs); and
    two nodes placed with nearly-cancelling offsets landed on top of
    each other (the kill FET's drain ended up almost exactly under the
    RESET_b node the first time) -- avoided here by choosing offsets
    that keep every branch's column visibly separate rather than by
    coincidence."""
    ic = elm.Ic(
        pins=[
            elm.IcPin(name="SENSE", side="left", anchorname="sense"),
            elm.IcPin(name="GND", side="bottom", anchorname="gnd"),
            elm.IcPin(name="RESET", side="right", anchorname="reset"),
        ],
        size=(3.0, 2.2),
    ).label("supervisor\nTPS3850-class", "top")
    d += ic
    sense = ic.absanchors["sense"]
    reset = ic.absanchors["reset"]
    gndp = ic.absanchors["gnd"]
    d += elm.Ground().at(gndp)

    RAILY = sense[1] + 4.0
    r1 = (reset[0] + 1.3, reset[1])
    r2 = (r1[0] + 3.0, r1[1])

    # ---- monitored rail + open-drain pull-up ----
    d += elm.Line().up().at(sense).toy(RAILY)
    d += elm.Line().left().length(0.8)
    d += elm.Dot(open=True).label("3V3_MCU", "left")
    d += elm.Line().right().at((sense[0], RAILY)).tox(r1[0])
    d += elm.Resistor().up().at(r1).toy(RAILY).label("pull-up", loc="right")

    # ---- RESET_b junction ----
    d += elm.Line().right().at(reset).tox(r1[0])
    d += (r1dot := elm.Dot())
    d += elm.Label().at((r1dot.center[0] - 0.7, r1dot.center[1] - 0.55)).label(
        "RESET_b")

    # ---- also feeds the S32K148's own RESET_B pin, conventionally ----
    d += elm.Line().right().at(r1).tox(r2[0])
    d += elm.Dot()
    d += elm.Line().right().length(0.8)
    d += elm.Dot(open=True).label("to S32K148\nRESET_B", "right")

    # ---- through one inverting stage (dashed -- real part, not its own
    # netlist element here) into the kill FET's gate ----
    kg = (r2[0], r2[1] - 2.2)
    d += elm.Line().down().at(r2).toy(kg[1]).linestyle("--")
    d += elm.Label().at((r2[0] + 0.15, (r2[1] + kg[1]) / 2)).label("inv.")

    q = elm.NFet(bulk=False).right().at(kg).anchor("gate")
    d += q
    d += elm.Ground().at(q.source)
    d += elm.Dot().at(q.drain)

    # riser straight up from the drain -- nothing else may share this column
    gtop = (q.drain[0], RAILY - 0.8)
    d += elm.Line().up().at(q.drain).toy(gtop[1])
    d += elm.Dot(open=True)
    d += elm.Label().at((gtop[0] - 0.25, gtop[1] - 0.55)).label("gate node")

    # jog right off the riser before dropping into Rgs, so Rgs's own
    # ground symbol never lands back on the drain/source column above
    rgs_top = (gtop[0] + 1.6, gtop[1] - 0.6)
    d += elm.Line().at(gtop).to(rgs_top)
    d += elm.Resistor().down().length(1.4).label("Rgs\n10k", loc="right")
    d += elm.Ground()

    # dashed stub to the undrawn driver + protected FET, off the riser
    # itself, routed up first so it clears the Rgs jog below it
    d += elm.Line().up().at(gtop).length(0.7)
    d += elm.Line().right().length(1.8).linestyle("--")
    d += elm.Dot(open=True).linestyle("--").label("driver + FET", "right")

    d += elm.Label().at((0.0, -2.7)).label(
        "gate node drawn once -- identical kill FET + Rgs sit at all six\n"
        "protected gates: pin 88 (metering), 73/07/29 (injector low side),\n"
        "03/05 (injector bank high side). \"inv.\" and \"driver + FET\" are\n"
        "on the board but not their own netlist elements here -- claim 3's\n"
        "FAIL (see RESULT NOTE) is about Rgs, drawn and modelled as 10k.")
    return "Supervisor -- fail-safe kill path, watches 3V3_MCU"


def power_path(d):
    """Pins 04 / 06 -- power_path.cir. Each feed its own: TVS, then a
    reverse-battery P-FET with a passive gate (47k to ground, 12 V zener
    gate-to-source), then a Schottky backstop. Drawn once: pin 06 into
    VBAT_EGR; pin 04 into VBAT_INJ is the same chain."""
    d += elm.Dot(open=True).at((0, 0)).label("pin 06\nV_V_BAT_2R\n(10 A fuse)", "left")
    d += elm.Line().right().length(1.0)
    d += (n1 := elm.Dot())
    d += elm.Zener().down().at(n1.center).label("TVS", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n1.center).length(0.8)
    d += (q := dsp.Box(w=4.2, h=1.8).anchor("W").label(
        "reverse-battery P-FET\nSQM120P10, -100 V\ngate: 47k to GND,\n12 V zener gate-source"))
    d += elm.Line().right().at(q.E).length(0.8)
    d += (n3 := elm.Dot())
    d += elm.Schottky().down().at(n3.center).reverse().label("Schottky\nbackstop", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(n3.center).length(1.2)
    d += elm.Dot(open=True).label("VBAT_EGR\n(EGR bridge,\n6.4 A stall)", "right")
    d += elm.Label().at((q.center[0], q.center[1] - 4.6)).label(
        "pin 04 -> VBAT_INJ: the same chain (injector hold + boost input)")
    return "Power path -- pins 04 and 06, each its own reverse FET"


def feed_emi(d):
    """VBAT_INJ / VBAT_EGR input filter -- feed_emi.cir: 2 x 2.2 uF, 10 uH
    (XAL1510-103), 2 x 82 uF HXC, and two dampers (0.68 ohm + 82 uF) so
    the negative resistance of the constant-power loads cannot ring it."""
    d += elm.Dot(open=True).label("from the\nreverse FET", "left")
    d += elm.Line().right().length(0.6)
    d += (a := elm.Dot())
    d += elm.Capacitor().down().at(a.center).label("2 x 2.2 uF", loc="bottom")
    d += elm.Ground()
    d += elm.Inductor2().right().at(a.center).label("10 uH\nXAL1510-103", loc="top")
    d += (b := elm.Dot())
    d += elm.Capacitor().down().at(b.center).label("2 x 82 uF\nHXC 80 V", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(b.center).length(2.2)
    d += (c := elm.Dot())
    d += elm.Resistor().down().at(c.center).label("0.68R", loc="right")
    d += elm.Capacitor().down().label("82 uF", loc="right")
    d += elm.Ground()
    d += elm.Line().right().at(c.center).length(2.2)
    d += (e := elm.Dot())
    d += elm.Resistor().down().at(e.center).label("0.68R", loc="right")
    d += elm.Capacitor().down().label("82 uF", loc="right")
    d += elm.Ground()
    d += elm.Line().right().at(e.center).length(1.0)
    d += elm.Dot(open=True).label("VBAT_INJ /\nVBAT_EGR", "right")
    return "Feed filters -- CISPR 25 Class 5 on pins 04 and 06"


def boost_ovp(d):
    """Boost overvoltage cutoff -- boost_ovp.cir. If FB's divider opens
    the controller runs flat out; a 110 V zener into DIS/EN through
    470 / 470 shuts it down. The MCU can shut it too (BOOST_DIS)."""
    d += elm.Dot(open=True).label("BOOST_100V", "left")
    d += elm.Line().right().length(0.6)
    d += elm.Zener().right().reverse().label("110 V\nBZG03C110", loc="top")
    d += elm.Resistor().right().label("470", loc="top")
    d += (en := elm.Dot())
    d += elm.Resistor().down().at(en.center).label("470", loc="top")
    d += elm.Ground()
    d += elm.Line().right().at(en.center).length(1.4)
    d += (z := elm.Dot())
    d += elm.Zener().down().at(z.center).reverse().label("5.1 V", loc="right")
    d += elm.Ground()
    d += elm.Line().right().at(z.center).length(1.4)
    d += elm.Dot(open=True).label("TPS40210 DIS/EN\n(0.7-1.3 V: off)", "right")
    d += elm.Line().up().at(en.center).length(1.4)
    d += elm.Schottky().left().reverse().label("BAT54Q", loc="top")
    d += elm.Resistor().left().label("100", loc="top")
    d += elm.Dot(open=True).label("MCU\nBOOST_DIS", "left")
    return "Boost overvoltage cutoff -- the rail cannot run away"


def stop_kill(d):
    """Pin 25, the stop / emergency button, in hardware -- stop_kill.cir.
    Pressed, it grounds the input stage, SW_STOP goes high, Q302 pulls
    Q301's gate down, and Q301 letting go raises GATE_KILL: every
    injector, metering and EGR gate drops. ~RESET stays up."""
    d += elm.Dot(open=True).at((0, 0)).label("pin 25\n(to term. 31\nwhen pressed)", "left")
    d += elm.Line().right().length(0.8)
    d += (bx := dsp.Box(w=3.6, h=1.8).anchor("W").label("input stage\nR825-R828, C808\nQ808, inverting"))
    d += elm.Line().right().at(bx.E).length(1.6).label("SW_STOP", loc="top")
    d += (q2 := elm.NFet(bulk=False).reverse().anchor("gate").label("Q302", loc="right", ofst=0.2))
    d += elm.Ground().at(q2.source)
    d += elm.Line().up().at(q2.drain).length(1.2)
    d += (kr := elm.Dot())
    d += elm.Resistor().up().at(kr.center).label("R307\n100k", loc="bottom")
    d += elm.Dot(open=True).label("~RESET\n(10k to 3V3)", "top")
    d += elm.Line().right().at(kr.center).length(2.6)
    d += (q1 := elm.NFet(bulk=False).reverse().anchor("gate").label("Q301", loc="right", ofst=0.2))
    d += elm.Ground().at(q1.source)
    d += elm.Line().up().at(q1.drain).length(1.2)
    d += (gk := elm.Dot())
    d += elm.Resistor().up().at(gk.center).label("R305\n47k", loc="bottom")
    d += elm.Dot(open=True).label("VBAT_PROT", "top")
    d += elm.Line().right().at(gk.center).length(2.0)
    d += (o := elm.Dot())
    d += elm.Zener().down().at(o.center).reverse().label("D301\n12 V", loc="bottom")
    d += elm.Ground()
    d += elm.Line().right().at(o.center).length(1.4)
    d += elm.Dot(open=True).label("GATE_KILL\n(high: every\ngate off)", "right")
    return "Stop kill -- pin 25 stops the engine without the firmware"


BLOCKS = {
    "battery_sense": battery_sense,
    "discrete_input": discrete_input,
    "main_relay": main_relay,
    "sensor_ratiometric": sensor_ratiometric,
    "transient_clamp": transient_clamp,
    "load_dump": load_dump,
    "negative_pulses": negative_pulses,
    "injector_boost": injector_boost,
    "injector_turnoff": injector_turnoff,
    "relay_driver": relay_driver,
    "egr_hbridge": egr_hbridge,
    "emi_filter": emi_filter,
    "reverse_battery": reverse_battery,
    "buck_preregulator": buck_preregulator,
    "sensor_rail": sensor_rail,
    "mcu_pdn": mcu_pdn,
    "vr_conditioner": vr_conditioner,
    "cam_frontend": cam_frontend,
    "sensor_differential": sensor_differential,
    "boost_converter": boost_converter,
    "ntc_frontend": ntc_frontend,
    "metering_unit_pwm": metering_unit_pwm,
    "can_termination": can_termination,
    "supervisor": supervisor,
    "power_path": power_path,
    "feed_emi": feed_emi,
    "boost_ovp": boost_ovp,
    "stop_kill": stop_kill,
}

# schemdraw writes literal black; swap for currentColor so the drawing
# inherits the surrounding text colour and works in either theme.
BLACK = re.compile(r'(stroke|fill)="(#000000|#000|black)"', re.I)


def main():
    for name, fn in BLOCKS.items():
        for ext in ("svg", "png"):
            with schemdraw.Drawing(show=False) as d:
                title = fn(d)
                d.save(str(OUT / f"{name}.{ext}"), dpi=200)
        svg = OUT / f"{name}.svg"
        svg.write_text(BLACK.sub(lambda m: f'{m.group(1)}="currentColor"', svg.read_text()))
        print(f"  {name:<22} {title}")
    print(f"\n{len(BLOCKS)} schematics -> {OUT}")


if __name__ == "__main__":
    main()
