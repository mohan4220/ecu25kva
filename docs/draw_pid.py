#!/usr/bin/env python3
"""PID diagrams for docs/simulink-models-explained.md.

One picture of how the four control loops connect, and one block diagram
per loop model, drawn from the model scripts (model/mdl_ecu_rail.m,
mdl_ecu_gov.m, mdl_ecu_mucur.m, mdl_ecu_egrpos.m) and the C they match
(firmware/core/rail.c, govern.c, actuate.c). Block names are the models'
own; the gains are the C headers' (rail.h, govern.h, actuate.h), in blue.

    python docs/draw_pid.py docs/img/pid [names...]
"""
import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import Circle, Polygon, Rectangle  # noqa: E402

INK = "#222222"
GREY = "#666666"
BLUE = "#257de0"
SHADE = "#e8f0fb"      # the four PID models
TABLE = "#f3f3f3"      # tables and other models
MONO = "DejaVu Sans Mono"
LW = 1.3


class Sheet:
    """A drawing in units of half an inch."""

    def __init__(self, w, h):
        self.fig = plt.figure(figsize=(w / 2, h / 2))
        self.ax = self.fig.add_axes((0, 0, 1, 1))
        self.ax.set_xlim(0, w)
        self.ax.set_ylim(0, h)
        self.ax.axis("off")

    def save(self, path):
        self.fig.savefig(path, dpi=170, facecolor="white")
        plt.close(self.fig)

    def text(self, xy, s, size=10, color=INK, ha="center", va="center", mono=False, **kw):
        self.ax.text(xy[0], xy[1], s, fontsize=size, color=color, ha=ha, va=va,
                     family=MONO if mono else None, linespacing=1.3, zorder=5, **kw)

    def box(self, xy, w, h, s, fill="white", size=10, ls="-", name=None, color=INK, mono=False):
        x, y = xy
        self.ax.add_patch(Rectangle((x - w / 2, y - h / 2), w, h, fc=fill, ec=INK, lw=LW, ls=ls, zorder=2))
        if s:
            self.text(xy, s, size=size, color=color, mono=mono)
        if name:
            self.text((x, y - h / 2 - 0.22), name, size=8.5, color=GREY, mono=True, va="top")
        return {"W": (x - w / 2, y), "E": (x + w / 2, y), "N": (x, y + h / 2), "S": (x, y - h / 2)}

    def sum(self, xy, signs, name=None, r=0.27, below=False):
        x, y = xy
        self.ax.add_patch(Circle(xy, r, fc="white", ec=INK, lw=LW, zorder=2))
        place = {"W": (-r - 0.17, 0.2), "S": (0.22, -r - 0.17), "N": (0.22, r + 0.17), "E": (r + 0.17, 0.2)}
        for side, sign in signs.items():
            dx, dy = place[side]
            self.text((x + dx, y + dy), sign, size=11)
        if name and below:
            self.text((x, y - r - 0.14), name, size=8.5, color=GREY, mono=True, va="top")
        elif name:
            self.text((x, y + r + 0.12), name, size=8.5, color=GREY, mono=True, va="bottom")
        return {"W": (x - r, y), "E": (x + r, y), "N": (x, y + r), "S": (x, y - r)}

    def gain(self, xy, value, name=None, w=0.85, h=0.8, color=BLUE):
        """A Simulink Gain: a triangle, its value above it, its block name below."""
        x, y = xy
        self.ax.add_patch(Polygon([(x - w / 2, y - h / 2), (x - w / 2, y + h / 2), (x + w / 2, y)],
                                  closed=True, fc="white", ec=INK, lw=LW, zorder=2))
        self.text((x, y + h / 2 + 0.12), value, size=9.5, color=color, va="bottom")
        if name:
            self.text((x, y - h / 2 - 0.12), name, size=8.5, color=GREY, mono=True, va="top")
        return {"W": (x - w / 2, y), "E": (x + w / 2, y)}

    def wire(self, *pts, arrow=True, color=INK):
        xs, ys = zip(*pts)
        self.ax.plot(xs, ys, color=color, lw=LW, zorder=1, solid_capstyle="butt")
        if arrow:
            self.ax.annotate("", xy=pts[-1], xytext=pts[-2], zorder=3,
                             arrowprops=dict(arrowstyle="-|>", color=color, lw=LW,
                                             shrinkA=0, shrinkB=0, mutation_scale=11))

    def dot(self, xy):
        self.ax.add_patch(Circle(xy, 0.055, fc=INK, ec=INK, zorder=4))

    def port(self, xy, label, side="left", mono=True):
        """An inport or outport: an open circle and its signal name."""
        self.ax.add_patch(Circle(xy, 0.09, fc="white", ec=INK, lw=LW, zorder=4))
        if side == "left":
            self.text((xy[0] - 0.2, xy[1]), label, ha="right", mono=mono)
        elif side == "right":
            self.text((xy[0] + 0.2, xy[1]), label, ha="left", mono=mono)
        elif side == "below":
            self.text((xy[0], xy[1] - 0.2), label, va="top", mono=mono)

    def frame(self, x0, y0, x1, y1, label):
        """The dashed edge of a MATLAB Function block."""
        self.ax.add_patch(Rectangle((x0, y0), x1 - x0, y1 - y0, fc="none", ec=GREY, lw=1.1,
                                    ls=(0, (5, 3)), zorder=0))
        self.text((x0 + 0.15, y1 - 0.12), label, size=9, color=GREY, ha="left", va="top")


