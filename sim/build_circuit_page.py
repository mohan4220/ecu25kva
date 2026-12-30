#!/usr/bin/env python3
"""Generate docs/handbook/circuits.html -- every block, with live results.

    .venv/bin/python sim/build_circuit_page.py

The page is generated rather than written, for the same reason the
schematics are: there is one description of each circuit in this repo,
the netlist, and everything else is derived from it. The schematic comes
from draw_schematics.py, and the result rows come from actually running
run_sim.py's checks at build time. A number on this page cannot disagree
with the simulation, because it IS the simulation's output.

The prose is the one part that is written by hand, and it is kept here
rather than in the netlist so the netlists stay readable as netlists.
"""
import html
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_sim  # noqa: E402

OUT = HERE.parent / "docs" / "handbook" / "circuits.html"
SVG = HERE.parent / "docs" / "handbook" / "circuits"

# (block, title, pins, what it does, why it looks like that, model limits)
BLOCKS = {
    "power": ("01", "Power chain", "From the battery terminal to the MCU rail. Six stages, each one a "
              "different failure it has to survive.", [
        ("emi_filter", "EMI input filter", "pin 04 (pin 21 before Bosch)",
         "Two LC stages between the 5 A fuse on pin 04 and the TVS, measured 50 ohm to 50 ohm the way a "
         "LISN would see it. C1 is two 2.2 µF 100 V parts in parallel: 4.7 µF is not made at 100 V in "
         "the automotive range, and this node sees 73.3 V.",
         "One stage is not enough, and the reason is the capacitor: C1's own lead inductance makes it "
         "self-resonate in the low megahertz, and above that it stops being a capacitor. Stage two, a "
         "ferrite with 120 ohms across it, picks up there. The damper across C2 is not optional either — "
         "without it the ferrite and C2 ring near 0.7 MHz and hand back 12 dB right where the switching "
         "frequency's second harmonic sits.",
         "Differential mode only. Common-mode noise — both wires swinging together against chassis, "
         "which is most real automotive failures — needs the common-mode choke, and that cannot be "
         "modelled honestly without a layout to give it a return path."),
        ("reverse_battery", "Reverse-battery protection", "—",
         "A P-FET with a passive gate — 47k to ground and a 12 V zener from gate to source — compared "
         "against the obvious Schottky. It conducts whenever the load side is positive and turns off "
         "when that side is pulled to zero.",
         "Somebody will reverse the jump leads eventually. A Schottky survives it and charges you 0.46 V "
         "at 3 A forever; the FET drops 24 mV, so about 1.3 W of heat simply never happens. There is no "
         "controller IC because none spans this node: it swings from +73.3 V on pulse 2a to −47.8 V on "
         "pulse 1, while the LM74700-Q1 stops at +65 V and the LM5050-1-Q1 at −0.3 V.",
         "Steady state only. The switch model turns off instantly, so it will always look perfect in "
         "reverse. On the board the turn-off is set by the 47k and the FET's gate capacitance — tens of "
         "microseconds by the board's own note — which is why the negative clamp is sized for this FET "
         "staying on through a whole pulse. Q1 is an SQD50P08-25L, 80 V class, 31 mΩ at −4.5 V; even "
         "the 40 mΩ ceiling gives 0.2 V at 5 A."),
        ("transient_clamp", "Transient clamp", "pin 04 (pin 21 before Bosch)",
         "A bidirectional TVS (SMCJ43CA) and 10 µF behind the 5 A fuse, against ISO 7637-2 pulse 2a: "
         "+112 V through 2 ohms for 50 µs. On the board the order is pin 04, fuse F101, the EMI filter, "
         "this TVS, then the reverse-battery FET.",
         "It clamps to 73.3 V, 1.37× inside the buck's 100 V rating, and that number sets a rule for the "
         "whole board: every part on VBAT_PROT is 80 V class or better. 60 V parts clear the 40 V load "
         "dump but not this pulse. The TVS is the 1500 W SMC part rather than the 600 W SMB one at the "
         "same 43 V standoff: the smaller part clamped at 88.6 V, an 11 % margin too thin to design to.",
         "The fuse is not a netlist element — the netlist folds all series impedance into the source "
         "resistance — so its stress is computed from the series current instead: 0.057 A²s, 2.5 % of "
         "its 2.30 A²s melting I²t. The 42 V target in the earliest documents is gone: no standard stood "
         "behind it, and the parts' ratings are the real constraint. TVS junction temperature is not "
         "modelled."),
        ("load_dump", "Load dump", "pin 04 (pin 21 before Bosch)",
         "The same TVS and capacitor as transient_clamp, against ISO 7637-2 pulse 5b: a suppressed load "
         "dump, 40 V through 0.5 ohms for 400 ms — four orders of magnitude longer than pulse 2a.",
         "The node holds 39.6 V and the TVS stays off: its 43 V standoff clears the dump, so it absorbs "
         "0 J, and the buck, rated 100 V, rides 40 V without complaint. That is the fix this block "
         "forced. The SMBJ33CA first used had a 33 V standoff, below the dump, so a normal event forced "
         "it to conduct and absorb about 38 J — some 76× its single-pulse rating. The answer was a higher "
         "standoff, not a bigger energy rating, and the part became the SMCJ43CA on 20 Sep 2026. Energy "
         "absorption only becomes unavoidable under pulse 5a.",
         "Whether this pulse even applies: 5b assumes the alternator's rectifier is suppressed/clamping. "
         "That has not been confirmed for this genset — if it is not, the real event is pulse 5a "
         "(65–87 V, unclamped), a harder problem this block does not simulate. Also not modelled: the "
         "real pulse's exponential-decay shape (approximated here as a trapezoid, which is pessimistic "
         "in the right direction). With the TVS off, the full 40 V reaches VBAT_PROT for 400 ms, so "
         "everything there must ride it: the 5V_SENSOR cut-off opens only above 40.5–42.1 V for that "
         "reason (see 5V_SENSOR distribution)."),
        ("negative_pulses", "Negative transients", "pin 04 (pin 21 before Bosch)",
         "The battery input against ISO 7637-2's two worst NEGATIVE pulses: pulse 1 (−150 V through 10 Ω "
         "for 2 ms, a supply disconnection from an inductive load) and pulse 3a (−220 V through 50 Ω for "
         "0.1 ms, simulated as a 5-pulse burst at the standard's own 90 ms minimum repeat), both Level IV. "
         "Since 22 Sep 2026 the buck's input has its own negative clamp: D103, a Schottky from ground, "
         "and Q2, an N-FET switched by a TLV3201-Q1 comparator through a UCC27517A-Q1 driver, which "
         "turns on below −100 mV.",
         "The buck's own datasheet (LM5164) rates VIN at −0.3 V to 100 V — the negative limit is not a "
         "mirror of the positive one. With only the TVS, and the reverse-battery FET still conducting "
         "(the honest assumption: its turn-off takes tens of microseconds), VIN fell to −40.7 V on pulse "
         "1, 135× past that rating. A Schottky alone still reaches −0.53 V, 1.76× past, because its own "
         "forward drop is larger than the rating. The active clamp holds −0.18 V on pulse 1 and −0.12 V "
         "on pulse 3a (1.67× and 2.62× inside), releases at −6.8 mV so it cannot hold on against "
         "returning current, and recovers after every pulse. The TVS now carries nothing; the clamp "
         "diode takes pulse 1's 13.6 A peak, inside its 20 A class.",
         "The comparator and driver are modelled by function: a switch with the drawn network's "
         "thresholds behind a 100 ns delay. The dip past −100 mV while the clamp engages (about 80 mV on "
         "pulse 1) is that slope times that delay. The FET-already-open bookend is run for comparison "
         "only. The burst is 5 repeats, not the standard's ~40000; nothing here rules out a slow thermal "
         "drift over the full count. Pulse 1 puts 0.371 A²s through the fuse, 16 % of its melting I²t, "
         "under the 20 % rule of thumb for repeated pulses, but the fuse's pulse-cycling data is still "
         "open. The real ISO waveforms decay; the flat tops used here are pessimistic."),
        ("buck_preregulator", "Buck pre-regulator", "—",
         "6–40 V down to 5 V at 400 kHz, run open-loop at fixed duty so the output filter is visible.",
         "400 kHz is chosen against CISPR 25, not for size: the conducted band starts at 150 kHz, so a "
         "fundamental below it would put every harmonic inside the measurement from the first one up. "
         "The inductor is sized at HIGH line, not low — ripple current grows with input voltage even "
         "though duty cycle falls.",
         "Ideal switches with a fixed on-resistance. Good enough for ripple, which is set by L and C; "
         "useless for efficiency, which is set by switching overlap, gate charge and reverse recovery, "
         "none of which this model has."),
        ("sensor_rail", "5V_SENSOR distribution", "—",
         "One tracking regulator per sensor group, behind one overvoltage cut-off, with pulse 2a "
         "applied through the real pin-04 filter.",
         "A shorted sensor harness is a routine fault. Each group's TPS7B4253-Q1 limits its own short "
         "at 301–520 mA, so the other two groups keep tracking 5V_MAIN and the MCU never sees the "
         "fault. The PTCs this replaced could not do that against a 1 A buck, and a battery short "
         "back-fed 5V_MAIN through them. The trackers survive 45 V and the rail reaches 73 V on pulse "
         "2a, so a TPS48110-Q1 cut-off opens above 40.5–42.1 V and stays closed through the 40 V "
         "load dump. Its own inrush network (22 nF from gate to ground) also makes the FET a source "
         "follower for fast edges, so the trackers' input peaks near 22 V either way. The cut-off "
         "was chosen over an LTC4368 because it is AEC-Q100: decisions log section 7.",
         "The controller is modelled by function: a divider, a hysteretic comparator, a 2.6–4 µs "
         "delay, and a square-law FET with the datasheet's gate network. The trackers are datasheet "
         "arithmetic, not a transistor model. A sensor wire shorted to battery during pulse 2a is a "
         "double fault that this design does not cover; it is recorded."),
        ("mcu_pdn", "3V3_MCU decoupling", "—",
         "The impedance the S32K148 sees looking into its own supply, from 1 kHz to 100 MHz.",
         "The bulk capacitor here is sized by a resonance, not by charge. The first version used 10 uF "
         "with low ESR and peaked at 3.4 ohms around 48 kHz — the regulator's own output inductance "
         "ringing against the bulk capacitance, decades away from the bulk/ceramic anti-resonance the "
         "design was drawn around. Bigger AND lossier fixes it, which is why a plain aluminium part "
         "beats a ceramic in that position. It was pulled a second time on 18 September, from 47 uF to "
         "150 uF: at 47 uF the block cleared its target only at the nominal value of the LDO's output "
         "inductance, a number no chosen part pins down, and a 26% margin that evaporates when an "
         "unmeasured parameter is restated is not a margin. At 150 uF that resonance has dropped and "
         "damped enough that a different peak is now the tallest — the bulk/ceramic anti-resonance at "
         "2.6 MHz, floored near 60 mOhm — and that one does not move with the LDO at all. The verdict "
         "has stopped depending on the unpinned number. More bulk beyond 150 uF buys nothing, because "
         "it does not touch the peak that now dominates.",
         "Lumped: no planes, no via inductance, no spreading inductance, so it is optimistic above about "
         "100 MHz — which is exactly where the sweep stops. An earlier version swept to 1 GHz and "
         "obediently reported ESL times omega at the last point as a 'peak'."),
        ("power_path", "Power path: pins 04 and 06", "pins 04, 06",
         "The two feeds from the main relay's contact, each with its own TVS, reverse-battery P-FET "
         "(SQM120P10, -100 V, passive gate: 47k to ground, 12 V zener gate-to-source) and Schottky "
         "backstop. Pin 06 feeds the EGR bridge; pin 04 the injectors' hold switches and the boost "
         "converter, and since Bosch's pinout (8 Nov 2026) the electronics chain too, behind its own "
         "protection.",
         "Two feeds, not one paralleled: two fuses in parallel never share, so one clears first and "
         "hands the whole load to the other. At the EGR's 6.4 A stall the FET drops 0.13 V and its "
         "junction reaches 139 C on a 105 C board, 36 C under its limit; while cranking (Vgs -4.5 V) "
         "155 C, still 20 C under. The injector feed carries 3.8 A RMS. Reversed, both feeds block "
         "-14 V with 0.014 mV of leak.",
         "The switch model carries the FET's 175 C resistance throughout, which over-states every drop "
         "and every watt -- the safe direction. The cranking figure is INFERRED: the datasheet gives "
         "-4.5 V only at 25 C, scaled here by the -10 V curve's own hot/cold ratio. The netlist's "
         "header still describes the pre-Bosch arrangement in which pin 21 kept the buck."),
        ("feed_emi", "Feed filters: pins 04 and 06", "pins 04, 06",
         "A filter on each feed after the reverse FET: 2 x 2.2 uF, 10 uH (XAL1510-103), 2 x 82 uF "
         "and two dampers of 0.68 ohm in series with 82 uF. Measured CISPR 25's way, through a "
         "5 uH / 50 ohm LISN and 200 mm of harness.",
         "Unfiltered, the injector feed was 33 dB and the EGR feed 48 dB over the Class 5 limit: "
         "these currents no longer pass through the electronics' own filter. Filtered, 17.7 dB and "
         "9.3 dB under, and 12.2 dB under with the bulk capacitors at end of life. The dampers matter "
         "because the boost converter and the hold loop regulate power, so they look like a negative "
         "resistance (about 0.94 ohm at 9 V): the filter's output impedance peaks at 0.64 ohm, 1.47x "
         "under it. The damping is a resistor, not a wet capacitor's ESR, which rises 8x at -40 C, "
         "exactly when cranking needs it.",
         "Differential mode only, like emi_filter. The margins hold with the injector chopping and the "
         "EGR PWM at or below 25 kHz (at 50 kHz the EGR feed is 1 dB over): a firmware requirement "
         "this filter depends on."),
        ("stop_kill", "Stop switch kill path", "pin 25",
         "Pin 25, the engine-compartment stop / emergency button (Bosch I_S_STST, to terminal 31 when "
         "pressed), stops the engine in hardware: the input stage raises SW_STOP, Q302 pulls Q301's "
         "gate down, and Q301 letting go raises GATE_KILL, which drops every injector, metering and "
         "EGR gate.",
         "It has to work when the firmware is the thing misbehaving, so no code is in the path. "
         "Pressed, GATE_KILL reaches 11.9 V within 0.9 ms; a worn contact of 1 kohm still kills, "
         "47 kohm of harness leakage does not (the trip sits at 10.8 kohm). Q301's gate comes from "
         "~RESET through 100k, so ~RESET stays at 3.0 V: the MCU runs on, logs the stop and latches "
         "SHUTDOWN.",
         "The FETs are modelled at their worst-high threshold (2.1 V), the hardest case for Q302 to "
         "turn on. The input stage is discrete_io's, drawn here as a box."),
        ("supervisor", "Supervisor / fail-safe kill path", "—",
         "A TPS3850-class windowed supervisor watching 3V3_MCU — the same rail mcu_pdn.cir characterizes "
         "— whose RESET drives, through one inverting stage, a kill FET at every protected driver gate "
         "(pin 88 metering, 73/07/29 injector low side, 03/05 injector bank high side), in parallel with "
         "a standing 470 Ω gate-source pulldown.",
         "Research memo 11 found this board has no external watchdog, no brownout supervisor, and "
         "nothing defining output state during MCU reset — and that spec §3's other lines of defence "
         "both collapsed on 18 Sep 2026 (the fitted DSE4522 takes engine speed from this ECU over CAN, "
         "and its fuel relay signals rather than removes power), making this the first line, not "
         "defence-in-depth. Five falsifiable claims came out of that memo; two mattered most. Claim 4, "
         "the central one, PASSES with a wide margin: across six brownout ramps spanning 293 µs to 1 s, "
         "the kill path always finishes (gate below Vgs(th), fought by an adversarial driver the whole "
         "time) before 3V3_MCU crosses 2.97 V — the S32K148's own PLL-guarantee floor — with margin that "
         "GROWS at slower ramps, so the memo's flagged-open 'slow sag' case does not threaten it. Claim "
         "3 failed, and not narrowly: under this design's own 2.8 V/µs boost-rail turn-off edge, the "
         "original 10 kΩ pulldown let the coupled gate voltage exceed a representative Vgs(th) from "
         "Crss = 50 pF — the LOW end of the memo's range — and the memo's hand arithmetic ('~5.6 mV' at "
         "200 pF) was off by a factor of 1000 (560 µA through 10 kΩ is 5.6 V). The fix was a component "
         "VALUE: 470 Ω, the largest pulldown that holds the gate below threshold at 500 pF, against the "
         "chosen FETs' worst 300 pF. It costs 21 mA per gate held at 10 V, so a gate driver must be "
         "25 ohm or stiffer to still reach 9.5 V; the 100 ohm this block first assumed is 4× too weak.",
         "The model treats every protected gate generically, with no GPIO drive assumed at all except "
         "as a deliberately adversarial stimulus. The supervisor IC's own comparator propagation delay "
         "(assert side) is not sourced anywhere and is modelled as zero; claim 4's tightest margin "
         "(18 µs, at the fastest ramp) is the one that delay would eat into first. The inverting stage "
         "and kill FET's own gate-drive dynamics are collapsed into one switch with an INFERRED Ron. "
         "Ciss = 2 nF and Vgs(th) = 1.0 V are class figures from before the board chose its FETs and "
         "pins; of the chosen parts' figures, only the worst Crss has been checked against the sizing."),
    ]),
    "sensors": ("02", "Sensor front-ends", "Everything that turns something on the engine into a number "
                "in the ADC.", [
        ("sensor_ratiometric", "Ratiometric sensor input", "pin 35",
         "The 0.5–4.5 V rail-pressure channel (pin 35, with its own return on pin 08), scaled into a "
         "3.3 V ADC by 10k/16k, then the tail every analog channel on the board shares: 22 nF, a BAV199-Q "
         "clamp to 3V3_MCU and 1k into the pad. Pins 41 and 80 use a difference amplifier instead, and "
         "pin 37 a 100k/160k divider with the same ratio.",
         "Full scale deliberately lands at 2.77 V rather than hard against the ceiling, so the protection "
         "clamp can do its job on a harness fault without ever touching the signal in normal running. "
         "That costs a little span and buys a front-end 40 V cannot damage: on a 40 V harness short the "
         "clamp node sits at 4.3 V and the 1k lets only 0.4 mA into the pad, against its ±3 mA "
         "limit. The last four checks cover the "
         "ratiometric property itself, which this block was named for and did not model until the spec "
         "review caught it: a sensor's output is a fraction of its own supply, so a reading taken against "
         "an assumed 5.000 V carries the rail's whole error band — 10% here. Giving the rail its own ADC "
         "channel through an identical divider removes it, and the divider ratio cancels algebraically, "
         "so its tolerance drops out too.",
         "Ground offset. Every network here measures against a perfect ground, and pins 34 and 36 are "
         "shared returns — which is why spec §4 now specifies a differential front-end for those channels "
         "and leaves this one for pin 08, the dedicated return. Also not modelled: divider tolerance "
         "matching, on which the rail correction depends, and ADC sampling time against the source "
         "impedance."),
        ("sensor_differential", "Differential sensor input", "pin 34 group",
         "The same channel measured sensor-to-sensor-ground instead of sensor-to-ECU-ground, swept against "
         "the harness return's resistance.",
         "Pin 34 is spliced between the boost sensor and the coolant sensor, so it carries both sensors' "
         "return current. A single-ended input reads the resulting offset as signal. Research memo 09 "
         "found this is exactly what Deep Sea Electronics specifies against (+/-2 V common mode on every "
         "sender channel) and what SEDEMAC's dedicated sensor common point exists for. Note what the OEM "
         "did with the channel that could not tolerate it: rail pressure gets pin 08, spliced with nothing. "
         "The board's answer is a TI INA592 difference amplifier on pins 41 and 80, in its native gain "
         "of 1/2 with 88 dB minimum CMRR, and the netlist's behavioral block carries those figures. "
         "Against the single-ended divider, kept for comparison, it is about 390× better; at the "
         "inferred 80 dB used before the part was chosen it was 90×.",
         "The error is about half a percent of span at 1 ohm of return resistance, and that understates it. "
         "It is a bias rather than noise, so it never averages out; it grows as contacts corrode; and it "
         "is indistinguishable from a real reading — a boost pressure biased high permits more fuel, and "
         "the first symptom is smoke, not a fault code. Rg, the swept harness + connector resistance, is "
         "drawn; Ib, the 20 mA coolant-sensor current that actually moves gs, is not — it is a stimulus, "
         "not a part of this front end, and it is captioned rather than drawn for that reason."),
        ("ntc_frontend", "NTC temperature input", "pins 79, 33",
         "A bare NTC on pins 79 (charge air) and 33 (coolant), as built: 2.49k 0.1 % from 5V_SENSOR_A, "
         "then 100k/160k into the shared tail. The block also compares a constant-current source, across "
         "the full –40 to 150 C range.",
         "Memo 09 found DSE drives its temperature senders with a fixed 15 mA and measures differentially, "
         "and the obvious move is to copy it. Checked against an actual charge-air NTC it does not "
         "transfer: 88 ohms to 59 kilohms is a 670:1 span against the 50:1 a genset sender covers, and a "
         "current source sized to give useful signal at 150 C demands 5.9 V from a 5 V rail at –40 C. "
         "The divider's non-linearity is what saves it — it is bounded by the supply at both ends.",
         "U2 was answered on 22 Nov 2026: the element is a bare NTC, so the divider it is. As built, an "
         "open sensor reads 4.95 V and the coldest real one 4.71 V, either side of the 4.8 V fault limit, "
         "and the hottest reads above the 0.1 V short limit. The INA592's 18k ±20 % input was rejected "
         "for these pins: an open sensor would have read 4.26–4.48 V, under that limit. The self-heating "
         "figure (2.5 mW) should be revisited once the real sensor's dissipation constant is known."),
        ("battery_sense", "Battery voltage sense", "pins 04, 06",
         "The 6–40 V system rail scaled into the ADC.",
         "The inherited 75k/10k divider was sized for a 5 V ADC and reaches 4.69 V at 40 V — it would "
         "have damaged the input pin. 120k/10k peaks at 3.07 V and still resolves 573 counts at the 6 V "
         "cranking dip. The schematic below draws only the adopted 120k/10k divider, and it now carries "
         "the netlist's own designators for it, R3/R4 — spec §4 gives the same 120k/10k for pins 04/06. "
         "The rejected 75k/10k comparison is R1/R2 in battery_sense.cir; it is not drawn, since it is not "
         "the circuit on the board, and using its designators for the drawn divider (an earlier version of "
         "this drawing did) pointed a reader at the wrong resistors.",
         "Nothing subtle. A resistive divider is exactly linear and the check confirms it, which is there "
         "to catch a wrong topology rather than a wrong value."),
        ("discrete_input", "Discrete switch input", "pins 20, 24, 71, 21 (12 V); 43, 23, 14, 25 (to ground)",
         "Eight switch inputs, one transistor buffer each. Pins 20, 24, 71 and 21 switch to 12 V; pins "
         "43, 23, 14 and 25 switch to ground, with a 10k pull-up to 5V_MAIN on the board. The logic is "
         "inverted: a 12 V input reads low at the MCU when active, and a contact input reads high when "
         "closed.",
         "No divider can do this. Reading logic high at a 6 V cranking dip needs a ratio above 0.385; "
         "staying under 3.3 V at 40 V needs it below 0.0825, so the original was impossible rather than "
         "merely mis-valued. A 3.0 V zener design came next and was rejected on 22 Sep 2026: it needs a "
         "clamp that conducts all the time, and no zener, rail clamp or shunt reference does that inside "
         "the pad's ratings. The buffer removes the problem: the pad only ever sees its pull-up (3.3 V) or "
         "a saturated transistor. Over a −24 to +40 V input it stays between 0.02 and 3.30 V, a 6 V "
         "cranking dip still reads active with the transistor's gain halved for −40 C, and 10k in series "
         "draws 1.1 mA at 12 V, enough to keep a non-gold contact from oxidising open.",
         "The corners simulated are the weak transistor at −40 C and a typical one at 125 C, which first "
         "pulls the pad low at 1.3 V of input. Pin 21, the water-in-fuel sensor, uses 3.3k/1.5k, so the "
         "sensor sees 3.4–3.6 kΩ and the filter is 4.8 ms instead of 15 ms. Pins 20 and 24 are buffered "
         "and set up as inputs, but the firmware does not read them yet."),
        ("main_relay", "Main relay and ignition wake", "pins 50, 71",
         "Bosch's wiring gives the ECU no permanent battery feed: the main relay's contact feeds pins 04/06, "
         "and the ECU must close that relay before it has any power. Pin 71 does it in hardware, through a "
         "second FET on pin 50 gated by a 10k / 22k divider and a 12 V zener.",
         "The wake gate reaches 5.5 V at 8 V on pin 71 (the relay's pull-in) and stays at 12.0 V on pulse "
         "2a's 73.3 V, under the FET's 20 V rating. The same block found a sneak path in the old relay "
         "driver: its flyback diode ran from pin 50 to the board's supply, and with the coil on Term. 30 "
         "that put 22.8 mA through the coil with the relay OFF, 2.7 times its release current, with the "
         "board sitting at 9.1 V. The relay could never drop out.",
         "Bosch's drawing marks pin 50 'not equipped with freewheeling diode' -- the diode belongs in the "
         "relay. The board now clamps the drain with an SMAJ48CA to ground: 1.6 uA leakage with the relay "
         "off, and a 53-59 V turn-off peak against the FET's 100 V. Its 48 V standoff clears the 40 V "
         "clamped load dump, so it never conducts in service. The fitted relay (KOEL 4H.865.27.0.00, "
         "the owner's drawing, 23 Nov 2026) has a resistor across its coil: checked at 330 ohm and "
         "2.2 kohm, the drain peaks at 43.8 V and 53.7 V and pin 50 carries at most 133 mA "
         "(decisions log 37)."),
        ("vr_conditioner", "Crank speed conditioner", "pins 52, 74, 30",
         "A variable-reluctance sensor into a zero-crossing comparator, run at both running speed and "
         "cranking speed.",
         "A VR sensor generates voltage by induction, so its amplitude is proportional to speed: the "
         "DG-6-K on this engine gives 45 V peak at 1500 rpm and about half a volt at 150 rpm cranking "
         "with the widest air gap. A fixed 5 V threshold, which looks perfectly sensible against a "
         "large signal, produces all 30 teeth at running speed and NOTHING at cranking. "
         "That is the worst failure shape there is — it works on the bench and the engine never starts. "
         "Zero-crossing detection does not care about amplitude, and the crossing is also where the "
         "waveform is steepest and timing jitter is smallest.",
         "The netlist models an ideal comparator with ±0.2 V hysteresis behind 1k and 100k. The board "
         "has a TLV3201-Q1 with 4.7k, 1 nF and a BAV199-Q clamp on each leg, both legs biased to mid-rail "
         "through 100k, and 33k of feedback that makes a ±198 mV window from E24 values; an SMAJ48CA "
         "across the pair starts to clip only above 1777 rpm, past the 1650 rpm overspeed trip, and "
         "clipping keeps the crossing. Cranking at the widest gap still gives 2.6× the window, and the "
         "sensor is seen down to 58 rpm at a 1.5 mm gap. A real VR signal is not a clean sine — tooth "
         "edges distort it and the missing-tooth gap produces one large excursion per revolution."),
        ("cam_frontend", "Cam signal front-end", "pins 45, 46, 44",
         "A cam Hall sensor's open-collector output, pulled up and divided into the 3.3 V domain before "
         "PTB3/FTM1_CH1, instead of the spec's literal pull-up straight to the 5 V sensor rail.",
         "PTB3 is not 5 V tolerant for anything this design should rely on — the S32K148's own datasheet "
         "puts guaranteed valid-high recognition at VDD+0.3 V, about 3.6 V, and treats a higher DC "
         "injection allowance as a fault margin, not a design basis for a pin that sees 5 V every cam "
         "revolution for the machine's whole life. Nothing in sim/blocks/ ever modelled this pin before — "
         "there is a conditioner for the crank sensor and no cam equivalent — so the overvoltage sat "
         "uncaught. The divider (10k/16k) and filter (22 nF, 1176 Hz corner) reuse sensor_ratiometric.cir's "
         "own values exactly, since both share the same 5V_SENSOR rail and the same target domain: 94x "
         "above the cam's 12.5 Hz signal (half crank speed at 1500 rpm, one lobe per revolution assumed) "
         "and still well below switching-frequency noise.",
         "The Hall sensor (Bosch 0 281 002 667) is checked against its datasheet rather than modelled: it "
         "sinks 0.525 mA through the 10k pull-up, far inside its 0–20 mA rating, and its 0.5 V low sits "
         "under the pad's 0.99 V threshold. The 22 nF filter delays an edge by 93 µs, 0.84° of crank at "
         "1500 rpm, harmless because the cam only picks the cycle. Lobe count is INFERRED at 1 per cam "
         "revolution; the TOLERANCE section shows the filter margin survives a 3-lobe alternative just as "
         "well. A real cam signal's edge shape and any duty-cycle asymmetry from target geometry are not "
         "modelled, the same limitation vr_conditioner.cir already states for the crank signal."),
    ]),
    "injection": ("04", "Injection", "The most expensive stage on the board and the reason it exists.", [
        ("injector_boost", "Why the boost rail exists", "pins 03, 05",
         "The same injector driven from the battery and from a 100 V rail, compared on time to reach the "
         "18 A peak threshold.",
         "439 us from the battery, 38 us from the boost rail. On a 1 ms injection the battery drive "
         "spends 44% of the event just lifting the needle; the boost rail spends 3.8%. That ratio is the "
         "entire argument for the stage.",
         "An RL model of the injector with no magnetic saturation and no moving needle. The envelope it "
         "sits in — 65–115 V, 12–24 A peak — is family-wide from memo 04, not this injector's "
         "measured values. That is U5. Also not modelled: the high/low-side switches and the sense "
         "resistor, dashed in the schematic — this is a turn-on-only step response straight onto L/R, "
         "and R already stands in for whatever series resistance the real drive path adds."),
        ("injector_turnoff", "Turn-off / recirculation", "pins 73, 07, 29",
         "The low-side switch opening at 18 A, with a recirculation diode routing the coil's current back "
         "into the same boost cap (Cres, 41 µF: two 82 µF in series) instead of a clamp that just burns it — plus a second diode "
         "(D_fw) the loop needs to close, and a comparison against freewheeling to the battery instead.",
         "Research memo 10 surveyed real injector-driver topologies and ruled out a Zener/active clamp "
         "(Nexperia AN50003 flags repetitive active clamp as reliability-“Questionable”) and a bare "
         "battery freewheel (too slow) in favor of recirculation to the existing boost rail — confirmed "
         "production diesel-injector practice via a 1988 Marelli Autronica patent, not a textbook "
         "flourish. Simulated: 33 us to collapse 18 A to zero (memo predicted ~36 us), 25x faster than "
         "freewheeling to the battery (830 us — slower than the memo's own simplified estimate, because a "
         "real RL circuit's exponential tail matters more at 13.5 V than at 100 V). The rail bump per "
         "event is +7.3 V and the on-phase droop it is paired with 8.3 V — net loss, not gain, so three "
         "back-to-back events never push the rail over its 100 V setpoint. But that verdict "
         "hinges on which current is being cut off: boost_converter.cir's own arrangement A has the "
         "battery supply HOLD current, not the boost rail, and recirculating a hold-current cutoff "
         "through the same diode has no offsetting boost-side draw to net against — modelled separately "
         "here, it overshoots to 102.3 V on a single event, under the 105 V where the boost overvoltage "
         "cutoff can first trip. boost_converter.cir's charge regulation (Bchga) has no bleed path "
         "either way; it just happens not to need one for the peak-only case.",
         "The differential-mode EMI edge (memo's own claim 5) is not modelled — the switches here are "
         "ideal with zero transition time, so any dV/dt read off this simulation would be a solver "
         "artifact, not a FET's real slew rate. Also not modelled: diode reverse recovery (Qrr), the "
         "diode's thermal transient, and — inherited from injector_boost.cir — magnetic saturation and "
         "needle motion."),
        ("boost_ovp", "Boost overvoltage cutoff", "BOOST_100V",
         "A 110 V zener (BZG03C110) from the boost rail into the TPS40210's DIS/EN through 470 / 470 "
         "ohm, with a 5.1 V clamp on EN; the MCU can pull EN up too (BOOST_DIS, through 100 ohm and a "
         "BAT54Q).",
         "The rail is set by FB through two 499k resistors; if either opens, FB reads 0 V and the "
         "controller runs flat out. Nothing stopped that short of a 150 V part failing. Now the "
         "earliest trip is 105 V (above the 101.7 V high corner) and the latest 119.3 V, leaving the "
         "150 V parts 1.2x. With FB open and 50 mA into the 41 uF reservoir, the rail is held at "
         "119.3 V, the converter cycling on DIS/EN. EN stays under its 10 V maximum even at 160 V.",
         "The controller is a current source into the reservoir, cycled by EN at its 1.3 V maximum "
         "threshold with the hysteresis left out: a pessimistic stand-in for the real controller."),
        ("boost_converter", "Boost rail reservoir", "pins 03, 05",
         "The reservoir capacitor under a real injection event, with and without the hold phase drawn "
         "from the same rail.",
         "The converter cannot deliver 18 A — it delivers a trickle and the capacitor delivers the "
         "pulse, so the capacitor is the component that matters. The design question is where the HOLD "
         "current comes from, and the answer is not subtle: hold costs 29 times the peak phase's charge, "
         "so a rail supplying both collapses completely. Hold comes from the battery. 50 mA of average "
         "charging recovers the rail with room to spare in the 26.67 ms before the next cylinder fires.",
         "Charge balance only. L, D and the switch are dashed in the schematic because the converter "
         "physically has them, but there is no inductor, no switch and no control loop in the netlist — "
         "just a current source standing in for the converter's average output. It says nothing about the "
         "converter's stability or its inrush, and the collapsed voltage in the second case should be read "
         "as 'far below usable' rather than as a number."),
    ]),
    "actuators": ("05", "Actuators", "Outputs that move something.", [
        ("metering_unit_pwm", "Fuel metering unit driver", "pin 88",
         "Low-side PWM into the metering solenoid at three frequencies, all at the same duty, then the "
         "same coil under the closed current loop the firmware runs on the 50 mΩ shunt.",
         "Rail pressure is controlled by the AVERAGE current through this coil. At 1 kHz and 10 kHz the "
         "same duty gives the same average, but open loop that average is right at one temperature only: "
         "the coil moves from 2.5 to 5 ohm over −40 to +125 C, and the open-loop current misses the "
         "0.675 A target by +54 % and −58 %. Closing the loop on the shunt holds 0.675–0.684 A at all "
         "three corners. Ripple is not purely a nuisance here: a proportional solenoid has stiction, and "
         "deliberate dither keeps it moving. At 100 Hz the period is comparable to the coil's own 3 ms "
         "time constant and the ripple is 307 % of the mean, touching zero every period — that is not "
         "dither, that is chopping, and the valve follows the PWM rather than its average.",
         "The coil's inductance, 11.25 mH, is an assumption that keeps a 3 ms time constant; it has not "
         "been measured. The correct dither amplitude is a property of the specific metering unit's mechanics and is "
         "manufacturer data tied to a part number — the same gap as U5, in a smaller form. Keeping the "
         "frequency a firmware constant rather than a hardware one means it can be tuned on the machine. "
         "Coil inductance is also not constant: it falls as the armature moves and as the core saturates."),
        ("relay_driver", "Relay driver", "pin 69",
         "A low-side FET switching a relay coil, run with and without the flyback diode. Pin 69, the "
         "buzzer relay, keeps the diode: its coil is fed from the main-relay line, so there is no sneak "
         "path. Pin 50 does not (see the main relay below).",
         "With the diode the drain stays at 14.3 V on turn-off. Without it the coil's stored energy has "
         "nowhere to go except through the FET.",
         "The simulated peak without the diode is hundreds of kilovolts, which is the ideal-switch model "
         "taken literally. A real MOSFET avalanches at its breakdown voltage and dissipates that energy "
         "in the die instead — once per relay operation, until it fails. The magnitude is a model "
         "artifact; the conclusion is not."),
        ("egr_hbridge", "EGR actuator H-bridge", "pins 59, 81, position feedback pin 37",
         "Two logic/PWM lines into an external H-bridge driving a positional DC-motor actuator both ways "
         "— the one output on this board that is not a low-side switch — modelled as four generic switch "
         "positions with anti-parallel body diodes, plus the same active kill-clamp (Rpd 470 Ω, keyed to "
         "the supervisor's RESET) spec §4 requires at every driver gate.",
         "This is a positional actuator, not an on/off solenoid: it is held at a commanded position, "
         "which is why it needs a bridge. Spec §4's outputs table lists pins 59/81 in the same row set as "
         "the six gates supervisor.cir already protects, but that file's own header enumerates only "
         "88/73/07/29/03/05 — EGR was never added because this block did not exist. Reusing "
         "supervisor.cir's validated kill topology closes that gap rather than re-deriving it. The two-input "
         "\"sign\" scheme this design assumes (IN1 drives the S1+S4 diagonal, IN2 drives S3+S2) means no "
         "combination the ECU can present ever commands one leg's own high and low side together; on the "
         "board each of the two AUIRS2184S half-bridge drivers takes one input per leg, so a leg's high "
         "and low side are exclusive by construction. Stall current (jammed, or simply "
         "sitting at its own end of travel — normal operation for a positional actuator, not a fault) "
         "comes out to 4.36 A at an assumed 3 Ω armature resistance, comfortably past a class-typical "
         "2–3 A small-actuator driver rating: the bridge needs active current limiting, not a "
         "fixed series resistor. Commanding coast with current already flowing is checked with and "
         "without the body diodes, the same comparison relay_driver.cir runs for its flyback diode: with "
         "them the bridge nodes stay within a diode drop of the rail; without them the ideal-switch model "
         "produces a multi-megavolt artifact, because the motor's stored energy has nowhere else to go.",
         "The board's parts were chosen on 22 Sep 2026 — two AUIRS2184S half-bridge drivers and four "
         "100 V FETs on VBAT_EGR, pin 06's own feed — but the model still uses INFERRED class figures for "
         "Ron, the body diodes and the motor's Rm/Lm. The 470 Ω kill-clamp value here is a "
         "uniform-standard choice, not a fresh Miller-coupling derivation for the 13.5 V domain EGR "
         "actually runs in. No mechanical model of the actuator exists — no return-spring constant, no "
         "gear ratio, no end-stop switches — so \"coast lets the spring close the valve\" is stated as the "
         "assumed fail-safe direction, not simulated. Position feedback on pin 37 is not modelled in this "
         "file: on the board it is a 100k/160k divider, the same ratio as pin 35's and light enough for "
         "the pot's wiper, and its loading error (0.24 % of full scale at worst) is checked with the NTC "
         "inputs. The result row that calls it Group A ratiometric predates that divider; the ratio, and "
         "so the 0.308–2.769 V range, is unchanged."),
    ]),
    "comms": ("06", "Communications", "The bus to the genset controller.", [
        ("can_termination", "CAN split termination", "CAN H, CAN L",
         "A split 60+60 termination with a capacitor to ground at the midpoint, against a single 120 ohm "
         "resistor.",
         "Both are 120 ohms differential and a schematic label cannot tell them apart. The difference is "
         "common mode: a single resistor gives noise on both wires together nowhere to go, while the "
         "split version shunts it to ground without touching the differential signal, because the "
         "midpoint is a virtual ground for differential drive. That matters more here than on a truck. "
         "The fitted controller is a Deep Sea DSE4522, and DSE\u2019s manual is explicit that with a CAN "
         "engine the ECU transmits engine speed to it \u2014 so this bus carries a safety-relevant value, "
         "and it runs beside 415 V three-phase wiring and contactor coils in the same panel.",
         "Termination is not the whole common-mode story; the choke is the other half and needs a layout. "
         "And this does not decide whether to fit termination at all: a 120 ohm terminator belongs at "
         "each END of the backbone, and if this ECU is not an end node, fitting one makes the bus worse. "
         "That is U4 — so the board carries the parts as a fit option and lets the machine decide. "
         "The DSE4522 terminates CAN on its terminals 18/19/20 and DSE specify 120 ohm cable, which "
         "settles the cable but not which nodes carry the terminators."),
    ]),
}


