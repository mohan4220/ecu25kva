#!/usr/bin/env python3
"""Simplified circuit pictures for docs/circuits-and-models.md.

Each picture is drawn from the current design (hw/gen_sheet_*.py, the
prototype schematic, firmware/stm32/board.h), simplified: the protection
parts that do not change what the model sees are left out. The parts whose
values the software uses are blue.

    python docs/draw_compare.py docs/img/compare [names...]

schemdraw conventions used here (checked on a test sheet):
  a part drawn down: label loc "top" = its left side, "bottom" = its right
  side; NFet().right() has the drain on top, the gate on the right, and
  .reverse() puts the gate on the left; Opamp().flip() puts IN+ (in2) on top.
"""
import os
import sys

import schemdraw
import schemdraw.elements as elm
import schemdraw.dsp as dsp

BLUE = "#257de0"
GREY = "#555555"
schemdraw.config(lw=1.5, fontsize=11)


def note(d, xy, text):
    d += elm.Label().at(xy).label(text, color=GREY, fontsize=10, halign="left")


def battery(d):
    """pins 04/06 -> 120k/10k -> 22 nF -> ADC (gen_sheet_sensors_analog)."""
    d += elm.Dot(open=True).at((0, 0)).label("pins 04 + 06\n(battery)", loc="left")
    d += elm.Line().right().length(0.8)
    d += elm.Resistor().right().label("120k", loc="top", color=BLUE).color(BLUE)
    d += (n := elm.Dot())
    d += elm.Line().right().length(2.0)
    d += (c := elm.Dot())
    d += elm.Line().right().length(1.6)
    d += elm.Dot(open=True).label("chip ADC\n(V_BAT)", loc="right")
    d += elm.Resistor().down().at(n.center).label("10k", loc="top", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Capacitor().down().at(c.center).label("22 nF", loc="bottom")
    d += elm.Ground()
    note(d, (-0.6, -4.3), "14 V on the battery is 14 × 10/130 = 1.08 V at the chip")


def ntc(d):
    """5V_SENSOR_A -> 2.49k -> pin 33 (NTC to pin 34) -> 100k/160k -> ADC."""
    d += elm.Dot(open=True).at((0, 0)).label("5 V sensor\nsupply", loc="left")
    d += elm.Line().right().length(0.6)
    d += elm.Resistor().right().label("2.49k", loc="top", color=BLUE).color(BLUE)
    d += (n := elm.Dot())
    d += elm.Resistor().right().label("100k", loc="top", color=BLUE).color(BLUE)
    d += (m := elm.Dot())
    d += elm.Line().right().length(2.0)
    d += (c := elm.Dot())
    d += elm.Line().right().length(1.6)
    d += elm.Dot(open=True).label("chip ADC\n(coolant)", loc="right")
    d += elm.Line().down().at(n.center).length(0.8)
    d += elm.Dot(open=True).label("pin 33", loc="left")
    d += elm.Thermistor().down().label("NTC in\nthe engine", loc="bottom")
    d += elm.Dot(open=True).label("pin 34", loc="left")
    d += elm.Line().down().length(0.4)
    d += elm.Ground()
    d += elm.Resistor().down().at(m.center).label("160k", loc="bottom", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Capacitor().down().at(c.center).label("22 nF", loc="bottom")
    d += elm.Ground()


def rail(d):
    """sensor on pins 32/35/08 -> 10k/16k -> ADC (ratiometric channel)."""
    d += (box := dsp.Box(w=2.6, h=2.0).at((0, 0)).anchor("center")
          .label("rail pressure\nsensor\n0.5 to 4.5 V"))
    d += elm.Line().left().at(box.W).length(1.0)
    d += elm.Dot(open=True).label("pin 32\n(5 V)", loc="left")
    d += elm.Line().down().at(box.S).length(0.8)
    d += elm.Dot(open=True).label("pin 08", loc="left")
    d += elm.Line().down().length(0.4)
    d += elm.Ground()
    d += elm.Line().right().at(box.E).length(0.8)
    d += elm.Dot(open=True).label("pin 35", loc="bottom")
    d += elm.Resistor().right().label("10k", loc="top", color=BLUE).color(BLUE)
    d += (n := elm.Dot())
    d += elm.Line().right().length(2.0)
    d += (c := elm.Dot())
    d += elm.Line().right().length(1.6)
    d += elm.Dot(open=True).label("chip ADC\n(rail)", loc="right")
    d += elm.Resistor().down().at(n.center).label("16k", loc="top", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Capacitor().down().at(c.center).label("22 nF", loc="bottom")
    d += elm.Ground()
    note(d, (-2.4, -4.4), "the chip also measures the 5 V supply, so the model can correct for it")


def crank(d):
    """VR coil on 52/74 -> 4.7k each -> TLV3201, 33k positive feedback to IN+."""
    xp = 1.8
    d += elm.Inductor2(loops=3).down().at((0, 0)).length(3).label(
        "crank\nsensor\n(coil)", loc="top")
    d += elm.Line().at((0, 0)).right().length(xp)
    d += elm.Dot(open=True).label("pin 52", loc="top")
    d += elm.Line().right().length(1.0)
    d += (t1 := elm.Dot())
    d += elm.Line().at((0, -3)).right().length(xp)
    d += elm.Dot(open=True).label("pin 74", loc="bottom")
    d += elm.Line().right().length(1.0)
    d += (t2 := elm.Dot())
    d += elm.Zener().at(t1.center).to(t2.center).label("TVS", loc="bottom")
    d += elm.Resistor().right().at(t1.center).label("4.7k", loc="top")
    a = d.here
    d += elm.Resistor().right().at(t2.center).label("4.7k", loc="bottom")
    b = d.here
    xj = a[0] + 0.8
    d += (op := elm.Opamp(leads=True).flip().anchor("in2").at((xj + 1.4, -1.0)).color(BLUE))
    # IN+ : pin 52's leg
    d += elm.Line().at(a).to((xj, a[1]))
    d += elm.Dot().at((xj, a[1]))
    d += elm.Line().at((xj, a[1])).to((xj, op.in2[1]))
    d += elm.Line().at((xj, op.in2[1])).to(op.in2)
    # IN- : pin 74's leg
    d += elm.Line().at(b).to((xj + 0.6, b[1]))
    d += elm.Line().at((xj + 0.6, b[1])).to((xj + 0.6, op.in1[1]))
    d += elm.Line().at((xj + 0.6, op.in1[1])).to(op.in1)
    # output and the 33k back to IN+
    d += elm.Line().right().at(op.out).length(1.0)
    d += (o := elm.Dot())
    d += elm.Line().right().length(1.0)
    d += elm.Dot(open=True).label("chip timer\n(TIM2 capture)", loc="right")
    ytop = 1.3
    d += elm.Line().at((xj, a[1])).to((xj, ytop))
    d += elm.Resistor().at((xj, ytop)).to((o.center[0], ytop)).label(
        "33k", loc="top", color=BLUE).color(BLUE)
    d += elm.Line().at((o.center[0], ytop)).to(o.center)
    d += elm.Label().at((op.center[0], op.center[1] - 1.6)).label(
        "comparator\nTLV3201", color=BLUE, fontsize=10)
    note(d, (-0.6, -4.5),
         "both legs are also held at 1.65 V through 100k each (not drawn)."
         "\nThe 33k feeds the output back to IN+: a ±0.2 V window, so noise cannot make false teeth")


def metering(d):
    """valve coil on pin 88 (feed: main-relay line) -> low-side FET -> 50 mOhm -> INA181 x20."""
    d += elm.Dot(open=True).at((0, 0)).label("12 V from the\nmain relay", loc="left")
    d += elm.Line().right().length(2.0)
    d += (k := elm.Dot())
    d += elm.Line().right().length(2.0)
    d += elm.Inductor2(loops=3).down().length(3).label(
        "metering valve\ncoil (in the pump)", loc="bottom")
    d += (p88 := elm.Dot(open=True).label("pin 88", loc="right"))
    d += elm.Diode().at(k.center).down().length(3).reverse().label("freewheel\ndiode", loc="top")
    d += elm.Line().right().tox(p88.center)
    d += elm.Line().down().at(p88.center).length(0.6)
    d += (q := elm.NFet(bulk=False).right().reverse().anchor("drain"))
    d += elm.Line().left().at(q.gate).length(0.8)
    d += (drv := dsp.Box(w=1.9, h=0.9).anchor("E").label("gate\ndriver"))
    d += elm.Line().left().at(drv.W).length(0.8)
    d += elm.Dot(open=True).label("PWM from the chip\n(TIM20, 1 kHz)", loc="left")
    d += elm.Line().down().at(q.source).length(0.6)
    d += (s := elm.Dot())
    d += elm.Resistor().down().label("50 mΩ", loc="top", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Line().right().at(s.center).length(1.4)
    d += (amp := dsp.Box(w=1.6, h=1.0).anchor("W").label("INA181\n× 20").color(BLUE))
    d += elm.Line().right().at(amp.E).length(0.8)
    d += elm.Dot(open=True).label("chip ADC\n(valve current)", loc="right")
    note(d, (s.center[0] + 0.6, s.center[1] - 2.4), "50 mΩ × 20 = 1 V per amp")


def injector(d):
    """bank 1: boost and battery high sides, freewheel, coil, low side, 5 mOhm + INA181."""
    d += (boost := dsp.Box(w=2.4, h=1.0).at((0, 0)).anchor("center").label("boost\n≈100 V"))
    d += elm.Line().right().at(boost.E).length(0.7)
    d += (hs1 := dsp.Box(w=1.8, h=1.0).anchor("W").label("high side\n(peak)"))
    d += elm.Line().right().at(hs1.E).length(0.8)
    d += (node := elm.Dot())
    d += elm.Line().right().length(0.8)
    d += elm.Dot(open=True).label("pin 03", loc="top")
    d += elm.Inductor2(loops=3).right().length(2.6).label("injector\n(cylinder 1)", loc="top")
    d += elm.Dot(open=True).label("pin 73", loc="top")
    d += elm.Line().right().length(0.7)
    d += (ls := dsp.Box(w=2.2, h=1.0).anchor("W").label("low side\n(cylinder 1)"))
    d += elm.Line().right().at(ls.E).length(0.8)
    d += (sh := elm.Dot())
    d += elm.Resistor().down().label("5 mΩ", loc="bottom", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Line().right().at(sh.center).length(1.0)
    d += (amp := dsp.Box(w=1.6, h=1.0).anchor("W").label("INA181\n× 20").color(BLUE))
    d += elm.Line().right().at(amp.E).length(0.7)
    d += elm.Dot(open=True).label("chip ADC", loc="right")
    y2 = -1.8
    d += elm.Dot(open=True).at((boost.W[0], y2)).label("battery", loc="left")
    d += elm.Diode().right().length(1.6).label("blocking", loc="bottom")
    d += elm.Line().right().tox(hs1.W)
    d += (hs2 := dsp.Box(w=1.8, h=1.0).anchor("W").label("high side\n(hold)"))
    d += elm.Line().right().at(hs2.E).tox(node.center)
    d += (j := elm.Dot())
    d += elm.Line().up().toy(node.center)
    d += elm.Diode().down().at(j.center).length(1.6).reverse().label("freewheel", loc="bottom")
    d += elm.Ground()
    note(d, (boost.W[0] - 0.6, -4.6),
         "100 V lifts the needle fast (18 A peak); the battery then holds it (9 to 11 A)."
         "  5 mΩ × 20 = 0.1 V per amp.\nPin 03 also feeds cylinder 3 (low side pin 07);"
         " cylinder 2 has its own bank (pins 05 and 29)")


def egr(d):
    """H-bridge of four 100 V FETs (drawn as switches), motor on 59/81, 20 mOhm + INA181."""
    w, h = 6.0, 3.6
    d += elm.Dot(open=True).at((w / 2, 1.0)).label("12 V (VBAT_EGR)", loc="top")
    d += elm.Line().at((w / 2, 1.0)).to((w / 2, 0))
    d += elm.Dot().at((w / 2, 0))
    d += elm.Line().at((0, 0)).to((w, 0))
    d += elm.Switch().down().at((0, 0)).length(h / 2).label("high A", loc="top")
    d += (la := elm.Dot())
    d += elm.Switch().down().length(h / 2).label("low A", loc="top")
    d += elm.Switch().down().at((w, 0)).length(h / 2).label("high B", loc="bottom")
    d += (lb := elm.Dot())
    d += elm.Switch().down().length(h / 2).label("low B", loc="bottom")
    d += elm.Line().at((0, -h)).to((w, -h))
    d += elm.Line().right().at(la.center).length(1.5)
    d += elm.Dot(open=True).label("pin 59", loc="bottom")
    d += elm.Motor().right().length(3.0).label("EGR motor\n(in the valve)", loc="top")
    d += elm.Dot(open=True).label("pin 81", loc="bottom")
    d += elm.Line().right().tox(lb.center)
    d += elm.Dot().at((w / 2, -h))
    d += elm.Line().down().at((w / 2, -h)).length(1.0)
    d += (s := elm.Dot())
    d += elm.Resistor().down().label("20 mΩ", loc="top", color=BLUE).color(BLUE)
    d += elm.Ground()
    d += elm.Line().right().at(s.center).length(1.4)
    d += (amp := dsp.Box(w=1.6, h=1.0).anchor("W").label("INA181\n× 20").color(BLUE))
    d += elm.Line().right().at(amp.E).length(0.8)
    d += elm.Dot(open=True).label("chip ADC\n(motor current)", loc="right")
    d += (drv := dsp.Box(w=3.2, h=1.3).at((-4.6, -h / 2)).anchor("center").label(
        "2 × AUIRS2184S\nhalf-bridge drivers"))
    d += elm.Arrow().right().at(drv.E).length(1.2).label("gates", loc="top")
    d += elm.Line().left().at(drv.W).length(0.8)
    d += elm.Dot(open=True).label("chip:\nEGR_IN1, EGR_IN2\n(TIM1 PWM), EGR_EN", loc="left")
    note(d, (-6.4, -h - 5.7),
         "high A + low B on: the motor turns one way (open); high B + low A on: the other way (close)."
         "\nAll four off (coast) is the safe state: the valve's spring shuts it.  20 mΩ × 20 = 0.4 V per amp."
         "\nPosition: a pot in the valve on pin 37, through 100k/160k to another ADC channel")


def relay(d):
    """main relay coil on pin 50, two low-side FETs: chip (5 V buffer) and ignition wake (pin 71)."""
    d += elm.Dot(open=True).at((0, 0)).label("terminal 30 (battery)", loc="top")
    d += elm.Inductor2(loops=3).down().length(3).label(
        "main relay coil\n(in the harness)", loc="bottom")
    d += elm.Dot(open=True).label("pin 50", loc="right")
    d += elm.Line().down().length(0.8)
    d += (j := elm.Dot())
    d += elm.Line().left().length(3.0)
    d += (q1 := elm.NFet(bulk=False).right().reverse().anchor("drain"))
    d += elm.Ground().at(q1.source)
    d += elm.Line().right().at(j.center).length(3.0)
    d += (q2 := elm.NFet(bulk=False).right().anchor("drain").color(BLUE))
    d += elm.Ground().at(q2.source)
    d += elm.Zener().down().at(j.center).length(1.5).label("TVS", loc="bottom")
    d += elm.Ground()
    d += elm.Line().left().at(q1.gate).length(0.6)
    d += (buf := dsp.Box(w=1.8, h=0.9).anchor("E").label("5 V buffer"))
    d += elm.Line().left().at(buf.W).length(0.6)
    d += elm.Dot(open=True).label("chip\n(RLY_MAIN)", loc="left")
    d += elm.Line().right().at(q2.gate).length(0.6)
    d += elm.Resistor().right().length(2.0).label("10k", loc="top")
    d += elm.Dot(open=True).label("pin 71\n(ignition)", loc="right")
    note(d, (-5.6, -7.0),
         "Ignition on: the blue FET closes the relay before the chip has any power"
         "\n(the relay feeds pins 04/06, the ECU's only supply). The chip's FET then"
         "\nholds it closed through the after-run, while the ECU saves its data")


def stop(d):
    """pin 25 -> buffer -> SW_STOP: to the chip, and Q302 -> Q301 -> GATE_KILL in hardware."""
    d += elm.Dot(open=True).at((0, 0)).label("pin 25\nstop button\n(to ground)", loc="left")
    d += elm.Line().right().length(0.8)
    d += (buf := dsp.Box(w=2.0, h=1.0).anchor("W").label("input\nbuffer"))
    d += elm.Line().right().at(buf.E).length(1.0)
    d += (j := elm.Dot().label("SW_STOP", loc="top"))
    d += elm.Line().right().length(1.2)
    d += dsp.Box(w=3.4, h=1.1).anchor("W").label("chip: trip, then\nhold SHUTDOWN")
    d += elm.Line().down().at(j.center).length(1.6)
    d += (k := dsp.Box(w=2.8, h=1.1).anchor("N").label("kill stage\n(Q302 → Q301)").color(BLUE))
    d += elm.Line().right().at(k.E).length(1.0)
    d += dsp.Box(w=4.4, h=1.1).anchor("W").label(
        "GATE_KILL: every injector,\nmetering and EGR gate off").color(BLUE)
    d += elm.Line().left().at(k.W).length(1.0)
    d += elm.Dot(open=True).label("watchdog\n(supervisor RESET)", loc="left")
    note(d, (-2.6, k.S[1] - 1.3),
         "Two separate paths. In hardware, the kill stage switches every gate off"
         "\nwithin microseconds, even if the chip has hung. The chip sees SW_STOP too:"
         "\nit trips, logs the stop and holds SHUTDOWN until the key is cycled")


def can(d):
    """FDCAN1 -> TCAN1042 -> pins 55/77, split termination 60 + 60 Ohm, 4.7 nF."""
    d += (ic := dsp.Box(w=2.4, h=2.0).at((0, 0)).anchor("center").label("TCAN1042\ntransceiver"))
    d += elm.Line().left().at((ic.W[0], 0.5)).length(1.0)
    d += elm.Dot(open=True).label("chip TX\n(FDCAN1)", loc="left")
    d += elm.Line().left().at((ic.W[0], -0.5)).length(1.0)
    d += elm.Dot(open=True).label("chip RX", loc="left")
    xr, yh, yl = ic.E[0] + 2.2, 0.5, -3.5
    d += elm.Line().at((ic.E[0], yh)).to((xr, yh))
    d += elm.Dot().at((xr, yh))
    d += elm.Line().at((xr, yh)).right().length(1.8)
    d += elm.Dot(open=True).label("pin 55  CAN H", loc="right")
    d += elm.Line().at((ic.E[0], -0.5)).to((ic.E[0] + 0.6, -0.5))
    d += elm.Line().at((ic.E[0] + 0.6, -0.5)).to((ic.E[0] + 0.6, yl))
    d += elm.Line().at((ic.E[0] + 0.6, yl)).to((xr, yl))
    d += elm.Dot().at((xr, yl))
    d += elm.Line().at((xr, yl)).right().length(1.8)
    d += elm.Dot(open=True).label("pin 77  CAN L", loc="right")
    d += elm.Resistor().at((xr, yh)).to((xr, (yh + yl) / 2)).label(
        "60 Ω", loc="top", color=BLUE).color(BLUE)
    d += (m := elm.Dot())
    d += elm.Resistor().at(m.center).to((xr, yl)).label("60 Ω", loc="top", color=BLUE).color(BLUE)
    d += elm.Capacitor().at(m.center).right().length(1.6).label("4.7 nF", loc="top")
    d += elm.Line().down().length(0.3)
    d += elm.Ground()
    note(d, (ic.W[0] - 1.8, yl - 1.3),
         "250 kbit/s to the DSE controller. J1939 needs 120 Ω at each end of the bus:"
         "\nhere two 60 Ω, with their midpoint to ground through 4.7 nF so noise has a"
         "\npath out. The service link (pins 87/86) is the same circuit at 1 Mbit/s")


DRAW = {f.__name__: f for f in (battery, ntc, rail, crank, metering, injector, egr, relay, stop, can)}


def main():
    out = sys.argv[1]
    names = sys.argv[2:] or list(DRAW)
    os.makedirs(out, exist_ok=True)
    for n in names:
        with schemdraw.Drawing(show=False) as d:
            DRAW[n](d)
            d.save(os.path.join(out, f"{n}.png"), dpi=170)
        print("drew", n)


if __name__ == "__main__":
    main()