def rail():
    """ecu_rail (mdl_ecu_rail.m): err = rail - set, PI, both limited 0..1."""
    s = Sheet(18.6, 9.6)
    s.text((0.3, 9.25), "ecu_rail: a PI controller (rail.c)", size=12, ha="left", va="top", weight="bold")
    y, yp, yf = 4.7, 7.2, 2.6
    s.port((1.9, y), "rail_bar")
    e = s.sum((3.5, y), {"W": "+", "S": "−"}, name="err")
    s.wire((1.99, y), e["W"])
    s.port((3.5, 2.0), "set_bar")
    s.wire((3.5, 2.09), e["S"])
    s.dot((4.3, y))
    ki = s.gain((5.6, y), "Ki 0.01", "g_ki")
    dt = s.gain((7.2, y), "× 0.001 s", "g_dt", color=INK)
    ia = s.sum((8.7, y), {"W": "+", "S": "+"}, name="integ_add")
    sat_i = s.box((10.3, y), 1.6, 1.0, "limit\n0 .. 1", name="integ_sat")
    s.dot((11.7, y))
    pa = s.sum((13.2, y), {"W": "+", "N": "+"}, name="pi_add", below=True)
    sat_o = s.box((14.8, y), 1.6, 1.0, "limit\n0 .. 1", name="duty_sat")
    s.port((16.6, y), "duty", side="right")
    s.wire(e["E"], ki["W"])
    s.wire(ki["E"], dt["W"])
    s.wire(dt["E"], ia["W"])
    s.wire(ia["E"], sat_i["W"])
    s.wire(sat_i["E"], pa["W"])
    s.wire(pa["E"], sat_o["W"])
    s.wire(sat_o["E"], (16.51, y))
    kp = s.gain((8.7, yp), "Kp 0.002", "g_kp")
    s.wire((4.3, y), (4.3, yp), kp["W"])
    s.wire(kp["E"], (13.2, yp), pa["N"])
    s.text((4.5, yp + 0.35), "P path: the error now", size=9.5, color=GREY, ha="left")
    sw = s.box((8.3, yf), 2.0, 0.9, "integ_prev\nrst = 1: 0", size=9)
    ud = s.box((10.3, yf), 1.0, 0.9, "1/z", name="integ_z")
    s.wire((11.7, y), (11.7, yf), ud["E"])
    s.wire(ud["W"], sw["E"])
    s.wire((8.7, yf + 0.45), ia["S"])
    s.port((5.9, yf), "rst")
    s.wire((5.99, yf), sw["W"])
    s.text((11.9, 3.2), "I path: the error added up,\nkept 0 .. 1 (anti-windup)", size=9.5, color=GREY, ha="left")
    s.text((0.3, 0.9), "Every 1 ms:  err = rail_bar − set_bar  (the valve is normally open: too much pressure → more current)\n"
                       "integ = limit(old + 0.01 × err × 0.001, 0, 1)     duty = limit(integ + 0.002 × err, 0, 1)"
                       "     blue: rail.h", size=9.5, ha="left")
    return s