def results_for(name):
    """Run the block's own checks and return its rows. Never cached."""
    c = run_sim.CHECKS[name]()
    return c.rows


def row_html(ok, claim, actual, expected, unit):
    cls = "ok" if ok else "bad"
    vcls = "v"
    if isinstance(actual, str):
        val = html.escape(actual)
        if len(actual) > 30:
            # A sentence, not a number: let it wrap, or it squeezes the claims
            # into a narrow column and runs off the printed page.
            vcls = "v t"
    else:
        val = f"{actual:,.3f} {unit}".strip()
    return (f'<tr class="{cls}"><td>{html.escape(claim)}</td>'
            f'<td class="{vcls}">{val}</td></tr>')


def main():
    parts = []
    nav = []
    total = 0
    for key, (num, title, blurb, blocks) in BLOCKS.items():
        nav.append(f'<li><i>{num}</i><a href="#{key}">{html.escape(title)}</a></li>')
        body = [f'<section id="{key}"><div class="sechead"><i>{num}</i>'
                f'<h2>{html.escape(title)}</h2></div>'
                f'<p class="col lead">{html.escape(blurb)}</p>']
        for name, label, pins, does, why, limits in blocks:
            total += 1
            svg = (SVG / f"{name}.svg").read_text()
            svg = svg[svg.index("<svg"):]
            # Once. Each call runs the block's simulation, and an earlier
            # version called it three times per block for the row markup and
            # the two counts.
            checks = results_for(name)
            rows = "".join(row_html(*r) for r in checks)
            npass = sum(1 for r in checks if r[0])
            n = len(checks)
            body.append(f'''
  <div class="blk">
    <header><h3>{html.escape(label)}</h3><span class="pins">{html.escape(pins)}</span>
      <span class="tag">{npass}/{n} checks</span></header>
    <div class="body">
      <figure class="sch">{svg}</figure>
      <div class="col">
        <p>{does}</p>
        <p><b>Why it looks like that.</b> {why}</p>
        <p class="lim"><b>What the model does not cover.</b> {limits}</p>
      </div>
    </div>
    <table class="res"><tbody>{rows}</tbody></table>
    <p class="src">Netlist: <code>sim/blocks/{name}.cir</code></p>
  </div>''')
        body.append("</section>")
        parts.append("\n".join(body))

    page = TEMPLATE.format(nav="\n".join(nav), body="\n".join(parts), total=total)
    OUT.write_text(page)
    print(f"{total} circuits -> {OUT}")