def gov():
    """ecu_gov (mdl_ecu_gov.m): the setpoint (ramp, idle, droop), then the same PI shape."""
    s = Sheet(20.8, 11.0)
    s.text((0.3, 10.65), "ecu_gov: the speed governor, a PI controller (govern.c)", size=12, ha="left", va="top",
           weight="bold")
    y, yp, yf, yd = 5.8, 8.3, 3.7, 1.9
    sp = s.box((4.2, y), 3.4, 2.3, "setpoint\nramps 0.5 rpm per ms\nfrom rpm0 to 1500\n(1000 while idle);\n"
               "droop: −4 % at 34 mg", size=9, fill=TABLE)
    s.text((2.55, y - 1.15 - 0.22), "set_z, tgt, sp", size=8.5, color=GREY, mono=True, ha="left", va="top")
    for i, lab in enumerate(("rst, rpm0", "idle", "droop")):
        yy = y + 0.6 - 0.6 * i
        s.port((2.0, yy), lab)
        s.wire((2.09, yy), (2.5, yy))
    e = s.sum((7.0, y), {"W": "+", "S": "−"}, name="err")
    s.wire(sp["E"], e["W"])
    s.text((6.2, y + 0.14), "sp", size=8.5, mono=True, va="bottom")
    s.port((7.0, 3.2), "rpm")
    s.wire((7.0, 3.29), e["S"])
    s.dot((7.8, y))
    ki = s.gain((9.1, y), "Ki 2.0", "g_ki")
    dt = s.gain((10.7, y), "× 0.001 s", "g_dt", color=INK)
    ia = s.sum((12.2, y), {"W": "+", "S": "+"}, name="integ_add")
    sat_i = s.box((13.8, y), 1.7, 1.0, "limit\n0 .. 45 mg", name="integ_sat")
    s.dot((15.0, y))
    pa = s.sum((16.3, y), {"W": "+", "N": "+"}, name="pi_add", below=True)
    sat_o = s.box((17.8, y), 1.7, 1.0, "limit\n0 .. 45 mg", name="fuel_sat")
    s.dot((19.0, y))
    s.port((19.6, y), "fuel", side="right")
    s.wire(e["E"], ki["W"])
    s.wire(ki["E"], dt["W"])
    s.wire(dt["E"], ia["W"])
    s.wire(ia["E"], sat_i["W"])
    s.wire(sat_i["E"], pa["W"])
    s.wire(pa["E"], sat_o["W"])
    s.wire(sat_o["E"], (19.51, y))
    kp = s.gain((12.2, yp), "Kp 0.5", "g_kp")
    s.wire((7.8, y), (7.8, yp), kp["W"])
    s.wire(kp["E"], (16.3, yp), pa["N"])
    s.text((12.9, yp + 0.3), "P path: 0.5 mg more fuel per rpm of error", size=9.5, color=GREY, ha="left",
           va="bottom")
    sw = s.box((11.8, yf), 2.3, 0.9, "integ_prev\nrst = 1: fuel0", size=9)
    ud = s.box((13.8, yf), 1.0, 0.9, "1/z", name="integ_z")
    s.wire((15.0, y), (15.0, yf), ud["E"])
    s.wire(ud["W"], sw["E"])
    s.wire((12.2, yf + 0.45), ia["S"])
    s.port((9.3, yf), "rst, fuel0")
    s.wire((9.39, yf), sw["W"])
    s.text((15.2, 3.3), "I path: kept 0 .. 45 mg\n(anti-windup)", size=9.5, color=GREY, ha="left")
    fz = s.box((16.3, yd), 1.0, 0.9, "1/z", name="fuel_z")
    s.wire((19.0, y), (19.0, yd), fz["E"])
    s.wire(fz["W"], (5.3, yd), (5.3, y - 1.15))
    s.text((5.5, yd + 0.18), "last step's fuel, for droop", size=9, color=GREY, ha="left", va="bottom")
    s.text((0.3, 0.55), "Every 1 ms:  err = sp − rpm     integ = limit(old + 2.0 × err × 0.001, 0, 45)"
                        "     fuel = limit(integ + 0.5 × err, 0, 45)     blue: govern.h", size=9.5, ha="left")
    return s


def mucur():
    """ecu_mucur (mdl_ecu_mucur.m): feedforward + PI on the coil current, in one MATLAB Function."""
    s = Sheet(19.6, 11.8)
    s.text((0.3, 11.45), "ecu_mucur: the valve current, PI on top of a feedforward (actuate.c mu_step)", size=12,
           ha="left", va="top", weight="bold")
    s.frame(2.6, 2.3, 17.4, 10.5, "MATLAB Function block 'loop'")
    yff, y, yi, yI, yu = 9.1, 6.8, 5.1, 3.5, 1.65
    s.port((2.0, yff), "v_bat")
    vb = s.box((5.0, yff), 2.8, 0.95, "vb = v_bat if 6..18 V,\nelse 13.5 V", size=9)
    ff = s.box((9.0, yff), 3.5, 0.95, "ff = cmd × 6.75 / vb\n(6.75 V = 1.8 A × 3.75 Ω)", size=9)
    s.wire((2.09, yff), vb["W"])
    s.wire(vb["E"], ff["W"])
    s.dot((12.6, yff))
    s.wire(ff["E"], (12.6, yff), arrow=False)
    s.port((2.0, y), "cmd")
    e = s.sum((5.3, y), {"W": "+", "S": "−"}, name="err")
    s.dot((3.6, y))
    s.wire((2.09, y), e["W"])
    s.wire((3.6, y), (3.6, 7.9), (9.0, 7.9), ff["S"])
    s.port((2.0, yi), "i_meas")
    d18 = s.gain((3.9, yi), "÷ 1.8 A", color=INK)
    s.wire((2.09, yi), d18["W"])
    s.wire(d18["E"], (5.3, yi), e["S"])
    s.dot((6.1, y))
    kp = s.gain((9.0, y), "Kp 0.1")
    fs = s.sum((12.6, y), {"W": "+", "N": "+", "S": "+"})
    s.wire(e["E"], kp["W"])
    s.wire(kp["E"], fs["W"])
    s.wire((12.6, yff), fs["N"])
    s.text((6.3, y + 0.55), "P path", size=9.5, color=GREY, ha="left")
    ki = s.gain((7.3, yI), "Ki 10")
    dt = s.gain((8.7, yI), "× 0.001 s", color=INK)
    ia = s.sum((10.1, yI), {"W": "+", "S": "+"})
    lim = s.box((12.0, yI), 2.4, 1.05, "limit ±0.5,\nheld at the\nduty's limit", size=8.5)
    s.wire((6.1, y), (6.1, yI), ki["W"])
    s.wire(ki["E"], dt["W"])
    s.wire(dt["E"], ia["W"])
    s.wire(ia["E"], lim["W"])
    s.dot((13.6, yI))
    s.wire(lim["E"], (13.6, yI), arrow=False)
    s.wire((13.6, yI), (13.6, 5.8), (12.6, 5.8), fs["S"])
    s.text((5.95, 4.3), "I path", size=9.5, color=GREY, ha="right")
    ud = s.box((12.0, yu), 1.0, 0.7, "1/z", name="integ_z")
    s.wire((13.6, yI), (13.6, yu), ud["E"])
    s.wire(ud["W"], (10.1, yu), ia["S"])
    sel = s.box((14.9, y), 1.8, 1.4, "valid = 1:\nff + P + I\nvalid = 0:\nff alone", size=8.5)
    s.wire(fs["E"], sel["W"])
    s.wire((12.6, yff), (14.9, yff), sel["N"])
    s.port((14.9, 1.3), "valid")
    s.wire((14.9, 1.39), sel["S"])
    out = s.box((16.6, y), 1.1, 0.95, "limit\n0 .. 1", size=9)
    s.wire(sel["E"], out["W"])
    s.port((18.3, y), "duty", side="right")
    s.wire(out["E"], (18.21, y))
    s.text((0.3, 0.42), "cmd 1.0 = 1.8 A (the valve shut)     err = cmd − i_meas / 1.8     duty = limit(ff + integ + 0.1 × err, 0, 1)\n"
                        "no valid current reading: duty = ff alone, and the integral is reset     blue: actuate.h", size=9,
           ha="left")
    return s