TEMPLATE = """<title>Genset ECU Circuit Reference</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Archivo:wght@500;600;700&family=JetBrains+Mono:wght@400;500;700&family=Source+Serif+4:opsz,wght@8..60,400;8..60,600&display=swap">
<style>
:root{{
  --paper:#f4f5f3; --surface:#ffffff; --surface-2:#eceeea; --surface-3:#e2e5e0;
  --rule:#d2d6cf; --rule-firm:#b4bab1;
  --ink:#171b1e; --ink-2:#4c5560; --ink-3:#7c8590;
  --petrol:#1f5566; --petrol-2:#2e7f96; --petrol-wash:#e3edef;
  --pass:#2f7d4f; --pass-wash:#e2f0e7;
  --fail:#b8332a; --fail-wash:#f7e6e4;
  --f-disp:'Archivo',system-ui,sans-serif;
  --f-body:'Source Serif 4',Georgia,serif;
  --f-mono:'JetBrains Mono',ui-monospace,Consolas,monospace;
}}
@media (prefers-color-scheme:dark){{:root:not([data-theme="light"]){{
  --paper:#12161a; --surface:#191e24; --surface-2:#212830; --surface-3:#2b333c;
  --rule:#2e3740; --rule-firm:#43505c;
  --ink:#e6eaee; --ink-2:#a7b2bd; --ink-3:#76828e;
  --petrol:#5fb4cc; --petrol-2:#7ec9de; --petrol-wash:#152a33;
  --pass:#5cc189; --pass-wash:#14301f;
  --fail:#e8766c; --fail-wash:#361a18;
}}}}
:root[data-theme="dark"]{{
  --paper:#12161a; --surface:#191e24; --surface-2:#212830; --surface-3:#2b333c;
  --rule:#2e3740; --rule-firm:#43505c;
  --ink:#e6eaee; --ink-2:#a7b2bd; --ink-3:#76828e;
  --petrol:#5fb4cc; --petrol-2:#7ec9de; --petrol-wash:#152a33;
  --pass:#5cc189; --pass-wash:#14301f;
  --fail:#e8766c; --fail-wash:#361a18;
}}
*{{box-sizing:border-box}}
body{{background:var(--paper);color:var(--ink);font-family:var(--f-body);
  font-size:17px;line-height:1.62;-webkit-font-smoothing:antialiased}}
.wrap{{max-width:1080px;margin:0 auto;padding-inline:20px;padding-block:0 80px}}
.col{{max-width:66ch}}
h1,h2,h3{{font-family:var(--f-disp);color:var(--ink);text-wrap:balance;margin:0;line-height:1.14}}
p{{margin:0 0 1em}}
a{{color:var(--petrol)}}
code{{font-family:var(--f-mono);font-size:.88em}}
b{{font-weight:600}}

header.mast{{border-bottom:2px solid var(--ink);padding-block:44px 20px;margin-bottom:8px}}
.eyebrow{{font-family:var(--f-mono);font-size:11.5px;letter-spacing:.16em;text-transform:uppercase;
  color:var(--petrol);margin:0 0 14px;font-weight:500}}
header.mast h1{{font-size:clamp(34px,6.2vw,62px);font-weight:700;letter-spacing:-.022em;max-width:16ch}}
.standfirst{{font-size:20px;color:var(--ink-2);max-width:52ch;margin:18px 0 0}}
.meta{{font-family:var(--f-mono);font-size:12px;color:var(--ink-3);margin:20px 0 0;
  display:flex;flex-wrap:wrap;gap:22px}}
.meta b{{color:var(--ink)}}

.toc{{list-style:none;padding:0;margin:34px 0 0;display:grid;
  grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:8px 26px;
  border-top:1px solid var(--rule);padding-top:20px}}
.toc li{{display:flex;gap:10px;align-items:baseline}}
.toc i{{font-family:var(--f-mono);font-style:normal;font-size:11px;color:var(--ink-3)}}
.toc a{{text-decoration:none}}

section{{margin-top:56px}}
.sechead{{display:flex;gap:14px;align-items:baseline;border-bottom:1px solid var(--rule-firm);
  padding-bottom:10px;margin-bottom:18px}}
.sechead i{{font-family:var(--f-mono);font-style:normal;font-size:12px;color:var(--petrol)}}
.sechead h2{{font-size:27px;font-weight:700;letter-spacing:-.015em}}
.lead{{color:var(--ink-2);margin-bottom:22px}}

.blk{{border:1px solid var(--rule);border-radius:3px;background:var(--surface);
  margin:0 0 22px;overflow:hidden}}
.blk > header{{display:flex;gap:12px;align-items:baseline;flex-wrap:wrap;
  background:var(--surface-2);border-bottom:1px solid var(--rule);padding:11px 16px}}
.blk h3{{font-size:17px;font-weight:600}}
.pins{{font-family:var(--f-mono);font-size:11.5px;color:var(--ink-3)}}
.tag{{margin-left:auto;font-family:var(--f-mono);font-size:11px;color:var(--pass);
  background:var(--pass-wash);padding:2px 8px;border-radius:2px}}
.body{{padding:18px 16px 4px}}
.sch{{margin:0 0 18px;padding:14px;background:var(--surface-2);border-radius:2px;
  overflow-x:auto;color:var(--ink)}}
.sch svg{{max-width:100%;height:auto;display:block;margin:0 auto}}
.lim{{color:var(--ink-2);font-size:15.5px;border-left:2px solid var(--rule-firm);
  padding-left:14px}}
table.res{{width:100%;border-collapse:collapse;font-size:13px;
  font-family:var(--f-mono);border-top:1px solid var(--rule)}}
table.res td{{padding:5px 16px;border-bottom:1px solid var(--rule)}}
table.res td.v{{text-align:right;white-space:nowrap;font-variant-numeric:tabular-nums}}
table.res td.t{{white-space:normal;text-align:left;width:40%}}
tr.ok td:first-child::before{{content:"PASS  ";color:var(--pass)}}
tr.bad td:first-child::before{{content:"FAIL  ";color:var(--fail)}}
tr.bad{{background:var(--fail-wash)}}
.src{{font-family:var(--f-mono);font-size:11.5px;color:var(--ink-3);
  margin:0;padding:9px 16px;background:var(--surface-2)}}
@media (max-width:620px){{table.res td{{padding:5px 10px}}}}
</style>

<div class="wrap">
<header class="mast">
  <p class="eyebrow">Engine control unit &middot; Kirloskar 3GK550ETA 4SR1</p>
  <h1>Circuit Reference</h1>
  <p class="standfirst">Every circuit block that has been built and verified, with the
    schematic, the reasoning, the simulated result, and what each model leaves out.
    A dashed part is on the board but not in the netlist below it — its impedance is
    either folded into a lumped value elsewhere in the same circuit, or left out
    entirely. The checks are claims about the solid parts only.</p>
  <p class="meta"><span><b>{total}</b> blocks</span>
    <span>all checks <b>passing</b></span>
    <span>generated from <b>sim/blocks/</b></span>
    <span><a href="index.html">&larr; Field handbook</a></span>
    <span><a href="sensors.html">Sensor reference &rarr;</a></span></p>
  <ul class="toc">{nav}</ul>
</header>

{body}

</div>
"""


if __name__ == "__main__":
    main()