def egrpos():
    """ecu_egrpos (mdl_ecu_egrpos.m): PID, D on the measurement through a filter, in one MATLAB Function."""
    s = Sheet(21.0, 12.9)
    s.text((0.3, 12.55), "ecu_egrpos: the EGR valve position, a full PID (actuate.c egrp_step)", size=12,
           ha="left", va="top", weight="bold")
    s.frame(2.6, 2.6, 19.0, 9.9, "MATLAB Function block 'pid'")
    yz_top, yi, y, yd, yz = 10.85, 8.4, 6.4, 4.0, 1.7
    s.port((2.0, y), "target")
    e = s.sum((4.6, y), {"W": "+", "S": "−"}, name="err")
    s.wire((2.09, y), e["W"])
    s.port((2.0, yd), "pos")
    s.dot((3.2, yd))
    s.dot((4.6, yd))
    s.wire((2.09, yd), (4.6, yd), e["S"])
    s.dot((5.4, y))
    kp = s.gain((9.5, y), "Kp 0.02")
    fs = s.sum((14.2, y), {"W": "+", "N": "+", "S": "−"})
    s.wire(e["E"], kp["W"])
    s.wire(kp["E"], fs["W"])
    s.text((5.6, y + 0.55), "P path", size=9.5, color=GREY, ha="left")
    # I path, its memory above the function
    ki = s.gain((6.6, yi), "Ki 0.1")
    dt = s.gain((8.0, yi), "× 0.001 s", color=INK)
    ia = s.sum((9.4, yi), {"W": "+", "N": "+"})
    lim = s.box((11.3, yi), 2.4, 1.05, "limit ±0.95,\nheld at the\nduty's limit", size=8.5)
    s.wire((5.4, y), (5.4, yi), ki["W"])
    s.wire(ki["E"], dt["W"])
    s.wire(dt["E"], ia["W"])
    s.wire(ia["E"], lim["W"])
    s.dot((14.2, yi))
    s.wire(lim["E"], (14.2, yi), arrow=False)
    s.wire((14.2, yi), fs["N"])
    uz = s.box((11.3, yz_top), 1.0, 0.7, "1/z")
    s.text((11.3, yz_top + 0.5), "integ_z", size=8.5, color=GREY, mono=True, va="bottom")
    s.wire((14.2, yi), (14.2, yz_top), uz["E"])
    s.wire(uz["W"], (9.4, yz_top), ia["N"])
    s.text((5.6, 7.55), "I path", size=9.5, color=GREY, ha="left")
    # D path below: on the measured position, filtered
    dv = s.box((6.6, yd), 2.9, 0.95, "dpos =\n(pos − prev) / 0.001", size=9)
    fl = s.box((10.25, yd), 3.8, 0.95, "dfilt += 0.1 × (dpos − dfilt)\n(about 10 ms)", size=9)
    kd = s.gain((13.2, yd), "Kd 0.0005")
    s.wire((4.6, yd), dv["W"])
    s.wire(dv["E"], fl["W"])
    s.dot((12.45, yd))
    s.wire(fl["E"], kd["W"])
    s.wire(kd["E"], (14.2, yd), fs["S"])
    s.text((5.2, yd + 0.78), "D path: on the measurement, not the error", size=9.5, color=GREY, ha="left")
    pz = s.box((4.2, yz), 1.0, 0.7, "1/z", name="prev_z")
    s.wire((3.2, yd), (3.2, yz), pz["W"])
    s.wire(pz["E"], (6.6, yz), dv["S"])
    dz = s.box((10.25, yz), 1.0, 0.7, "1/z", name="dfilt_z")
    s.wire((12.45, yd), (12.45, yz), dz["E"])
    s.wire(dz["W"], (9.0, yz), (9.0, yd - 0.475))
    # out: limit, then coast unless enabled
    out = s.box((15.6, y), 1.2, 0.95, "limit\n±0.95", size=9)
    s.wire(fs["E"], out["W"])
    co = s.box((17.6, y), 2.1, 1.6, "enable = 0 or\ntarget ≤ 2 %:\nduty 0, memory\nreset (coast)", size=8.5)
    s.wire(out["E"], co["W"])
    s.port((17.6, 2.0), "enable")
    s.wire((17.6, 2.09), co["S"])
    s.port((19.6, y), "duty", side="right")
    s.wire(co["E"], (19.51, y))
    s.text((0.3, 0.35), "duty = limit(0.02 × err + integ − 0.0005 × dfilt, −0.95, 0.95): + opens, − closes."
                        "   The target table is zero today, so it coasts.   Blue: actuate.h", size=9, ha="left")
    return s


def cascade():
    """How the four loops connect (firmware/core/ecu.c, the 1 ms tick)."""
    s = Sheet(20.6, 11.8)
    s.text((0.3, 11.45), "The four control loops and how they connect (every 1 ms)", size=12, ha="left", va="top",
           weight="bold")
    yA, yB, yC = 8.4, 5.0, 1.9
    s.port((0.6, yA), "")
    s.text((0.45, yA + 0.32), "speed target", size=9, ha="left", va="bottom")
    a_sum = s.sum((2.3, yA), {"W": "+", "N": "−"})
    gov = s.box((4.5, yA), 2.2, 1.1, "ecu_gov\nPI", fill=SHADE, mono=True)
    inj = s.box((9.3, yA), 2.6, 1.1, "ecu_injdur\ninjection time", fill=TABLE, size=9.5)
    eng = s.box((13.6, yA), 2.6, 1.1, "injectors\n+ engine")
    s.wire((0.69, yA), a_sum["W"])
    s.wire(a_sum["E"], gov["W"])
    s.dot((6.6, yA))
    s.wire(gov["E"], inj["W"])
    s.text((6.9, yA + 0.15), "fuel, mg", size=9, ha="left", va="bottom")
    s.wire(inj["E"], eng["W"])
    s.wire(eng["E"], (15.6, yA), (15.6, 9.85), (2.3, 9.85), a_sum["N"])
    s.text((8.9, 9.95), "speed, rpm (crank sensor, pins 52/74)", size=9, va="bottom")
    rset = s.box((2.4, yB), 2.4, 1.1, "ecu_railset\ntable", fill=TABLE, size=9.5)
    s.wire((6.6, yA), (6.6, 6.55), (2.4, 6.55), rset["N"])
    b_sum = s.sum((4.5, yB), {"W": "+", "S": "−"})
    rl = s.box((6.6, yB), 2.0, 1.1, "ecu_rail\nPI", fill=SHADE, mono=True)
    c_sum = s.sum((8.75, yB), {"W": "+", "S": "−"})
    mc = s.box((11.0, yB), 2.5, 1.1, "ecu_mucur\nPI + feedforward", fill=SHADE, size=9.5)
    coil = s.box((14.5, yB), 2.0, 1.1, "valve coil\n(pin 88)", size=9.5)
    pump = s.box((18.1, yB), 2.0, 1.1, "pump\n+ rail", size=9.5)
    s.wire(rset["E"], b_sum["W"])
    s.wire(b_sum["E"], rl["W"])
    s.wire(rl["E"], c_sum["W"])
    s.text((7.75, yB + 0.62), "current\ncommand", size=8.5, va="bottom")
    s.wire(c_sum["E"], mc["W"])
    s.wire(mc["E"], coil["W"])
    s.text((12.87, yB + 0.15), "PWM", size=8.5, va="bottom")
    s.wire(coil["E"], pump["W"])
    s.text((16.3, yB + 0.15), "less fuel in", size=8.5, va="bottom")
    s.wire((14.5, yB - 0.55), (14.5, 3.85), (8.75, 3.85), c_sum["S"])
    s.text((11.7, 3.95), "coil current (50 mΩ shunt)", size=9, va="bottom")
    s.dot((19.6, yB))
    s.wire(pump["E"], (19.6, yB), arrow=False)
    s.wire((19.6, yB), (19.6, 3.3), (4.5, 3.3), b_sum["S"])
    s.text((11.7, 3.15), "rail pressure, bar (pin 35)", size=9, va="top")
    s.wire((19.6, yB), (19.6, 6.95), (9.3, 6.95), inj["S"])
    s.text((14.4, 7.05), "the injection time uses the measured rail pressure", size=9, va="bottom")
    s.wire((1.0, 6.55), (1.0, yC), (1.5, yC))
    s.dot((2.4, 6.55))
    s.ax.plot([1.0, 2.4], [6.55, 6.55], color=INK, lw=LW, zorder=1)
    egt = s.box((2.85, yC), 2.7, 1.1, "ecu_egrtgt\ntable (zeros today)", fill=TABLE, size=9)
    e_sum = s.sum((5.25, yC), {"W": "+", "S": "−"})
    ep = s.box((7.3, yC), 2.0, 1.1, "ecu_egrpos\nPID", fill=SHADE, mono=True)
    mot = s.box((11.8, yC), 2.6, 1.1, "EGR motor\n+ spring", size=9.5)
    s.wire(egt["E"], e_sum["W"])
    s.wire(e_sum["E"], ep["W"])
    s.wire(ep["E"], mot["W"])
    s.text((9.4, yC + 0.15), "bridge duty,\npins 59/81", size=8.5, va="bottom")
    s.wire(mot["E"], (13.8, yC), (13.8, 0.75), (5.25, 0.75), e_sum["S"])
    s.text((9.5, 0.65), "valve position, % (pin 37)", size=9, va="top")
    s.text((15.4, 1.9), "shaded: the four PID models\ngrey: tables and other models\n"
                        "white: the engine and the circuits", size=9, color=GREY, ha="left")
    return s


DRAW = {"cascade": cascade, "rail": rail, "gov": gov, "mucur": mucur, "egrpos": egrpos}


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "img", "pid")
    os.makedirs(out, exist_ok=True)
    for name in sys.argv[2:] or DRAW:
        DRAW[name]().save(os.path.join(out, f"{name}.png"))
        print(name)


if __name__ == "__main__":
    main()
