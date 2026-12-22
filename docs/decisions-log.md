# Design decisions put to the owner

Every decision here was a fork the evidence could not settle on its own:
either it changed the architecture, or it traded cost against reliability.
Each entry gives the question as it was asked, the options offered, what
was chosen, and why the question existed at all.

Dates are 2026. The standing rule from 22 September — **safety and
reliability before cost, size and convenience** — is what several of
these answers turn on.

---

## 1. The harness connector

**Asked:** the specification (§7, deviation 1) called for the OEM 94-way
connector to be replaced by functionally-split sealed connectors plus an
adapter harness. The physical part had since been identified from
photographs of the machine. Keep the deviation, or put the OEM connector
on the board?

**Chosen: the OEM Bosch 94-way on the board, no adapter.** Spec deviation
1 is recorded as reversed.

**Consequence:** the board-side land pattern is now load-bearing and has
to come from a Bosch distributor. Neither part number returns a public
catalogue hit.

---

## 2. Four part-selection findings, approved together

These four were presented as recommendations and approved with one "ok"
on 22 September. Each one came out of choosing a part and discovering the
drawn circuit could not accept it.

### 2a. Where the injector and EGR current comes from — POWER-PATH

**The problem:** every high-current load (injector hold ≈10 A, EGR up to
6.4 A stall, relay coils) draws through connector pin 21, a 20 A fuse,
the EMI filter and a reverse-battery FET. The reverse-battery block sized
that FET for **5 A**, and the EMI filter block never stated a DC current
at all. A 22 µH inductor that does not saturate at 15–20 A is a large
part. Meanwhile pins 04 and 06 are separate battery feeds, fused 10 A
each in the loom, that this board uses only to measure voltage.

**Options:** move the injector and EGR supply onto pins 04/06 with their
own protection, leaving pin 21 for the electronics; or keep everything on
pin 21 and resize the fuse, filter and reverse FET for the full load,
with one contact carrying it.

**Chosen: move the high-current loads to pins 04/06.**
**Status: built 8 October 2026** (`power_path.cir`, power_input sheet).

How it was built took three more questions, recorded in §5.

### 2b. Boost converter stability while cranking — BOOST-SLOPE

**The problem:** the injector boost controller (TPS40210-Q1) adds a fixed
internal slope-compensation ramp. Its Equation 9 caps the current-sense
resistor at `VDD·L·fSW / (60·(VOUT + VD − VIN))`, and 80% of that is the
recommended value. The drawn 82 mΩ passes at 13.5 V (ceiling 99.7 mΩ) and
**fails at the 6 V cranking corner** (ceiling 44.9 mΩ, so 1.83× over):
the converter goes subharmonic exactly when the engine is being started.
Worse, a 330 µH inductor that saturates above the 2.2 A current limit is
not a part that exists in surface mount — the search found 330 µH parts
rated 0.2–0.4 A — and the buildable direction, a smaller inductor, lowers
the ceiling further (100 µH allows 30 mΩ).

**Options:** feed the controller's supply pin from the output side, which
is TI's own remedy and steepens the ramp, and use 100 µH; or accept
subharmonic operation while cranking.

**Chosen: feed VDD from the clamped output side, 100 µH.**
**Revised 8 October: 150 µH (Würth 7447709151), see §8.**
**Status: built 8 October 2026.**

### 2c. Sensor-supply protection — SENSOR-PTC

**The problem:** the requirement asked for a resettable fuse of "R25 =
3.0 Ω nominal, −30% spread". Real PTCs are not specified that way: Bourns
MF-USMF020 gives a **range, 0.40–5.00 Ω**, and at its 0.40 Ω minimum it
contributes 14% of the series resistance the fault-current ceiling
assumed. Its hold current also halves from 0.20 A at 23 °C to 0.10 A at
85 °C, against a ≥200 mA requirement.

**Chosen (first pass): a fixed series resistor sets the fault ceiling and
the fuse only trips.** This was later superseded — see decision 4.

### 2d. The 3.0 V and 3.3 V input clamps — LOWV-CLAMP

**The problem:** fifteen zeners clamp the analog, speed and discrete
inputs. They were specified at 5 mA but sit at tens of microamps, where a
sub-5 V zener's knee is soft. The datasheet allows **10 µA of leakage at
only 1 V**. On a discrete input, 10 µA through the ~28 kΩ source is
0.28 V against a logic-high margin of 0.36–0.41 V while cranking; on an
analog input it is a signal-dependent error on the ADC. The simulation's
idealised sharp-knee zener hid all of it.

**Chosen: replace them with a low-leakage clamp to the 3.3 V rail
(BAV199).**
**Status: done for the analog and cam inputs; the discrete inputs needed
a different answer — see decision 3.**

---

## 3. The discrete switch inputs

**Why it came back:** BAV199 works where a clamp only conducts on a
fault. The five switch inputs clamp **continuously**, because a 6–40 V
input cannot be divided into logic range otherwise: reading a logic high
at 6 V needs a divider ratio above 0.385, and staying under 3.3 V at 40 V
needs one below 0.0825. Those do not overlap. Three candidate clamps were
checked and all three fail:

| Candidate | Why it fails |
|---|---|
| 3.0 V zener (BZX84-C3V0-Q) | soft knee at µA; the leakage that started this |
| Rail clamp (BAV199-Q to 3V3) | parks the pad at 3.9 V continuously — beyond the pin's rating, as an operating point rather than a fault |
| Shunt reference (LM4040-Q1 3.0 V) | draws ~35 µA of bias below breakdown (TI SNOS633N, Fig. 5-4); the cranking-dip input can supply only 20 µA, so the node sags to ~2.6 V with no guaranteed bound, and it fails outright on the pull-up channels |

**Options offered:** an NPN buffer per input; a stronger drive plus the
LM4040, with special cases for the two contact-to-ground channels; or a
dedicated automotive switch-detection IC on SPI.

**Chosen: the NPN buffer.** 10 kΩ into the base, 4.7 kΩ and 4.7 µF to
ground, a BAV199-Q diode holding the base against reverse battery, and
the transistor's collector as the MCU pin with a 10 kΩ pull-up to 3.3 V.
The pad now only ever sees 0–3.3 V, and nothing on it has to conduct
continuously.

**What the safety rule changed inside this decision:** the input resistor
was first drawn at 100 kΩ, which draws 0.11 mA through a closed contact
at 12 V. Non-gold switch and relay contacts at that current oxidise into
an intermittent open — a field failure, not a bench one. 10 kΩ gives
1.1 mA. Everything is checked at the worst corner rather than typical:
hFE 30 (datasheet minimum 60, halved for −40 °C) still pulls the pad to
0.03 V from a 6 V input, and a typical part at 125 °C stays off below a
1.3 V input.

**Cost:** the logic is inverted — pad low means input active — which is
recorded in the pin map, and the failure modes (transistor open reads
inactive, collector-emitter short reads active) are handed to the
firmware plausibility spec, because one polarity cannot make every
channel fail safe.

**Status: done.**

---

## 4. The 5 V sensor supply

**Why it came back:** the fix approved in 2c does not survive the real
source impedance. The sensor rail block modelled the 5 V supply as ideal
behind 0.1 Ω, but it comes from a **1 A buck**. So:

- a shorted sensor harness hits the buck's current limit long before any
  fuse trips; 5V_MAIN collapses, 3V3_MCU follows it, and the supervisor
  shuts the engine down. One chafed wire stops the machine.
- a sensor supply wire shorted to **battery** back-feeds 24 V into
  5V_MAIN through the fuse. No series resistor or PTC prevents that.

**Options offered:**

| Option | What it buys | What it costs |
|---|---|---|
| Tracker per group + overvoltage cut-off | each group survives a short to ground *and* to battery; other groups and the MCU are unaffected | about 8 more parts |
| Series resistor + PTC (as approved in 2c) | cheapest | a harness short browns out the MCU; a battery short back-feeds the rail |
| Trackers fed directly, with a lower main TVS | fewer parts | rewrites the whole board's transient design, and needs the alternator question (U16) answered first |

**Chosen: a tracking regulator per sensor group (TPS7B4253-Q1, whose
output survives −1 to +45 V and limits at 301–520 mA, tracking 5V_MAIN to
±4 mV) behind a 100 V-class overvoltage cut-off.**

**Why the cut-off is needed:** the tracker's input pin is rated 45 V and
this board's battery rail reaches 73.3 V for 50 µs on ISO 7637-2 pulse
2a. The cheap alternatives were worked through and discarded: a series
resistor with a TVS must clamp below 45 V, so it would conduct through
the entire 400 ms load dump (about 7 J), and any series resistance breaks
the 0.52 V of dropout headroom at a 6 V cranking input; an emitter or
source follower loses its own Vbe/Vgs at that same corner. A cut-off
instead disconnects for the 50 µs pulse, while a 47 µF capacitor holds
the sensors up (0.16 V of droop), and stays connected through the 40 V
dump.

**Status: built 8 October 2026.** The cut-off controller is the
**TPS48110-Q1** (see §7). `sensor_rail.cir` was rewritten around it.

## 5. How the POWER-PATH feeds are built (8 October)

§2a decided that the loads move to pins 04/06. These three questions
decided how. Each was asked with a recommended option, and each was
answered with it.

### 5a. Which loads go on which pin

**Asked:** how should the high-current loads be split across pins 04
and 06?

**Options:**
- **04 injector, 06 EGR** (recommended). Pin 04 feeds the injector hold
  switches and the boost converter input; pin 06 feeds the EGR
  H-bridge. Separate rails, separate protection: an EGR short blows
  only its own fuse, and no two fuses are paralleled. The injector
  averages well under its fuse rating (10 A only during holds of about
  1–3 ms), and the EGR's 6.4 A stall is inside its 10 A fuse.
- **04 + 06 paralleled** onto one high-current rail. Two fuses in
  parallel never share evenly: one blows first and dumps the whole
  load on the other.

**Chosen: 04 injector (`VBAT_INJ`), 06 EGR (`VBAT_EGR`).**

**Why it was a question:** U7, whether the OEM uses pins 04/06 as load
feeds at all, is still open. What makes them usable is the harness
itself: each pin has its own 10 A loom fuse, and a fuse is sized to
protect its wire.

### 5b. Reverse-battery protection on the new rails

**Asked:** what should provide reverse-battery protection on the two
new rails?

**Options:**
- **A P-FET per rail** (recommended). Same passive topology as Q1 on
  pin 21: a gate resistor to ground plus a zener, and no controller IC,
  so nothing has to be rated for the +73 / −48 V swing. It needs a
  lower-RDS(on) part, chosen from a retrieved datasheet, for 6.4 A
  continuous at a 105 °C board. The reversed-battery fault is removed
  rather than managed.
- **Fuse only.** No series element: a reversed battery drives current
  through the bridge FETs' body diodes until the 10 A loom fuse blows.
  No drop or heat in normal running, but it relies on the FETs
  surviving the fuse's clearing time — a managed failure, which the
  standing rule argues against.

**Chosen: a P-FET per rail — SQM120P10-10m1L** (Vishay doc 76943,
retrieved 8 October).

**Why it was a question:** pin 21's SQD50P08-25L could not simply be
copied. At the EGR's 6.4 A stall it would dissipate 1.3–1.8 W, which
takes a DPAK on a 105 °C board past its junction limit. The chosen
part runs at 139 °C (155 °C while cranking), checked in
`power_path.cir`.

### 5c. What stays on pin 21

**Asked:** which loads stay on pin 21, the filtered electronics feed?

**Options:**
- **Buck, relays, metering** (recommended). Pin 21 keeps the buck (all
  the electronics), the relay coils (~84 mA) and the metering valve's
  freewheel diode (0.86 A max; the valve itself is powered by the
  OEM's 20 A fuse 8F1). The boost controller's VDD stays on VBAT_PROT
  until BOOST-SLOPE moves it. Pin 21 then carries a couple of amps.
- **Buck only.** Move the relay coils and the metering freewheel onto
  the new rails as well. Pin 21 becomes electronics-only, but the
  relays and the metering valve then depend on the 04/06 fuses too.

**Chosen: buck, relays and metering stay on pin 21.**

**Consequence:** L101, L102 and F101 are unblocked and are now sized
for pin 21's reduced load, which still has to be stated as a number.

---

## 6. The toolchain on a new machine (7–8 October)

Setting the project up on macOS raised three questions. They are about
tools, not the circuit, but two of them decide which simulator and
which libraries the circuits are checked against.

### 6a. Which KiCad

**Asked:** the project was generated and verified with kicad-cli
7.0.11, but Homebrew offers only KiCad 10. Install 7.0.11 from
kicad.org, KiCad 10 from Homebrew, or skip KiCad for now?

**Options:** 7.0.11, which matches the verified netlists (recommended
at the time); KiCad 10, which is easier to keep updated, but its
netlist export and libraries may differ; or no KiCad.

**Chosen: KiCad 10** (10.0.7, installed by the owner).

**Consequence:** two things had to change for KiCad 10. `kicad-cli` 10
writes its netlist one token per line, so the parsers in
`check_netlist.py` and `assign_passives.py` were changed to accept
either layout. The results were identical to KiCad 7's, and
`passive_fp.json` came out byte for byte the same. The generators copy
library symbols into each sheet, so they are pointed at **KiCad
7.0.11's symbol library**, downloaded separately. With it, an
unchanged sheet regenerates identically apart from UUIDs. KiCad 10's
library would have changed every symbol on every regenerated sheet.
That library choice was not put to the owner; it follows from this
answer.

### 6b. Which ngspice

**What happened:** Homebrew's ngspice 47 failed three blocks that pass
on the original machine. `injector_turnoff` and `boost_converter`
never finished, and `metering_unit_pwm` missed by 3 %. The suite also
stalled at random. Fixes for all three were found: a ramp on an on/off
charger model, a step-size cap and a time-weighted average. But the
random stall remained.

**The owner's position:** first, that the circuits must work on the
latest version too. Then, after the random stall: build ngspice 42
from source rather than spend more time on 47.

**Chosen: ngspice 42, built from source** into `~/opt/ngspice-42`. The
committed suite passes 24/24 on it unchanged (25/25 with
`power_path`).

**Still open:** the suite does not pass on ngspice 47 for the three
causes above. Upgrading the simulator is a change that needs the whole
suite re-run (`docs/HANDOFF.md` §2 and §5).

### 6c. Keep the ngspice 47 fixes or not

**Asked:** with 42 passing the committed code, revert the 47-specific
edits to the netlists, `run_sim.py` and `ngrun.py`, and commit only the
setup changes?

**Chosen: revert.** The 47 fixes are not in the repository; §6b
records what they were.

## 7. The overvoltage cut-off in front of the sensor trackers (8 October)

§4 chose a tracking regulator per sensor group "behind a 100 V-class
overvoltage cut-off", and named an LTC4368-class controller as the
candidate. Its datasheet had never been retrieved. Retrieving it, and
looking for an alternative, turned the candidate into a choice.

### What the part is for

The three sensor regulators (TPS7B4253-Q1, one per group) survive at
most **45 V** on their input. This board's battery rail reaches
**73.3 V** for about 50 µs on ISO 7637-2 pulse 2a, a standard automotive
surge test. So the regulators need a fast automatic switch in front of
them:

- normally **on**, passing battery power through;
- above about 45 V it switches **off** within a few microseconds, and a
  47 µF capacitor after it keeps the sensors powered meanwhile;
- when the surge has passed, it switches back **on**.

It is a small controller chip driving one power transistor. It must
stay **on** through the 40 V load dump, which lasts 400 ms, far longer
than the capacitor could bridge.

### The question

**Asked:** which overvoltage cut-off controller should feed the three
sensor trackers?

The first time it was asked, the options were given only as datasheet
figures, and the owner replied that they could not decide between two
part numbers. The question was then explained as above, with this
comparison:

| | **TPS48110-Q1** (Texas Instruments) | **LTC4368** (Analog Devices) |
|---|---|---|
| Survives | 100 V | 100 V |
| Switches off in | 2.6–4 µs after the threshold | under 8 µs |
| Automotive-qualified (AEC-Q100) | **yes**, Grade 1 | **no**: C, I and H grades only (H = −40 to +125 °C) |
| Around it | a few more parts: charge-pump capacitor, unused current-sense pins tied off | simpler, 10 pins |
| Datasheet | SLUSEE5E (April 2026), from ti.com | Rev A, read through a mirror because analog.com timed out |
| Extra check needed | a 60 V/µs limit on how fast its input may rise | — |

**Recommended: TPS48110-Q1.** Electrically, either would do the job.
The deciding point is qualification. AEC-Q100 means the chip has passed
the automotive industry's stress tests for temperature cycling,
vibration and lifetime. Every other IC on this board has it, and the
LTC4368 would have been the one exception, on the part that protects
the sensor supply. The standing rule puts reliability before cost and
convenience.

**Chosen: TPS48110-Q1** ("ok use the recommended one").

**Consequences:**

- **Slew limit:** the input slew rate on pulse 2a's edge has to be
  checked against the 60 V/µs limit. The `sensor_rail` rewrite does
  that.
- **Threshold window:** the OV threshold must sit above the 40 V load
  dump at its lowest tolerance, and trip early enough that the
  regulators' input stays under 45 V. That includes the rise during the
  controller's 2.6–4 µs reaction time. The window is narrow, and the
  `sensor_rail` rewrite pins it.
- **The switch transistor** is the board's existing 100 V N-FET,
  IPD90N10S4-06, so there is one part number fewer to buy.

**What the simulation then showed.** Pulse 2a was applied through the
real pin-21 filter. The trackers' input peaks at about **22 V**, nowhere
near 45 V, at every corner. TI's own inrush network does most of that:
the 22 nF from gate to ground holds the FET's gate, so the FET can only
follow the surge up to its gate voltage. The OV comparator then opens
it fully once the rail passes 40.5–42.1 V, and that timing turned out
not to be critical. The 60 V/µs slew limit is met by feeding the
controller's supply pins through 100 Ω and 22 nF, which gives 4.9 V/µs.
The 47 µF hold-up is enough even aged to 33 µF with all three trackers
at their limit. One thing it showed about the rest of the board: with
the filter inductor not saturated, the clamp node reaches **76.6 V**,
not the 73.3 V `transient_clamp.cir` reports. Every part there is
100 V class, and the figure is now a check.

### A limit this design does not remove

The trackers' outputs survive −1 V to +45 V, so a sensor supply wire
shorted to battery is survived at 24 V (jump start) and at 40 V (load
dump). A short to battery **at the same time as** a pulse 2a surge
(73.3 V) would exceed it. That is a double fault, and it is recorded
rather than designed out.

## 8. The boost inductor, revisited (8 October)

§2b approved two changes to the injector boost converter: feed the
controller's supply (VDD) from the clamped output side, and use a
100 µH inductor (Würth 7447709101). Building it showed the 100 µH part
does not fit every rule.

### What the inductor and its sense resistor have to do

The TPS40210-Q1 measures inductor current through a small sense
resistor, and that one resistor sets two things:

- **Stability.** TI's Equation 9 caps the resistor at 80 % of
  VDD × L × fSW / (60 × (VOUT + VD − VIN)). Below it the converter is
  stable; above it, it goes "subharmonic" and oscillates at half its
  switching frequency. The worst corner is the 6 V cranking dip.
  Feeding VDD from the boost output raises VDD from about 5 V to about
  32 V while cranking, which is the whole remedy.
- **The current limit.** The controller cuts each cycle when the
  resistor's voltage reaches 120–180 mV, a 1.5 : 1 spread over
  tolerance and temperature. The limit has to sit high enough never to
  trip in normal running (TI's Equation 49), and low enough that in a
  fault the inductor does not saturate badly.

### The first question

**Asked:** with the approved 100 µH inductor, all three rules cannot be
met strictly. Allow the fault current limit to reach the inductor's
softer 30 % saturation point, or find a bigger inductor?

**The owner's answer:** "150 µH inductor comes in size 10x10x4 SMD
package."

**Checked against Würth's own datasheets:**

- **7447714151, 10 × 10 × 4 mm:** 150 µH, Isat 1.4 A typ. It cannot
  work. Normal cranking peaks at about 1.14 A, so TI's rule puts the
  current limit's minimum near 1.8 A and its maximum near 2.7 A. The
  part would saturate in normal running, not just in a fault.
- **7447709151, 12 × 12 mm:** 150 µH, Isat 2.7 A (10 %) and 3.3 A
  (30 %) typ, in the **same footprint** as the approved 100 µH part.

### The second question

**Asked:** which boost inductor?

| | 100 µH 7447709101 (as approved) | **150 µH 7447709151** |
|---|---|---|
| Sense resistor | 50 mΩ | 62 mΩ |
| Current limit, min–max | 2.4–3.6 A | 1.9–2.9 A |
| Limit max vs 10 % saturation | 16 % over | 7 % over |
| Limit max vs 30 % saturation | 5 % under | 14 % under |
| Stability margin (Eq. 9, 80 % rule) | 1.07× | 1.30× |
| No false trip while cranking (Eq. 49) | 1.27× | 1.07× |

**Recommended and chosen: 150 µH, Würth 7447709151, with a 62 mΩ sense
resistor.** It has more stability margin and less fault-current
saturation, in the same footprint. This revises the 100 µH in §2b; the
VDD-from-output remedy stands.

**Why neither choice is strict:** the 1.5 : 1 spread of the current-
limit threshold means the limit's maximum is always 1.5 × its minimum.
The minimum has to clear normal cranking current, so the maximum lands
above the first softening point of any inductor this size. Partial
saturation during a fault is not damaging: the controller still cuts
the current every cycle.

### How it was built

- **VDD from the output.** A follower off the 100 V rail gives VDD
  34.3–45.0 V. It is 12V_GATE's circuit with a 39 V zener (BZG03C39,
  same Vishay family as the 36 V clamp): a PZTA42-Q pass transistor,
  2 × 3.3 kΩ collector resistors, and a PMBT3904-Q limiting at
  11.6 mA. A follower off a 100 V rail needs that protection whatever
  it feeds. If VDD shorted, the follower would otherwise burn.
- **Start-up from the battery.** The old 220 Ω feed became a 180 Ω
  start-up path, with its 36 V clamp, into a Schottky (SS20PH102,
  already on the board). The Schottky stops the follower pushing about
  0.1 A back into the battery rail. 180 Ω, not 220 Ω, buys back the
  Schottky's drop: VDD is 4.77 V at the 6 V cranking dip, against the
  4.5 V start threshold.
- **Found while building it:** the oscillator's timing resistor
  returns to VDD, and TI specifies the frequency −20 % / +7 % across
  VDD. Equation 9 scales with frequency, so the stability check has to
  use −20 %. At that corner the 150 µH design keeps 1.12×. The 100 µH
  design would have failed outright (42.9 mΩ against its 50 mΩ). The
  choice in this section was the right one for a reason nobody had
  seen yet.
- **Stated, not hidden:** the switch FET's datasheet gives only a
  typical gate charge. At twice that, start-up margin falls to 17 mV.
  Until the output passes about 36 V, the controller runs from the
  battery feed with a shallow ramp, so subharmonic operation is
  possible for the first milliseconds of a cranking start, not in
  running.

---

## 9. The three capacitors that are not ceramic (8 October)

Every chip capacitor on the board is a multilayer ceramic, packaged
automatically by `assign_passives.py`. Three are not, because each needs
something a ceramic cannot give: a lot of capacitance at high voltage, or
a controlled internal resistance. They were left open until now.

| Ref | Job | Chosen |
|---|---|---|
| C313 | bulk on the MCU's 3.3 V supply | KEMET T599D157M006ATE025, 150 µF polymer tantalum, **plus R306, 22 mΩ 1 %** in series |
| C211 | holds the sensor supply up while the cut-off is open | Chemi-Con HHXC630ARA470MHA0G, 47 µF 63 V hybrid polymer, 8 × 10 mm |
| C401 + C420 | the injector's 100 V energy tank | **two** Chemi-Con HHXC800ARA820MJC5G, 82 µF 80 V hybrid polymer, 10 × 12.5 mm, in series = 41 µF, 160 V |

All three are AEC-Q200, surface-mount, and rated to 125 °C or higher.
Chemi-Con figures are from its 2026 catalogue (CAT. No. E1001A); KEMET's
from the part's own specification sheet.

### The idea behind all three: ESR

Every real capacitor has a small resistance in series with it, its
**ESR**. In wet aluminium electrolytics it rises steeply in the cold,
because the liquid inside thickens: typically 4–10× at −40 °C. A
**polymer** or **hybrid polymer** capacitor replaces most or all of that
liquid with a conductive solid, so its ESR barely moves. Chemi-Con
guarantees the HXC series' impedance at −55 °C is **at most twice** its
20 °C value. That one property is why all three choices are polymer
types.

### C313 — the bulk capacitor needs a *minimum* resistance

`mcu_pdn.cir` showed the bulk capacitor's ESR is not just a loss but
the damping for a resonance between the regulator and the capacitor. Too
little ESR and the supply rings; too much and it stops filtering. The
requirement (`PDN-BULK`) was therefore a band: 20–50 mΩ.

Two findings changed how it was met:

- **A capacitor datasheet gives a maximum ESR, never a minimum.** No
  part can be bought "at least 20 mΩ". So the floor is a separate
  resistor: 22 mΩ, 1 %, in series with a capacitor whose own ESR is
  25 mΩ at most. Even if the capacitor's ESR were zero, the pair is
  21.8 mΩ.
- **The ceiling was conservative.** A sweep of the same model shows the
  100 mΩ target holds from about 17 mΩ up to about 95 mΩ. The pair's
  worst high end is 72.2 mΩ: resistor +1 % plus the capacitor at
  KEMET's 2× end-of-life limit. Both ends pass at the smallest
  capacitance the datasheet allows (96 µF): 71.9 and 86.9 mΩ.

No question was put to the owner: the resistor is the only way to meet
a requirement both ends of which are needed.

### C211 — the sensor hold-up

When the TPS48110-Q1 opens for a voltage spike (§7), this capacitor
keeps the three sensor regulators running. The only new demands are a
voltage rating above the 40 V load dump the switch lets through, and a
capacitance that survives aging. The HXC part gives 63 V (1.58× over
40 V). At −20 % tolerance and −30 % end of life it is 26.3 µF.
`sensor_rail.cir` now runs its two worst corners at 26.3 µF, not the
33 µF it used before, and still passes: the rail's lowest point
is 9.2 V. Its ESR drop at −55 °C, aged, with all three regulators at
their limit, is 0.25 V. No question was needed.

### C401 — the injector tank, and the question

**What it does.** The boost converter can only trickle-charge this
capacitor. The capacitor alone delivers the injector's opening pulse:
18 A within about 40 µs, every injection. Its ESR is in series with the
injector. At 18 A, every ohm of ESR costs 18 V of push and slows the
opening.

**What the search found.** The tank sits at 100 V and reaches 104 V,
so it needs a part rated above 100 V. In the catalogues searched,
**no capacitor rated above 100 V publishes its ESR at all**, cold or
warm. Chemi-Con's 160 V parts give only a 120 Hz loss figure. Vishay's
specified-cold series stops at 80 V. Parts rated up to 80 V do publish
it, including HXC.

**Asked:** "C401 is the injector's 100 V energy tank … No single
capacitor rated above 100 V publishes its cold ESR. Which way?"

| | **2 × 80 V hybrid in series (recommended)** | 1 × 160 V wet electrolytic |
|---|---|---|
| Part | 2 × Chemi-Con HXC 82 µF 80 V, SMD | 1 × Chemi-Con GXF 51 µF 160 V, radial |
| ESR at −55 °C, aged | 224 mΩ, from the datasheet | not specified; estimated ~8 Ω |
| Time to 18 A at −40 °C, lowest rail | 45 µs (38 µs nominal) | never reaches 18 A at the estimate: 10.2 A at most |
| Cost and space | one extra can, 10 × 12.5 mm | cheapest, one part |

**The owner's answer:** "2× 80 V in series (Recommended)."

**Why it matters:** the injector controller ends the opening phase when
the current reaches its peak threshold. A tank that cannot push 18 A
through its own resistance never ends that phase, and the engine
misfires. That would happen on a cold start, late in the part's life,
which is the hardest fault to find in the field.

**How two in series work:**

- **Capacitance halves, voltage rating doubles.** 41 µF, 160 V. The
  sims now run at 41 µF. The droop per injection is 8.3 V (it was
  7.3 V). On the smallest stack the datasheet allows (−20 %, then
  −30 % aged) it is 14.9 V, so the rail never falls below 85.1 V.
  Every check that used the old 92.7 V low point now uses that figure.
  The gate-driver bank node rises to 104.1 V, since each hold-cutoff
  bump is 2.45 V on 41 µF. Recovery time does not change; it depends
  on charge, not capacitance.
- **The bleed balances the stack.** Two capacitors in series only share
  the voltage evenly if something forces them to. The 22 kΩ bleed that
  `BOOST-BLEED` already required is now 2 × 11 kΩ, one across each can
  (R401, R435). With the worst leakage mismatch the datasheet allows,
  each can settles at 52.4 V on an 80 V part. The first charge from
  0 V is the worst moment: it splits by capacitance alone, so 71.0 V
  can land on one can. That is 1.13× under its rating. Total bleed
  current and power are unchanged.
- **Ripple:** the injection pulses plus the charger's switching current,
  counted as if it never stopped, are 1.06 A rms against 2.1 A rated at
  125 °C.

All of it is executable arithmetic in `run_sim.py` under
`boost_converter`, beside the converter's own datasheet checks.

---

## 10. A filter on each new supply feed (8 October)

POWER-PATH (§2a, §5) moved the injector and EGR currents onto connector
pins 04 and 06. That was right for current and heat, but it took the
board's two noisiest loads away from pin 21's EMI filter. Each new feed
had only its reverse FET and 4.4–8.8 µF of ceramic capacitors. The
question was whether that is enough to meet the radio-interference
limit this project designs to. The limit is CISPR 25 Class 5, the
strictest automotive class (research memo 06), the same target pin 21's
filter is held to.

### What makes the noise

Both loads switch large currents on and off many thousands of times a
second, straight from the battery wire:

- **Injector hold.** After the 100 V opening pulse, each injector is held
  open at about 10 A by switching the battery on and off ("chopping").
- **EGR valve motor.** Driven by PWM: full battery on and off, up to 6.4 A
  at stall.
- **Boost converter input.** A smaller, smoother 150 kHz ripple.

Each on-off edge sends a spray of harmonics down the harness. A radio
receiver near the wiring would hear it, and the standard limits how
much is allowed.

### What the model found

New block `feed_emi.cir` reproduces CISPR 25's measurement: the
standard 5 µH / 50 Ω test network (LISN), 200 mm of harness, then the
board. `run_sim.py` adds up each load's harmonics against the Class 5
limits, band by band, with the peak and average detectors.

| | Worst point against Class 5 |
|---|---|
| VBAT_INJ as drawn | **33 dB over** |
| VBAT_EGR as drawn | **48 dB over** |
| VBAT_INJ with the filter | 17.7 dB under (12.2 dB under with aged capacitors) |
| VBAT_EGR with the filter | 9.3 dB under |

48 dB is about 250 times too much voltage. No layout trick closes a
gap that size; it needs a filter.

### The filter, per feed

- **Coilcraft XAL1510-103**, 10 µH, rated 16 A for a 20 °C rise.
  Between the reverse FET and the loads.
- **Two 82 µF / 80 V hybrid capacitors** (the same Chemi-Con HXC part as
  C401) on the load side. These supply the chopping current, so the
  inductor only carries the average.
- **Two dampers:** another HXC each, in series with a 0.68 Ω resistor.
- The existing 2 × 2.2 µF ceramics now sit on the connector side, which
  makes it a two-capacitor filter.

Both feeds get the identical circuit: one parts list, one layout block.

**Why the dampers.** An inductor and capacitor together form a resonant
circuit, here near 3 kHz. Two of the loads on the injector feed, the
boost converter and the hold-current loop, try to draw *constant power*.
To the filter that looks like a negative resistance: about 0.94 Ω at a
9 V cranking dip with a hot injector coil. If the filter's own impedance
peak is higher than that, the supply can oscillate. Undamped it peaks at
1.24 Ω. With the dampers it peaks at 0.64 Ω, even with end-of-life
capacitors, a margin of 1.47×. The damping is a plain resistor, not a
wet capacitor's internal resistance, because that rises about 8× at
−40 °C (§9), exactly when cranking makes it matter.

**Why this inductor.** The Würth 10 µH alternative saturates at 8.8 A
typical and is rated only to 75 °C ambient. The Coilcraft part saturates
at 26 A and is rated to 165 °C. Its one limit is 55 V across the
winding. The model puts ISO pulse 2a through the filter: at most 48.7 V
across it, 1.12× inside. In return the filter swallows most of pulse 2a,
so the feed's loads see at most 28.7 V, where VBAT_PROT sees 73.3 V.

### A requirement this puts on the firmware

The hold chopping and the EGR PWM frequencies have not been chosen; they
are firmware. Harmonic strength in the radio bands grows with switching
frequency, so the filter was sized at **25 kHz**. At 50 kHz the EGR feed
would be 1 dB over. **Both must stay at or below 25 kHz.** That is
above hearing, which is the usual reason for choosing about 20 kHz
anyway.

### What it costs, and what would change it

Two inductors (15 × 16 mm), eight hybrid capacitors (10 × 12.5 mm) and
four resistors: 14 parts, roughly US$15–20 a board. No question was put
to the owner. Without the filter the board fails Class 5 by 33–48 dB,
and the only alternative is a looser emissions class. That is the
owner's call. A stationary genset has no car radio, so a lower class may
be defensible, but it is not this log's decision to make. If the owner
relaxes the class, these filters can shrink.

**Decided 12 October 2026: the owner keeps CISPR 25 Class 5.** The
filters stay as designed. The PCB layout is held to Class 5 practice
too: tight switching loops, an unbroken ground plane, and filters
placed at the connector. The layout guide carries this.

**Limits of the model.** Like `emi_filter.cir`, it covers differential
mode only. Common-mode noise, both wires moving together against the
chassis, needs a layout to model. The 100 ns switching edges and the
in-phase sum of harmonics are deliberate worst cases.

---

## 11. Firmware on the PC first (10–11 October)

The hardware was complete to schematic, but no firmware existed. A
competing team already runs firmware on their board, with an Arduino
faking the engine signals. The question was how to catch up without
waiting for our own PCB.

### The choice

The control software is written as **plain C that touches no hardware**
(`firmware/core/`). It runs on the PC against a **simulated engine**
(`firmware/sim/engine.py`). The same C files later run unchanged on an NXP
S32K148 evaluation board, and after that on our own board. Every control
and safety function is proven first on the PC, where a mistake costs
nothing.

All the firmware sees is one table of numbers (`ecu_io` in `ecu.h`). The
inputs are sensor voltages and switch states. The outputs are injection
commands, the metering-valve duty, the watchdog pin and the CAN messages.
The firmware has four entry points: start up, a crank tooth arrived, a
cam pulse arrived, and one millisecond passed. The simulator fills the
table and reads it back, and the S32K148 port will do the same from its
pins. Injection is given as **"start at time T, for D microseconds"** per
cylinder, which is what the chip's timer executes. That keeps the
simulator's time step coarse without making the fuel amounts coarse.

### What the firmware does

- **Reads the crank wheel.** A 60-2 wheel has 58 teeth and a gap where
  two are missing. The gap shows up as a tooth period more than 1.5×
  the one before. Two gaps 58 teeth apart mean "synchronised". The cam
  pulse, once per two revolutions, says which revolution has cylinder 1
  firing.
- **Injects** once per cylinder per cycle, 5° before top dead centre. It
  schedules at least 1° ahead, so the start time is never already past.
- **Governs speed.** It holds 1500 rpm, or falls 4 % from no load to
  full load when the droop switch is closed. On reaching 400 rpm the
  setpoint **ramps up at 500 rpm/s** rather than jumping, explained below.
- **Holds rail pressure** at 1000 bar by driving the metering valve,
  treated as normally closed: more duty, more fuel flow. See the final
  review below.
- **Checks every sensor.** One that stays out of range for 100 ms raises
  a fault code. From the first moment it goes out of range, its last good
  value is held.
- **Shuts down and latches.** Above 1650 rpm (checked on every tooth),
  on loss of the crank signal, or on ignition off. It stays shut down
  until the ignition is cycled. The trip cancels any injection not yet
  started.
- **Talks J1939 to the DSE4522:**
  - engine speed every 20 ms
  - coolant temperature every 1 s
  - oil pressure every 500 ms
  - active fault codes every 1 s

### What the simulator proved

Eleven scenarios, run with one command
(`.venv/bin/python firmware/sim/run_sil.py`), all pass in 36 s:

| # | Scenario | Result |
|---|---|---|
| 1 | Start | synchronised in 116 teeth; 1500 rpm by 5 s; peak 1534 rpm |
| 2 | 0 → 20 kW load step | dips to 1449 rpm, back within ±15 rpm |
| 3 | 20 → 0 kW load rejection | peaks at 1547 rpm, well under the 1650 trip |
| 4 | Droop switch | speed falls 3.8 % (want 4 ± 1 %) |
| 5 | Runaway (stuck injector) | trips at 1650.6 rpm; no new injection after |
| 6 | Crank signal lost | shuts down 50 ms later, fault SPN 636 |
| 7 | Ignition off | shuts down with no fault code |
| 8 | Coolant sensor unplugged | fault SPN 110 FMI 3 after 1.0 s; engine keeps running |
| 9 | CAN timing and content | every message on time to the ms; speed within 0.1 % |
| 10 | Rail pressure | within 1.6 % of 1000 bar at full load |
| 11 | Watchdog | WDI falls every 10 ms |

There are also 46 unit tests on the separate pieces (`make -C
firmware/sim test`).

### What an expert review caught

Halfway through, a separate reviewer acting as a diesel-ECU firmware
specialist read the code. Every finding was reproduced as a failing test
before it was fixed. The ones worth knowing:

- **The start nearly tripped overspeed.** On reaching 400 rpm the speed
  loop asked for 1500 at once, fuel hit its limit, and the engine peaked
  at 1647 rpm, 3 rpm short of the trip. The ramping setpoint brought the
  peak down to 1534.
- **A crank-sensor noise spike read as overspeed.** One extra edge in
  mid-tooth made the speed read 1700 rpm. An edge arriving in less than
  half a tooth's time is now ignored, because no engine accelerates that
  fast.
- **A cancelled injection could still fire.** The cancel did not change
  the sequence number a timer driver watches. Now it does.
- **A hot engine looked like a shorted sensor.** With the placeholder
  coolant sensor, 0.2 V is a real 129 °C. That would have been flagged
  as a short and replaced by a harmless 90 °C. The coolant short
  threshold is now 0.1 V.
- **A stray cam pulse shifted everything by a revolution.** The engine
  would have injected on the wrong stroke. A cam pulse in the wrong
  revolution now stops injection until the next one agrees.
- Smaller fixes:
  - a timestamp 1 µs out of order read as signal loss
  - an out-of-range sensor's raw value was used during the 100 ms debounce

### What the final review caught

After all ten steps, a second reviewer read the whole branch. Again,
each finding became a failing test before it was fixed.

- **The metering valve's polarity contradicted the safety design.** This
  firmware spec had assumed a normally-open valve. The parent spec's trip
  module stops fuel by *cutting the valve's supply*, and that only works
  if the valve is **normally closed**: unpowered, no fuel. With a
  normally-open valve, cutting its supply opens it fully. The runaway
  run showed the rail climbing to 1695 bar after the trip. The firmware
  now assumes normally closed, to agree with the parent spec. Polarity is
  a single constant (`METER_NC`), and shutdown always commands the closed
  position. **The real valve still has to be identified.** If it is
  normally open, the constant flips *and* the trip module's contacts must
  move to the injector supply.
- **A stray edge before cranking blinded the decoder for 30 s.** The
  noise filter compared every tooth with a stale 30-second "period". After
  any pause longer than 50 ms, the decoder now starts afresh.
- **A 1 ms ignition flicker cleared a latched trip** while the engine was
  still turning, and the ECU restarted it. The latch now clears only after
  the ignition has been off for 500 ms with the engine stopped.
- **The speed reading could drop to 0 for one tick** if a tooth arrived
  just after the tick read the clock. That doubled the fuel demand for a
  moment. The time comparison is now signed, as it already was in the
  decoder.
- **Scenario 5 could not tell an edge-checked trip from a late one.**
  With the per-edge overspeed check deleted, it still passed. It now
  checks that the ECU is shut down on the very edge it first reads above
  1650 rpm, and that rail pressure falls after the trip. With the check
  deleted, the scenario now fails.

### Choices made while building

- **Signal-loss timeout of 50 ms, not 100.** The scenario requires
  shutdown within 100 ms. At 400 rpm the longest normal gap between
  edges is 7.5 ms.
- **Watchdog kicked every 10 ms.** This settles the open item on the MCU
  sheet. The TPS3850's window (its SET0/SET1 straps and CWD capacitor) has
  to accept a 5–20 ms kick period. That is well inside the 26.67 ms
  cylinder interval the spec requires.
- **Tuned gains.** These are placeholders until real engine tests:
  - speed: 0.5 mg/rpm proportional, 2.0 mg/(rpm·s) integral
  - rail: 0.002 duty/bar proportional, 0.01 duty/(bar·s) integral

  The gentler of the two passing sets was kept. A real engine has delays
  this model lacks.
- **A stray cam pulse or a noise edge** does not stop the engine. A
  single spike should not shut down a genset.

### What is assumed, and how to change it

Each assumption is a single named constant in a header, marked
`assumed` or `calibration`:
- the 60-2 wheel and cylinder 1 TDC at 90° after the gap
  (`CRANK_TDC1_DEG`)
- firing order 1-2-3
- start of injection, 5° before TDC
- the injector flow law
- fuel at full load, 34 mg (sets the droop)
- every sensor's volts-to-units table (`sensors.c`)

The engine model's constants are guesses for a 3-cylinder genset diesel,
also marked. When the real engine's figures arrive, each is a one-line
change, and the scenarios say at once whether the control still holds.

### Out of scope, and next

Not done yet:
- injector current regulation (that lives in the driver chip)
- pilot and post injections
- real calibration maps
- EGR control

The next step is the S32K148 evaluation board with an Arduino generating
the engine signals: the competitor's setup, but with control logic that
is already proven.

---

## 12. Logs a production ECU keeps (11 October)

This ECU goes into a production genset that runs for months at a time.
Until now, everything the firmware knew disappeared at power-off. A
technician arriving at a stopped set would have found nothing.

### Four records

All four live in one **persistent image** of about 3 KB. That fits the
S32K148's 4 KB emulated EEPROM.

- **Fault memory.** Up to 16 faults, kept after they clear. Each has an
  occurrence count, the first and last time it was seen, and a
  **snapshot taken the first time**:
  - speed
  - load
  - fuel
  - rail pressure
  - coolant
  - oil
  - battery
  - state

  It answers "what was the engine doing when this happened?"
- **Event log.** The last 64 of:
  - power-ups and their cause (a watchdog reset is a firmware hang
    caught in the field)
  - ignition on and off
  - crank, run and shutdown, with the reason
  - faults set and cleared
  - stored-fault clears
- **Counters.**
  - ECU powered time and engine hours
  - starts
  - trips by cause
  - watchdog resets
  - time at each quarter of rated load
- **Trip recorder.** For the last two overspeed or crank-signal trips:
  speed, fuel, rail pressure and state every 20 ms, from 2 s before to
  1 s after. Normal ignition-off stops are not recorded, or the daily
  stop would overwrite the last real trip.

### Surviving power loss and flash wear

- **Two copies.** The host keeps two copies of the image and writes them
  alternately. Each copy carries a sequence number and a CRC-32, and at
  power-up the newest good copy wins. A power cut in the middle of a
  write loses that one save, never the history.
- **Sealed copy for the host.** The image the host writes is a sealed
  copy, so the 1 ms tick can keep updating the live one during the write.
- **Saves only from the main loop.** A save happens on:
  - a fault's first occurrence
  - every trip (1 s after it, once the recording is complete)
  - entering shutdown
  - each start
  - every hour of running

  The rate is capped at one save per 10 s, except a trip.
- **Wear.** That is about 30 saves a day, roughly 110 000 per copy over 20
  years. The S32K148's storage has to be chosen for that, in the
  dev-kit spec.

### Reading it

Over J1939, which the DSE4522 and standard service tools understand:
- **stored faults (DM2)**
- **clear stored faults (DM3)**
- **fault snapshots (DM4)**
- **engine hours**: on request, and broadcast every 10 s until we know
  whether the DSE asks for them (U4)

The event log and trip recorder need a laptop service tool over CAN
(UDS), which belongs in the dev-kit spec. Until then, the simulator reads
them straight from the image.

### The watchdog needs the main loop now

Until now the 1 ms tick pulsed the watchdog on every pass. A main loop
hung while interrupts still ran would have kept the watchdog happy
forever, which is exactly the failure a window watchdog exists to catch.
The tick now pulses only if the main loop has checked in within 50 ms.
If the loop hangs, the pulses stop, the TPS3850 resets the processor, and
the next power-up logs a watchdog reset.

### Three more fixes for long running

- **The millisecond counter wraps every hour by design.** It used to wrap
  after 49.7 days, which would have broken message timing once in the
  field.
- **A lost crank tooth is logged as a crank-sensor fault.** It used to be
  logged as overspeed, because the missing tooth makes that edge's speed
  read high. The decoder also drops its speed history on any fault, so
  one bad edge can't raise a second, false overspeed.
- **A fault message too long for one CAN frame is sent whole or not at
  all.** It is never half-sent.

### What the tests caught while building

- **Faults read "active" after power-up.** A fault saved while active
  still read "active" after a power cycle. Load now marks every stored
  fault as previously active, because nothing is active until it is seen
  again.
- **Scenario 11 couldn't see the watchdog stop.** With the watchdog newly
  tied to the main loop, the simulator, which didn't run the main loop
  yet, stopped pulsing after 50 ms, and scenario 11 still passed. It now
  also checks that the pulses continue to the end.

### What the final review caught

A fresh reviewer, acting as an off-highway ECU firmware specialist, found
no critical defects. It did find four that would hurt in months of field
running. Each now has a test that failed first:
- **A loose sensor connector flooded the event log.** Every flicker logged
  "fault set" and "fault cleared", and in 10 s that pushed the overspeed
  record out. Each fault's set and clear is now logged once per ignition
  cycle, and ignition-off only after 500 ms off, so a bouncing contact
  logs nothing.
- **A service tool reading fault snapshots could silence the DSE's fault
  list.** Long multi-frame messages queue one at a time, and the tool's
  requests always won. The active fault list (DM1) now goes first.
- **A watchdog reset was never saved on its own.** If the operator
  power-cycled before anything else triggered a save, the evidence of the
  hang was lost. A watchdog-reset boot now requests a save, still under
  the 10 s limit, so a boot loop can't wear the flash.
- **A packet of a long message could be dropped** if the CAN queue was
  full at that moment. It is now retried 1 ms later.

### Proof

- **78 unit tests.**
- **15 scenarios.** The four new ones:

| # | Scenario | Result |
|---|---|---|
| 12 | Runaway, then power cycle | overspeed fault stored with its snapshot (1650 rpm), shutdown event logged, trip recording kept (last sample before the trip 1633 rpm, 50 after) |
| 13 | Power cut halfway through a save | reload takes the previous save; nothing else lost |
| 14 | Stored faults over CAN | DM2 returns the stored fault; DM3 clears it and leaves an active one alone |
| 15 | One lost crank tooth at 1500 rpm | shutdown, stored as crank sensor (636), not overspeed |

### Still open (dev-kit spec)

- **Storage choice.** Pick storage for about 110 000 writes per copy.
- **Laptop service tool.** It reads the event log and trip recorder over
  UDS.
- **DM3 acknowledgement.** Whether the DSE expects one (U4).
- **Interrupt masking.** Mask the tick during the sealed-copy step on the
  real chip.

### Addendum, 14 October: the Protect lamp

**The problem:** the DSE4522's configuration (`field-evidence-2026-09-18.md`)
treats the DM1 **red stop** lamp as a *warning* and shuts down only on the
**ECU Protect** lamp. Our firmware set red on its shutdown faults but never
Protect. So after our ECU cut the fuel for overspeed, the DSE would have
seen only the speed falling and shut down on *under-speed* (1310 rpm),
logging the wrong reason.

**Chosen:** a shutdown fault (overspeed, SPN 190; crank signal lost,
SPN 636) now sets **red and Protect** (DM1 byte 1 = 0x11). A sensor fault
sets amber only (0x04), so a bad sensor never stops the set through the
DSE.

**Proof:** three unit tests (79 in all): overspeed and crank loss each send
0x11; an open coolant sensor sends 0x04. All 15 scenarios still pass.

**Still to confirm on the machine:** that the DSE logs "ECU Protect"
rather than under-speed when our ECU trips. That's a commissioning check.

---

## 13. The board, prepared for hand routing (11–14 October)

**The question:** should the PCB be laid out here, or by a person? And
since the new ECU must fit somewhere on the engine, where does it go?

**Chosen (owner, 11 October):**
- **I prepare, a person routes.** The board file arrives with every part
  placed by block and every rule set. A layout engineer routes it by
  hand in KiCad 10.
- **The board goes in the old ECU's die-cast housing.** The housing is
  also the heat sink. So the outline, the screw holes, the cooling contact
  areas and the J1001 header all copy the old unit.

### What exists now

| Item | Where |
|---|---|
| The board, 379 parts, 373 nets, placed by block | `hw/ecu25kva.kicad_pcb` (KiCad 10) |
| Stack-up, computed widths, net classes, housing placeholders | `hw/pcb_rules.py` (tested by `hw/test_pcb_rules.py`) |
| The generator | `hw/gen_pcb.py`. On a routed board it updates only the rules |
| The check | `hw/check_pcb.py`. Footprints, nets, classes, widths, DRC: all pass, 499 connections unrouted (expected) |
| Guide for the person routing | `docs/layout-guide.md` (the bible's PCB Layout Guide) |
| What to measure on the old ECU | inspection brief, Group 6 |

### The decisions inside it

| Item | Choice | Why |
|---|---|---|
| Stack-up | 4 layers, 1.6 mm, Tg ≥ 170 °C; 2 oz outer, 1 oz inner; L2 a solid ground plane | Engine bay; high current on the outer layers; the plane is never cut |
| Track widths | Computed from current by IPC-2221, for a 20 °C rise. Never typed | The spec named IPC-2152; IPC-2221 has a formula and comes out wider, so it errs safe. 18 A → 5.35 mm, 6.4 A → 1.3 mm on 2 oz |
| Clearances | IPC-2221B, external, uncoated: 0.6 mm for anything from 31 V up (boost voltage; the EGR gates, which reach 52 V on a load dump); 0.2 mm for CAN and analogue; 0.15 mm for logic and low-voltage power on fine-pitch pins. Battery power at 0.3 mm is a **judgement**, not a table row: the table gives 0.1 mm up to 30 V | Safe even before conformal coating |
| Net classes | Ten: PWR_HI, RTN, PWR_LOOM, PWR, PWR_LV, HV100, HV100_SIG, CAN, ANALOG, Default | See below for the ones that differ from the plan |
| The EGR feed (pin 6) | Sized for its 10 A loom fuse, not the 6.4 A load: 135 % of rating (a blade fuse may carry that for up to 30 minutes, ISO 8820-3) = 13.5 A → 3.6 mm | Nothing on the board limits that feed below the loom fuse |
| Unclassified power nets | The check fails if any net touching a power part (power FET, power diode, inductor, fuse, milliohm shunt) has no class | A new power net can't silently get a thin trace |
| Pads inside one part | Exempt from class clearance (a custom rule) | A 0.5 mm-pitch chip can't meet a 0.3 mm class rule; that spacing is the maker's. The classes govern the copper the router adds |
| Single ground join | All high-current returns meet the board ground at J1001's battery-ground pins, and only there | Keeps injector and switching current out of the sensor ground (layout guide §4) |

**Three changes from the plan, found while doing it:**
- **The injector's 100 V nets carry 18 A, not 1 A.** The plan sized the 100 V class for 1 A. But the injector's peak current flows through the boost rail, the bank nodes and the low-side drains. So that class takes the 18 A width. A new class, **HV100_SIG**, gives the small nets that sit at boost voltage (gates, bootstraps, divider midpoints) the 0.6 mm clearance without a 5 mm default width.
- **Ground has its own class (RTN).** Ground was planned under the 18 A class, with its 0.6 mm clearance. That put 0.6 mm between every ground pin and its neighbour, which no fine-pitch chip meets. Ground, with the injector shunt tops, keeps the 18 A width at the default clearance. Anything at 100 V still gets 0.6 mm from its own class. The same reasoning gives 3V3, 5 V and the boost controller's pins the PWR_LV class at 0.15 mm.
- **The fused pin-21 path is 6.4 A class, not 18 A.** It sits behind the 5 A fuse F101. The injector's power comes in on pin 4.

### Placeholders, and what the measurements change

| Item | Placeholder | Settled by |
|---|---|---|
| Board outline | 180 × 130 mm | Group 6.1–6.2 |
| Mounting holes | 4 × M3, corners | 6.1–6.2 |
| Housing contact band | top 25 mm | 6.1–6.2 |
| J1001 footprint | 6 large + 4 × 22 at an assumed 2.5 mm pitch, through-hole, marked "DO NOT FABRICATE" | **6.3** |
| Battery-ground pins | 1 and 2, assumed. The schematic leaves them unconnected | 5.1, 6.4 |
| D806 footprint | SMA | the trip-loop pin, 5.2 |

When the measurements arrive, `HOUSING` and `REGIONS` in `pcb_rules.py`
change. Before routing, re-run the generator. After routing starts, move
the outline and J1001 by hand.

**One finding the owner should know.** The spec's placeholder outline was
160 × 120 mm, and **the parts don't fit on one side of it**. Packed, they
need about 15,300 mm². At 160 × 120, the power-input block alone had no
room beside the connector. The placeholder is therefore 180 × 130. If the
old housing's board is smaller, our parts go on **both sides**. That is
normal for an ECU, but it needs the housing's inside depth on both faces
(Group 6.1 asks for it).

**Two things the schematic doesn't have yet, which the layout guide reserves room for:**
- a common-mode choke at the power input and on each CAN pair (spec §6, needed for CISPR 25 Class 5)
- test points

**One KiCad trap.** kicad-cli 10 silently ignores a custom-rules file it
can't parse; KiCad 10 needs units on every number (`0mm`, not `0`). So
`check_pcb.py` confirms the rules file is the generated one before it
trusts the DRC.

---

## 14. Calibrate from the old ECU's own recording (14 October)

**The evidence:** a 35-minute XCP recording of the original Bosch ECU on a running 3-cylinder engine at 1500 rpm (`refs/field-evidence-2026-10-14.md`).

**Asked:** should the firmware take its numbers from it? **Owner:** yes, "we need it to work right."

**What changed:**

| Item | Before | Now | From |
|---|---|---|---|
| Metering valve | normally closed (`METER_NC 1`) | **normally open** (`METER_NC 0`): full duty stops flow | current falls as pressure rises; it rises to stop the engine |
| Injector law | 300 µs + q / (0.0009 √p) | **323 µs + q / (0.00191 √p)** | fitted to 20,473 samples, within ±6 µs |
| Start of injection | 5° BTDC fixed | **table on fuel**: 11.5° at 6.5 mg → 15.9° at 17 mg → 14.2° from 26.5 mg | the old ECU's own values, median per mg |
| Rail pressure | 1000 bar fixed | **table on fuel**: 827 → 1171 bar | the same |
| Droop | 4 % only with the droop switch closed | unchanged | the old ECU runs isochronous, and so does ours with the switch open |

**What it costs, and what is still open:**
- **The trip module must move.** With a normally-open valve, cutting the valve's supply gives *full* flow, so the trip removes no fuel. The trip has to cut the injector and boost supply instead. This is an **external wiring change, not the PCB**: the trip goes in series with the injector feed, pin 04. It is written up in spec §3 item 6 (14 Oct), with the field survey in inspection brief Group 7. If the module's own contact can't carry the 10 A feed, it switches a run relay that is energised to run. Not yet wired.
- **The valve's part number** is the last confirmation. If it turned out normally closed, `METER_NC` goes back to 1; both polarities are tested.
- **The tables cover 6.5–26.5 mg at 1500 rpm.** Above that, and at other speeds (cranking, the run-up), they hold their end values. Those parts need the real engine.
- **The old ECU dips 9.8 % on a load step,** at G2's limit. Our model shows 3.4 % on a bigger step, so it is probably optimistic. Commissioning has to measure it.

**Proof:** 80 unit tests, and 15/15 scenarios. The engine model now uses the measured injector and valve too. Scenario 10 checks rail pressure against the firmware's live setpoint (worst 2.3 % at no load, 1.3 % at full load).

---

## 15. A prototype board, buildable now (15–17 October)

**The question:** the production board waits on the Bosch connector and the old ECU's housing. Nothing has shown the design working. Can a board that sets both aside be built now?

**Chosen (owner, 15 October):** yes. Everything for it is in `prototype/` (spec `prototype/docs/spec.md`, plan `prototype/docs/plan.md`, bring-up guide `prototype/docs/bring-up.md`).

| Question | Owner's answer |
|---|---|
| What goes on it | **The full production circuit.** Its eight sheets are built by the production generators, unchanged |
| MCU | **STM32G474VET6**, cheaper and easier to get than the S32K148. The production MCU choice is revisited once the prototype works |
| Dev board or one board | **One board,** MCU soldered on. A WeAct STM32G474 module is bought separately, for early firmware only |
| Assembly | **Fab-assembled.** The files are fab-neutral; the fab is chosen at quoting |
| Routing | **Done here,** by script. The owner does not route |
| Connector and housing | **Set aside.** Pluggable 5.08 mm screw terminals, labelled with the production pin numbers |
| High-current copper (16 Oct) | **Pours carry the current.** 585 of the 640 power pads are narrower than their class width, so no track can meet the class at the pad. Each power net's power parts are joined by class-width pours; tracks to small parts on a power net may be pad-width |
| Board size (16 Oct) | **300 × 200 mm** ("you can use bigger board dimensions"). 220 × 160 and 240 × 180 were too congested to route the injector stage at full width |
| Pin necks (16 Oct) | **0.15 mm, inside a part's courtyard only.** 0.2 mm (the 2 oz minimum) does not clear between 0.5 mm-pitch pins; 0.2 mm everywhere else |
| Layers (16 Oct) | **Stay at 4.** L2 stays a solid ground plane, never cut; signals use F.Cu, In2 and B.Cu |

### What it adds to production, and only to the prototype

- **Test points** on every rail, the boost rail (marked HV), CAN, the crank and cam edges and the four current senses: TP1–TP24.
- **A boost-rail monitor** `BOOST_MON`: 2 × 499 k + 24.9 k, so 116 V reads 2.82 V.
- **A battery monitor** `VBAT_MON` on the MCU sheet: 120 k / 10 k.
- **A 2 × 10 bridge header** for the future simulator board.
- **USB-C, data only.** It does not power the board, so the MCU rail has one source.

### How the board is routed

- **`prototype/power_router.py`** routes the 29 power nets as class-width bars. It is a maze router on a 0.5 mm grid over B.Cu, F.Cu and In2. Nets negotiate for space (the PathFinder method) until no two overlap. Where a bar changes layer it gets a via array at 2 A per via. On In2, which is 1 oz copper, bars are twice as wide.
- **Freerouting 2.4.1** routes everything else. **It treats a KiCad pour as no obstacle** (in its own code, a DSN plane loads with `isObstacle=false`). So a first run routed signals straight across the power bars, which the refill would have cut. In its input each bar is now a fixed wire and each pour via a fixed via; they come out again after import. `test_router_sees_pours` guards this.
- **Ground reaches L2 through its own vias** (`gnd_fanout`), one per ground pad, so Freerouting never sees L2. It routes three layers; its vias come back through all four.
- **Freerouting leaves about 45 connections open** (run 12, 29 passes, 1 h 50 min). **`prototype/finish_router.py`** routes them, one at a time, with KiCad's DRC as the judge: anything DRC rejects comes out whole. What it needed, each found on a connection that would not route:
  - **A start anywhere on the end's copper island**, not only its centre point. Off a 0.5 mm-pitch pin's centre is the only legal start beside a 0.3 mm clearance net.
  - **Vias through a pour's interior**, with 1 mm of pour kept round the hole. A deeper bite into a pour's edge is allowed but priced as a 20 mm detour, and `necks()` judges it afterwards.
  - **A last pass 50 mm round the ends on a 0.1 mm grid**, for HSB_BAT_GATE: 115 mm across the injector pours.
  - **Rip-up**: other nets' tracks round the open ends, then along the line between them, are taken out; the open connection routes first, the rest after. Rounds that leave more open are undone.
  - **`tidy`** removes the vias and stubs rip-up leaves dangling.
- **Result (17 October): nothing unconnected, 0 DRC errors, schematic parity clean** but for D806's placeholder footprint. Freerouting started from 625 nets.
- **Proofs:**
  - `test_power_pours_connect`: with every track removed, every power part's pads are still joined, so no track carries load current.
  - `gen_board.necks()`: every bar keeps at least 3 of 5 sample points across its width filled, outside its own pads.

### Rules the routing needed (17 October)

| Rule | Why | Cost if wrong |
|---|---|---|
| **Pin escape:** inside a fine-pitch chip's courtyard, a PWR or PWR_LOOM track keeps the chip's own 0.2 mm pin gap to that chip's pads, not 0.3 mm. The 100 V classes and PWR_HI keep theirs | U203 pin 13 (VSNS) lies between OVC_BST and OVC_GATE on a 0.5 mm pitch: even a 0.15 mm track dead centre is 0.275 mm from them. The chip itself holds those voltages across 0.2 mm. **Production has the same pin** | A creepage review of the 7 chips (U101, U202, U203, U301, U302, U401, U701) |
| **Fine-pitch chips keep 1 mm clear** round their courtyard in placement | Run 9 left U401, U203 and U504 walled in by their own satellites | A placement rerun |
| **R503 is turned 180°** after packing | U504's gate-source resistor faced gate-down, source-up, against the driver's pin order: EGR_AH_G and EGR_HIGH_59 had to cross at 0.6 mm clearance, and EGR_A_VB was walled in | None: the same box |
| **Finishing tracks on power nets are 0.2 mm** | They reach small parts; the current rides the pours | None measurable |
| **A power net with no pour carries its own current on tracks** (`TRACK_AMPS`: 1 A on the 5 V buck's switch node and output, 0.05–0.3 A on the rest). Each track is IPC-2221 wide for that current on its layer. A net that would need more than 0.2 mm on In2 stays on the outer layers | Eight power-class nets have at most one power part, so the pour router gives them no bars. The 5 V buck's output ran 0.2 mm on 1 oz In2: 65 °C rise at the buck's 1 A, which a chafed sensor lead can hold (each sensor tracker limits at 301–520 mA). `test_track_power_widths` | A rerun if a load grows: the table is the budget |

### Found on the way

- **A production defect, fixed in `hw/`.** In the supervisor, the `~RESET` and `~WDO` pull-ups overlapped on the schematic. That shorted the TPS3850's reset and watchdog-fault outputs into one net. Fixed in commit 491f37e. `check_netlist.MUST_SEPARATE` now guards it.
- **That fix broke the watchdog kill (found in review, 19 October).** The TPS3850 asserts `WDO` on a watchdog timeout and never `RESET` (SBVS301B §7.3.6.3). Once the short was gone, a hung MCU no longer reset or killed the gates. **D302, a BAT54Q-7-F Schottky** (anode `~RESET`, cathode `WDT_FAULT`), puts the path back: `WDO` low pulls `RESET` to about 0.3 V. That is below Q301's 1.1 V minimum threshold, so `GATE_KILL` rises. `RESET` low leaves `WDO` alone. In production and on the prototype; `check_netlist` WDO_KILL guards it. **The cost:** the MCU is held in reset for as long as `WDO` is low, so `WDT_FAULT` no longer tells firmware which trip it was. No firmware reads it.
- **U606's library footprint** (Freescale 98ARH99066A) has a malformed courtyard. The prototype redraws it as a rectangle. **Production uses the same footprint** and passes the design-rule check only because of where it sits. Check it before production layout.
- **ST's datasheet DS12288 could not be downloaded** (st.com refused). The power-distribution check keeps production's 0.5 A load step: 70.3 mΩ cold and 78.5 mΩ warm against the 100 mΩ target. The STM32's real step is smaller.

### The cost to know before quoting

- **The stack-up is production's:** 4 layers, 2 oz outer copper, 1 oz inner. The pour widths are computed for 2 oz.
- **A 1 oz quote is not a drop-in.** The bars would carry about half the current.
- **300 × 200 mm with 2 oz outer copper** is outside most fabs' cheapest prototype tier. Expect to pay for size and copper weight, not part count.
- **95 pin necks are 0.15 mm on 2 oz outer copper.** Some fabs' 2 oz minimum is 0.15–0.2 mm: ask at quoting.
- **20 small islands of pour fill** are left floating (current-sense pours on In2, three on the ground plane). They carry nothing; a fab may ask about them.


## 16. A service link: bootloader, end-of-line record, underspeed warning (17–20 October)

**Prompted by** a friend's screenshot of a comparable production ECU's
firmware, a TargetLink model. It has a bootloader, an end-of-line write
and an underspeed fix. Ours had none of the three.

### The owner's answers (17 October)

| Question | Answer |
|---|---|
| Underspeed action | **Warn; the DSE decides.** The DSE has its own under-frequency shutdown; the ECU does not stop the engine for underspeed |
| Link | **Both.** USB on the prototype for quick iterations; CAN channel 2 in production |
| End-of-line scope | **The unit record**, locked once written. A factory output-test mode is later work |
| Protection | **Seed-key**, and the engine must be stopped |

### What was built

All portable C, tested on the PC (firmware guide §16). Spec
`docs/superpowers/specs/2026-10-17-service-link-design.md`.

| Part | Decision | Why |
|---|---|---|
| Protocol | A subset of **UDS (ISO 14229)**, the same on both links | A technician's UDS tester can read the IDs; `python-udsoncan` could replace our tool |
| Underspeed | Below 1350 rpm for 3 s: SPN 190 FMI 18, **amber lamp only**; above 1400 rpm for 1 s clears it | The DSE shuts down on the Protect lamp, which every SPN 190 used to light. A warning must not stop the set |
| End-of-line record | 84 bytes, two copies apart from the logs, trims applied to every input; none good means SPN 628 FMI 13 | A unit that skipped the line says so on the DSE's screen |
| Bootloader | Image header written **last**, magic last of all; never touches its own 32 KiB | A power cut anywhere leaves no valid header: the update is just run again. Tested by cutting the power at every write |
| Hardware check | The bootloader runs an image only if the record's hardware revision is in the image's range | A good image for another board revision stays in the bootloader |
| Engine stopped | OFF, WAIT or SHUTDOWN and no tooth for 1 s; an open session ends at the first tooth; an ECU reset is refused while it turns | A laptop left connected, or a generic tester's reset button, must never stop a running set |
| End-of-line "passed" | SPN 628 stays on until the record carries the passed stamp | A station that writes the serial and then aborts must not ship a unit running silently on default trims |

### Found on the way

- **The SIL engine's load was constant power**, so any overload stalled
  it in under 3 s, faster than the warning. A real alternator's regulator
  rolls the voltage off below about 47 Hz, so a resistive load's power
  falls with speed. The model now has that roll-off (`AVR_KNEE_RPM`, an
  assumption); scenario 16 settles near 1190 rpm at 30 kW.
- The spec's record size (88 bytes) was wrong: its own fields pack to 84.
- **The final review (20 October)** found an ECU reset accepted on a
  running set, a lost CAN flow-control frame that silenced channel 2
  until power-off, "stopped" reading "turning" after 36 minutes at rest,
  a partial record clearing SPN 628, USB served from the preemptible
  background, a save handshake that could lose a write, and the affine
  CRC-32 key. All seven fixed, each with a test that failed first.

### Risks

| Risk | What it costs | Answer |
|---|---|---|
| The seed-key secret is in every unit's flash | Anyone who reads one unit can compute keys for all | Acceptable for stopping casual writes. Signed images are the answer to tampering. (The first design's CRC-32 key was worse: it is affine, so one sniffed unlock gave keys for every seed. The final review caught it; the key is now SipHash-2-4) |
| A CAN update at 500 kbit/s | About 30 KiB/s: a 256 KiB image takes about 10 s plus the erase | USB on the prototype |
| The DSE's under-frequency settings are unknown (U4) | If the DSE ignores DM1 and has no under-frequency trip, nothing stops a set that sits overloaded | In the U4 questions |
| No rollback | A bad image that passes its CRC needs the previous one flashed | One application slot, by choice |
| **Still to write:** the chip layers | Flash, CAN, USB and reset drivers on the STM32G474 and S32K148 | The port contract, firmware guide §14 items 10–13 |

---

## 17. A simulator anyone can run (20 October)

**Asked for:** three simulators. (1) The firmware alone. (2) The prototype
board fed sensor values and faults over USB, its firmware using them in
place of its inputs. (3) The board on a bench rig that plays the engine.
Each runs live or from a script, and everything is traced in a browser.
This entry is mode 1. The owner's friend uses Windows: "it should be an
easy setup for him too".

| Question | Answer | Why |
|---|---|---|
| Language | **All Rust**: engine model, loop, server | One `.exe`, nothing to install. About 100 times faster than real time, against about 3 times for the Python model, so scripts run in seconds. The same model can later run on the mode 3 bench's microcontroller |
| The firmware | **Unchanged C**, built in, and loadable from the UI as a `.dll`/`.dylib`/`.so` | The simulator tests the code that ships. A loaded build is refused unless `ecu_abi_version()` and `ecu_io_size()` match |
| The UI | A web page served by the program itself, on 127.0.0.1 only | Works the same on every OS. `--share` lets a second PC watch, and then refuses firmware uploads, which run code |
| Scripts | `.seq` text: timed actions, `end`, and `expect` checks | Readable by someone who has never seen the code. A live session is saved in the same syntax, so it replays |
| The Python SIL | **Kept** as the firmware's gate | It checks what the script language cannot say: the sync edge count, watchdog periods, CAN intervals, the NVM image byte by byte |

### How it is checked

- The Rust engine model gives the Python model's crank edge times
  exactly, and speed and rail within 1e-6, over four open-loop profiles.
- The whole loop gives the Python SIL's 5 s start with identical states
  and speed within 1 rpm.
- All 16 SIL scenarios run as scripts and pass. CI runs them on Windows,
  macOS and Linux once the branch is pushed.

### Found on the way

- The droop scenario claims a 4 % drop, not a speed. Scripts gained one
  check, `mean change`, for it.
- A DM1 with two faults is sent as a multi-frame BAM. The Python SIL
  reads only single frames, so a second fault would have gone unseen
  there. The simulator reassembles them.
- Operating systems hand back an already-loaded library for the same path,
  so a rebuilt firmware uploaded under the old name would have run the
  old code. Every load is a fresh copy.

### Risks

| Risk | Answer |
|---|---|
| Loaded firmware runs with the user's rights | The UI says so; uploads are refused under `--share`. Only the simulator's own page may send it anything: the final review found that any web site the user visits could POST a library to 127.0.0.1 (no preflight for a plain body), so the Host and Origin headers are checked |
| The Windows `.exe` needing the VC++ runtime | The C runtime is linked in (`+crt-static`, `/MT`), so nothing is installed |
| The binary is unsigned | SmartScreen and Gatekeeper warn once; the guide says how to proceed |
| A live session keeps its whole trace in memory | About 300 MB per simulated hour; streaming to disk is the upgrade if long sessions matter |
| `sin` and `exp` differ in the last bit between OSes | Traces can differ slightly across machines; the checks' bands absorb it |

Guide: `simulator/README.md`. Spec and plan: `simulator/docs/`.

## 18. The Bosch pinout becomes the master (7–8 November)

**Asked for:** the board had been designed from KOEL's harness diagram
(GP3.8703.C4). The owner sent Bosch's terminal diagram for the ECU itself
(`T4.435.04.0.PR`, Bosch drawing 0 462 YU4 15D, "MD1CS162 KOEL CPCB4+ 3 cyl"),
and the two disagree on power. The owner's answers (7 November): this
project replicates the MD1CS162. The Bosch drawing applies to our
3GK550ETA4SR1, because the models it lists share the same sensors and
ratings. The "0 281 …" number on the old ECU is an access code and does
not matter. Then: **"use only Bosch pins"**, and **"go with Bosch"**.
The pin list is `refs/bosch-pinout-md1cs162.md`, read off a 400 dpi
render.

| Pin | KOEL diagram (what the board did) | Bosch (what it does now) |
|---|---|---|
| 21 | Permanent battery feed for the electronics | `I_S_WFLS`, the **water-in-fuel** switch, active high |
| 04 / 06 | Injector and EGR feeds, plus voltage sense | `V_V_BAT_1R/2R`, the main relay's contact, the board's **only supply**. 04 now also feeds the electronics chain |
| 50 | Main relay output, no special role | Closes the board's **own supply** relay |
| 71 | Ignition input | Ignition, and the **wake**: it closes the relay in hardware |
| 01 / 02 | Unknown, no power ground anywhere | `G_G_BAT1/2`, the **power ground** |
| 09 | "Synchronization ground", unassigned | `I_A_SYNC`, an analog input from the GCU |
| 14, 25 | Not shown | Diagnosis request; **stop / emergency switch** |
| CAN | 55/77 "channel 1" | 87/86 is Bosch's CAN 1 (1000 kbit/s, flashing and UDS); 55/77 is CAN 2 (250 kbit/s, J1939) |

| Question | Answer | Why |
|---|---|---|
| How the board comes up | **Pin 71 turns on a second FET on pin 50** (10k / 22k, 12 V zener): the relay closes in hardware, 04/06 come up, the MCU boots and holds the relay itself | With no permanent feed nothing else can close the relay before the MCU has power. Vgs 5.5 V at 8 V in, 12.0 V on pulse 2a, -0.7 V reversed (`main_relay.cir` A) |
| Where the electronics feed comes from | **Pin 04**, ahead of its own protection, beside the injector feed | 2.95 A of electronics plus 3.8 A RMS of injector stays under the 10 A loom fuse. A blown 04 fuse also stops injection, so losing the ECU with it costs nothing extra |
| Pin 50's turn-off clamp | **A TVS to ground** (SMAJ48CA), not a diode to VBAT_PROT | See "Found on the way" |
| The after-run | Ignition off: the firmware stops the engine, asks for a save, and **releases the relay only once the engine has stopped and the save is written**, at most 60 s | The board drops its own supply. Releasing early would lose the stop's record. The save goes through the 10 s rate limit, and the relay waits for it, so a flapping ignition costs no extra flash writes |
| The trip loop | **Removed.** The overspeed trip module opens the main relay's coil feed | It had no Bosch pin. Opening the coil drops the ECU, the injectors and the metering unit together, and the GCU sees the CAN go quiet |
| Pin 25 | An operator stop: SHUTDOWN, no DTC, no red lamp, latched until an ignition cycle. **Also in hardware since 10 Nov** (below) | Like the ignition. **Polarity as Bosch draws it** (contact to terminal 31 = stop), the owner's decision on 10 Nov; seen once at first power-up (bring-up step 6) |
| Pin 21 | Amber DTC, SPN 97 FMI 31, after 2 s; clears after 2 s dry | A warning, never a stop. 2 s each way so fuel sloshing past the probe does nothing |
| Pins 09 and 14 | Read and passed to the firmware; **no function yet** | Bosch's drawing names them but does not say what the GCU sends. 09 reads 0–10 V |
| CAN | Net names kept; the service link moves to **1000 kbit/s** | Renaming nets churns three sheets for nothing. The mapping is written on the connector sheet |

### Found on the way

- **A sneak path that would have held the relay in forever.** The relay
  driver had a flyback diode from the drain to VBAT_PROT. That was safe
  while the coil was fed from the board's own battery feed. Under Bosch's
  wiring the coil sits on Term. 30, always live. With the relay open, the
  coil and diode fed the "unpowered" board: 22.8 mA through the coil, 2.7
  times its release current, with the board at 9.1 V (`main_relay.cir` B).
  The relay could never drop out. Bosch marks pin 50 "not equipped with
  freewheeling diode": the diode belongs in the relay. The netlist check
  now fails on any diode from pin 50 to a supply.
- **The decoupling check had been passing on nothing.** KiCad 10's
  `kicad-cli` writes the netlist one element per line. The check's pattern
  expected KiCad 7's inline form, found no parts, and passed on "0 supply
  pins". It now parses either form, and fails if it finds none. It checks
  50 pins, all decoupled.
- **Two open items closed.** The power ground (since 19 September) and
  the trip loop's missing pin. The netlist check reports none open.

### Proof

- `run_sim.py`: 26/26 blocks. `main_relay` is new; `trip_module_sense`
  is retired with the loop.
- `check_netlist.py`: connectivity OK, 0 open items. Five new checks:
  GND on pins 01/02, the 5 A fuse on pin 04, pin 21 an input, no diode
  from pin 50 to a supply, and two drivers on pin 50 with one woken from
  pin 71.
- Firmware: the unit tests pass (seven new), as do the boot tests,
  16/16 SIL scenarios and the service tool. Scenario 7 now checks that the
  relay opens 22.6 s after ignition off: after the engine has stopped,
  and after the stop is saved. `ECU_ABI_VERSION` is 2.
- `check_pcb.py`: footprints, links, nets, classes, widths and DRC pass
  after `gen_pcb.py`. Schematic parity fails on the Windows machine this
  was done on, 198 entries, almost all pins with no net. It fails the
  same on the unchanged board (199), so it is the KiCad build, not this
  change. It passed on the macOS setup. **Found 9 Nov:** KiCad 10.0.6
  drops every pin on an auto-named net (`Net-(...)`, `unconnected-(...)`)
  from parity, and only those. `check_pcb.py` now checks exactly those
  pins against KiCad's exported netlist, and parity passes. A pad on the
  wrong net still fails.

### The prototype, brought up to it (8–9 November)

The routed prototype board was updated in place, not placed and routed
again (`prototype/gen_board.py`):

- **`migrate`** records what `sync` cannot decide on its own (`BOSCH_MIGRATE`):
  - `/VBAT_IN` becomes `/V_BAT_1R` with its copper. The same rename goes into the committed router inputs `build/power.json` and `build/prototype.dsn`, which the board tests read.
  - The trip loop's parts go.
  - U301, J1001, J1007 and F101 take the new pad nets. J1007 grows from 6 to 9 positions, with pin 1 kept in place.
  - **J1001-1 and -2 are joined by a 2.5 mm F.Cu link.** Both positions are pin 04 now, but their pours had belonged to two nets and did not meet.
  - It is safe to run again.
- **`sync` places the 30 new parts.** Grown from the MCU end, the first try put three inputs' front ends 90–150 mm from J1007. Placement now:
  - starts from the connector and works inward
  - ignores GND and the supply rails when choosing a neighbour
  - on a tie, prefers a part placed in the same run

  Every input's protection and divider now sits at J1007.
- **The three new inputs moved on the MCU:** water in fuel, diagnosis request and the stop switch went from PE7–PE9 to **PD8–PD10** (`stm32_pins.py`). PE7–PE9 are three neighbours mid-way along the bottom row, in the CAN lines' corridor. Routed there, PE8 was walled in, and so were three CAN lines and SENSOR_5V_MON. PD8–PD10 are free pins on the side facing J1007. The firmware reads them through `ecu_io`, so it does not change.
- **`gnd_stitch`** gives each new F.Cu ground pad that reached no via a via to the L2 plane. `pour()` does this for every part, but `sync` did not, so 5 pads lacked one (Q807, Q808, C808, D807, C616).
- **D806 is no longer a placeholder** (`proto_rules.PLACEHOLDER` and `PARITY_OK` are empty). The reference now names the water-in-fuel clamp, a BAV199.
- Routing: `finish` and `finish_pass` routed all 42 new connections. A `rip` stage clears a net's tracks before its pins move.

  The result: **0 DRC errors, 0 unconnected items, schematic parity clean** (KiCad 10, this machine).

### Pin 25 kills the gates in hardware (10 November)

**The owner:** pin 25 is the operator's force shutdown, pressed when the generator is not behaving properly. So it has to work when the firmware is what is misbehaving. Until now it reached only the firmware.

**The change** (`hw/gen_sheet_mcu.py`, `stop_kill()`, on both boards):
- Q301, the inverter that raises `GATE_KILL`, now takes its gate from `~RESET` through a 100k (R307; R314 on the prototype).
- A 2N7002BK (Q302) with its gate on `SW_STOP` pulls that gate low while the button is pressed. `GATE_KILL` rises and every injector, metering and EGR gate drops, with no firmware in the path.
- `~RESET` stays at 3.0 V, above the MCU's 2.31 V threshold, so the MCU runs on, sees the stop and latches SHUTDOWN. Releasing the button does not restart injection.

**Proven by:**
- `sim/blocks/stop_kill.cir`, at the worst-high FET threshold:
  - pressed: 11.9 V on `GATE_KILL`
  - a 1 kΩ contact still kills; 47 kΩ of harness leakage does not; it trips at 10.8 kΩ
  - 0.9 ms from press to kill
- `check_netlist` STOP_KILL, on both boards.

**Polarity:** the drawing's (contact to terminal 31 when pressed), chosen by the owner on 10 Nov. If the machine shows a normally-closed contact, this path and the firmware both invert.

### Still open

- **The Rust simulator** mirrors `ecu_io`. Its fields and ABI are
  updated, but there was no Rust toolchain on this machine to build it.
  CI will build it, and so will a `cargo` on any of the three OSes. The
  committed Windows `.exe` is the old build until then.
- ~~At the machine: whether the fitted main relay carries its own
  suppressor.~~ Closed 10 Nov. Pin 50 drives the main relay and 69 the
  buzzer relay (owner). Neither needs to know about suppressors:
  - Pin 50's TVS works with one in the relay or without.
  - Pin 69's flyback diode (D811) goes to the board's supply. That is
    safe because the buzzer coil is fed from the same main-relay line,
    as Bosch draws it, so there is no sneak path when the relay opens.
- **Pin 25's polarity: as Bosch draws it** (owner, 10 Nov 2026). The
  switch is the external stop/emergency button, and pressing it
  connects pin 25 to terminal 31. It is no longer a question for the
  machine; first power-up shows it (bring-up step 6).
- **Pins 09 and 14 (owner, 10 Nov):** they stay as an analog input
  (09, 0–10 V into the ADC) and a digital switch input (14, contact to
  ground), at their current ratings. What they do is configured in
  firmware later. Until then the firmware reads both and acts on
  neither, so neither can change how the engine runs.

## 19. The boost cannot run away; heat and coating (12 November)

**Asked for:** the owner asked what still bothered us, then for fixes
for the 100 V boost and for heat: **"fix this"**.

**Found: nothing stopped the boost in hardware.** The TPS40210 holds
99.7 V through 2 × 499 k into FB. If either resistor opens (a cracked
1206, a lifted joint), FB reads 0 V and the controller runs at maximum
duty. Its DIS/EN pin was tied to "on" through 10 k, and nothing else
stopped the rail before a 150 V part failed (FET, diode or the 160 V
capacitor stack). The production board doesn't measure the rail at all.

| Question | Answer | Why |
|---|---|---|
| The cutoff | **A 110 V zener (BZG03C110-HM3) from BOOST_100V, through 470 Ω, into DIS/EN**; the pulldown goes from 10 k to 470 Ω | DIS/EN is an active-high shutdown, 0.7–1.3 V, rated 10 V (TI SLVS861F §6.1, §6.5, §7.3.7). 470/470 puts the zener at 1.5–2.8 mA at the trip, near its 5 mA test current, so its 104–116 V range applies. **Trip 105.0–119.3 V** over both corners; with feedback open the rail is held at 119.3 V, dissipating 0.66 W in the zener (`run_sim.py boost_ovp`) |
| Above the trip | **A 5.1 V zener (BZX84-C5V1-Q) on DIS/EN** | Holds the pin at 6.2 V with the rail at 160 V, under its 10 V rating |
| The MCU's stop | **`BOOST_DIS`: PTD15 (production), PD14 (prototype), through 100 Ω and a BAT54Q into DIS/EN** | 2.1 V on EN at the MCU's 2.9 V minimum high, 4.5 mA. The Schottky keeps a low or Hi-Z pin from loading the zener's divider. Hi-Z at reset leaves the boost running, as before |
| Firmware | **Above 106 V for 20 ms: `boost_dis`, SHUTDOWN, red DTC SPN 520192 FMI 0**, latched to the next ignition cycle. The boost is also off in SHUTDOWN | With the boost off, 12V_GATE collapses and nothing can inject, so the stop is made explicit. 520192 is the first proprietary SPN: J1939 has none for an injector boost rail. Production has no rail channel (`v_boost_rail` 0), so there only the zener guards it |
| Passives at the fault peak | **BOOST peak 104 → 120 V** in `assign_passives.py` | Nothing changes size: the 0805s on the rail are rated 150 V |

**Heat.** The hot parts were sized against a housing the prototype
doesn't have: Q104 at 139 °C junction with the EGR valve stalled at
6.4 A, on a 105 °C board. The firmware had no EGR control loop, so it
had no stall limit either. **Now it has a stall guard.** Over 5 A for
1.5 s, the bridge coasts (`egr_off`: the valve springs shut) for 5 s
and an amber DTC is raised: SPN 2791 (EGR valve control), FMI 6. The
third stall holds it off until the next ignition cycle. EGR is never a
reason to stop the engine. Bring-up step 7 adds a 10-minute full-load
heat check with a 100 °C limit.

**Spacing.** Every 100 V net keeps 0.6 mm. That is IPC-2221B's B2 row
for an uncoated external layer up to 150 V, so it's fine on a bench.
Raising it to 1.0 mm would fail hundreds of places, and many of them are
inside the FET packages themselves, where layout can't help. So **the
board is conformal-coated before it goes on the engine** (acrylic or
silicone, connectors and test points masked). The bring-up guide says
so, and so does the layout guide for production.

**The prototype, brought up to it.** `migrate boost_ovp` refits R403
(10 k → 470 Ω) and U301 (PD14 now drives `BOOST_DIS`); `sync` places
the five new parts beside U401. Sync dropped R437 inside the
ISNS_BOOST pour (Q401's source to the 62 mΩ sense resistor), and its
first routing cut that pour in two (`test_power_pours_connect`). R437
was moved to the nearest clear spot, left of the pour, and the four
nets were re-routed in one pass. 26/26 prototype tests pass, with 0
DRC errors, nothing unconnected, and the fab files regenerated.

**ABI 3.** `ecu_io` gains `v_boost_rail`, `i_egr`, `boost_dis` and
`egr_off`. The Python SIL and the Rust simulator's copies are updated.
The simulator wasn't rebuilt (owner: "no simulator").

## 20. The application in Simulink and Stateflow, with generated code (13 November)

**Asked for:** "a complete state flow model in MATLAB Simulink that is
able to generate code, and the new generated code we should be able to
flash in our ECU". The owner left the how to us ("do the best you can").
Design: `docs/superpowers/specs/2026-11-13-simulink-model-design.md`.

| Question | Answer | Why |
|---|---|---|
| What the models own | **The application layer**: the engine state machine, governor, rail control, the two calibration tables, the injector law, the trip decision and the five timed guards. Twelve models | That is the logic engineers tune and review. Tooth decoding, J1939, UDS, storage and the bootloader are event- and byte-driven platform code, already tested, and stay C |
| How they plug in | **Drop-in components** behind today's functions (`gov_step`, `mode_cmd` ...), selected by `ECU_MODEL` | One model for the whole tick would either slow the per-tooth trips (overspeed, sync) to the tick or split one state machine between C and model |
| The state machine | **A Stateflow chart driven by commands** (IGN_ON, TOOTH, RUN_OK, TRIP, RESET) | The tooth interrupt and the tick both change the state. `ecu.c` had five places that wrote it; all five now ask the chart |
| The guards | **Five small charts**, each its own model (`mode.c` holds the hand-written reference, moved out of `ecu.c` unchanged) | They reset at different times (water in fuel only at power-up) and run at different points in the tick |
| Where constants come from | **The C headers and tables**, read by `model/ecu_params.m` | A calibration typed in two places drifts. The `.slx` files are built by scripts, like the schematics |
| Code settings | ERT, reusable functions, inlined parameters, single precision, ARM Cortex-M, shared utilities | Runs on the STM32G474 and the S32K148 alike; no `double` on a single-precision FPU |
| Which is the reference | **Both builds, for now** | The hand-written modules stay until the generated build has run on the engine |

**The proof.** Every unit test and all 16 SIL scenarios pass on the
generated build. A back-to-back test (`model/test/run_b2b.sh`) runs each
generated model against its hand-written original on millions of
random inputs; the six charts are run 3 million random ticks each,
reaching every outcome (84 boost trips, 143 EGR stalls, 46 after-runs,
every engine state). They agree exactly, apart from one or two units in
the last place in the two tables, where Simulink orders its
interpolation arithmetic differently. The closed-loop model
(`ecu_app`: the real component models with a mean-value engine) starts,
holds 1500 rpm, takes 20 kW with a 1444 rpm low and stops on pin 25 in
Simulink (`model/test/sim_ecu_app.m`).

**Found on the way:**
- The governor first came out one unit in the last place off. The
  compiler, not the model, did it: it fused `set + RAMP*dt` into one
  multiply-add in the hand-written C. With `-ffp-contract=off` both
  agree to the bit.
- Simulating the charts in Simulink caught locals read before they were
  first written, which the C tests could not see. They start at zero in
  the generated C either way, but every chart now says so.
- `python -m ziglang cc` swallows the compiler's error messages on this
  machine. Two silent failures (a duplicated helper across two models,
  a missing source file) came from that; `zig.exe` called directly
  prints them.

**What it does not do yet: run on the board.** The generated code is
part of the firmware image and is flashed with it, over SWD or the UDS
bootloader. But the STM32 chip layer (ADC, timers, CAN, USB, flash) is
still unwritten, for either build.

**14 November, closing what still bothered us** (the owner: "can we fix
any of these"):
- **The boost's silent clamp, and a dead boost.** The hardware zener can
  hold the rail at 105 V, below the firmware's 106 V trip, and nothing
  said so. A dead boost showed only as "won't start". Now: held over
  104 V for 2 s raises amber SPN 520192 FMI 16; under 80 V for 0.5 s
  while cranking or running raises amber FMI 18. Neither stops the
  engine. Both are in the C and in a new chart, `ecu_boostm`; the
  back-to-back test agrees on every tick.
- **The state machine owns its conditions.** `ecu.c` used to decide
  when the ignition counted and when an ignition cycle had finished; it
  now sends TICK every millisecond and the chart decides both. The
  Simulink closed loop lost the copy of that logic it carried.
- **One command checks everything:** `./verify.sh`.
- **A test that passed by luck.** The hour-counter test depended on the
  edge generator's leftover fraction of a microsecond from earlier
  tests: that bias decided whether the governor's integral drifted up
  or down over a simulated hour. Adding a test before it flipped it.
  Each test now starts the edge clock clean.

## 21. The prototype's chip layer (14 November)

The owner, after the 4-layer board was confirmed: "do the best you can".
So the STM32G474 side of firmware guide §14, in `firmware/stm32/`.

**Choices made, each the simplest that is correct:**
- **Toolchain: the project's zig**, already in `.venv`, compiling against
  musl's headers and linking freestanding (zig's runtime supplies
  `memcpy`, `logf`, `fmodf`). Nothing new to install. The Arm GNU
  toolchain was downloaded and its checksum matched, but running a
  downloaded compiler was refused on this machine; zig made it
  unnecessary.
- **Registers, not ST's HAL.** ST's device header and Arm's CMSIS core,
  pinned and vendored with their licences. ST's HAL sources were read
  for the message-RAM layout, the DMA request numbers and the clock
  sequence, not copied. USB is TinyUSB 0.20.0 (MIT), vendored.
- **Peak and hold by the ADC's own watchdog.** ADC1 converts the active
  bank's shunt about every 0.45 µs; its watchdog interrupt is the
  crossing. The comparators were the other way, but bank A's shunt pin
  (PA2) is not a comparator input. A pure-C sequencer decides, so the PC
  checks it against a coil model: the peak arrives in 37 µs (the circuit
  simulation says 38), the hold stays within 9–11 A. It also carries
  rules of its own: no peak in 60 µs, over 26 A, longer than 5 ms, or
  started late, and the injection ends.
- **Two timers for one clock.** TIM2 captures the crank and cam at the
  core's priority; TIM5, started on the same edge, holds the injection
  compares at the top priority. One timer has one interrupt priority.
- **Stored data in bank 2,** so writes never stall code in bank 1, and
  the end-of-line record's copies in separate pages, so b survives a's
  erase. Firmware guide §14 item 11 said "the last page": it is now the
  last two.
- **The bootloader erases lazily**, because the tool waits 2 s and a
  full erase takes 5. Bank-1 erases run from RAM, feeding the
  watchdog, because a 22–40 ms stall is longer than its window.
- **Transmit by back-pressure.** The chip layer takes from the front of
  `can[]`/`can2[]` what the 3-deep hardware FIFO accepts and leaves the
  rest, so a long ISO-TP reply is paced by the bus, never dropped.

**Found on the way:**
- PB6, CAN2's transmit pin, comes out of reset with the USB-C
  dead-battery pull-down on it. The firmware releases it first thing.
- The core gives the EGR bridge no position command (`ecu_io` carries
  only `egr_off`), so the bridge stays coasting.

**Checked on the PC (`verify.sh`):** 11 sequencing cases on the coil
model; every pin, AF number and ADC channel against ST's data; the
images (vectors, bank-1 code, RAM, no double-precision code); and the
real bootloader core accepts `app_signed.hex` and refuses it with one
bit changed.

**Not checked: anything on a board.** Placeholders to settle at
bring-up are in `firmware/stm32/README.md`: the peak and hold currents
(U5), the metering PWM frequency, the crank and cam edge, and the tick's
real duration (`tick_max_cycles`).

## 22. The whole ECU as one model, with buttons (16 November)

The owner sent two photographs of a production model-based ECU (dSPACE
TargetLink): a TRIGGERS block firing the tasks and interrupts into a
MODEL block, a "Set PGNs / SEND all PGNs" J1939 area, and Build, Clean,
Bootloader and J-Link buttons. They asked for the same for this ECU: "do
what is the best for the ECU".

**Decided: the model owns everything signal-level, C keeps what is event-
or byte-driven.** Two more component models, each proven bit-exact
against the C it replaces on 3 million random steps:
- **`ecu_sensors`:** the 5 V correction, the end-of-line trims, the NTC
  and linear transfer functions, and the debounced range faults
  (`sensors.c`).
- **`ecu_j1939`:** the data bytes of EEC1, ET1, EFL/P1 and HOURS
  (`j1939.c`). Sending them, the transport protocol, DM1/2/4 and the
  requests stay in C.

**`ecu25kva.slx`** replaces `ecu_app`:
- **TRIGGERS:** a Stateflow scheduler firing initialisation, a
  per-cylinder event and the 1 ms, 20 ms, 500 ms, 1 s and 10 s tasks.
- **MODEL:** function-call subsystems holding the 15 component models.
- **PLANT:** the engine, the rail and the sensor voltages.
- **Buttons:** `ecu_project.m` generates, builds, flashes (ST-LINK or
  J-Link), cleans, checks and simulates, with a PCB selector. Errors are
  shown in MATLAB.

Simulated closed loop with 16 checks: the SIL limits, the sensor chain,
the injection and the J1939 frames.

**To make this possible, the components lost their own rate.** Their
charts were fixed at 1 ms. Now every component is sample-time
independent and takes its task's rate. The regenerated C differs only
in its timestamps.

**From now on the `.slx` files are what you edit.** The `mdl_*.m`
scripts lay a model out from scratch and overwrite edits, so they are
for starting over. The back-to-back test is how a deliberate change is
caught and then carried into the C reference.

**Found on the way:** the generated `initialize` functions zero every
array they are given. Passing the live end-of-line trims to it would
have wiped them on every sensor reset. The glue gives it scratch arrays.

**The MATLAB here is an academic licence**, and every generated file
says so. The owner: education and testing first; the code is
regenerated under a commercial licence before any commercial use.

## 23. The 20 kVA set's cascade PID, carried over (16-17 November)

The owner sent the control diagram of the AG48 ECU, tested on a 20 kVA
genset: engine states → RPM setpoint → outer PID (speed) → position
command → inner PID (position) → PWM → solenoid valve → crankshaft. They
asked for it to be carried over, and for any mistakes to be corrected:
"use it all because the logic would be same".

**It does not map one-to-one, and that is the first correction.** That
engine has a fuel actuator with a position sensor; this one is common
rail (Bosch MD1CS162). Our governor's output is fuel mass, which the
injector law turns into a time, and there is no position to control. The
cascade's idea fits in three places, and all three are now in:
- **Metering valve: rail pressure → valve current → PWM.** The rail PI's
  output is now a current command, and a new inner loop
  (`actuate.c mu_step`, model `ecu_mucur`) feeds the battery voltage
  forward and closes on the coil current. This is what Bosch does: the
  old ECU's recording runs on a current setpoint, `MeUn_iSet`. Before
  this, a hot coil or a low battery moved the valve: the metering
  block's "fails both corners".
- **EGR valve: target position → position PID → bridge PWM**
  (`egrp_step`, model `ecu_egrpos`), on the valve's own position
  sensor, pin 37. The bridge was never driven before. The target table
  is zeros until the emissions calibration exists, so today the loop
  coasts, as before. The structure is ready.
- **Engine states → speed setpoint:** OFF, IDLE, OPERATING, STEADY
  (`spdst_step`, chart `ecu_spdst`). The governor gains an idle input.
  Warm-up idle is a calibration, `SPD_IDLE_MS`, and it is 0, so the set
  goes straight to rated speed. A genset whose DSE expects rated speed
  should not idle on its own; set it if your sets do.

**Corrections to the diagram as drawn, applied here:**
- **Derivative on the measurement, not the error,** and filtered. A D
  term on the error kicks the actuator every time the target steps.
- **Anti-windup.** The integral stops while the output is pushed into
  a limit. The diagram has none, and a wound-up integral overshoots
  when the limit releases.
- **The inner loop must be much faster than the outer.** The coil's 3 ms
  against a rail loop of tens of ms holds that; so does a position loop
  of tens of ms against a speed loop of seconds.
- **The comparators are differences, with the sign the actuator needs.**
  For a normally-open metering valve, more current means LESS fuel. The
  rail PI already has that sign; the diagram's "=" hides it.
- **Coast, don't brake, at a closed EGR target.** Driving into the
  closed stop stalls the motor and trips the stall guard; the spring
  closes the valve.

**The chip side.** The metering shunt carries current only while its
FET is on, so a free-running scan reads the coil current or zero at
random. TIM20's spare compare channel sits at half the on-time, and its
compare pulse triggers one ADC2 injected sample per PWM period. The EGR
bridge is TIM1 PWM, sign-magnitude, with EGR_EN high only while driving.

**Mistakes of mine, found by the checks:**
- **The SIL plant had no coil:** the valve shut the instant it was told.
  With a real 3 ms coil, scenario 5's "rail never above its value at the
  trip" was not physical. It now allows a fraction of a bar; a real
  build-up would be tens.
- **The hot-coil scenario's expected duty ratio was wrong:** 1.29 where
  Ohm's law gives 1.41. The check now computes it from the plant.
- **A Stateflow chart writes its outputs only in entry actions,** and
  holds them in the caller's storage the rest of the time. The new
  chart's glue passed fresh local variables, so between transitions the
  governor read an uninitialised "idle". Seven unit tests and five
  scenarios caught it on the model build. The back-to-back test did
  not, because it reuses its variables. The glue now owns that storage,
  as every other chart's does.
- **The Simulink plant fed the coil current straight back in the same
  step** (an algebraic loop). The ADC reads the current already flowing,
  so the measurement now comes from the coil's previous step.

**Proven:** all three models bit-exact with their C on 3 million random
steps; the governor too, with idle switching. A 17th scenario, a coil
25 % hot on a 12 V battery, holds the rail within 1.3 %. Unit tests
cover each loop and the states.

**ABI 4.** `ecu_io` gained `i_mu`, `i_mu_valid`, `egr_duty` and
`spd_state`. The Rust simulator's binding (`simulator/crates/sim/src/fw.rs`)
needs the same four fields and `ABI_VERSION = 4`. Until then it refuses
this firmware, saying so. It was left alone as asked.

---

## 24. The 20 kVA set's fault diagnoses, adapted (18 November)

The owner sent the 20 kVA genset's DSM sheet: a fault-diagnosis table with
SPN and FMI, detection conditions, debounce and healing times, and lamp
actions. They asked whether it helps, then said to continue. Transcribed,
mapped row by row and flagged in `docs/research/13-dsm-20kva.md`.

**It is the same kind of correction as §23.** The 20 kVA engine has a fuel
rack; this one is common rail. So its rack faults become the metering valve's
and the rail's, and the EGR rows carry over almost as written, because the
EGR hardware is the same kind of thing.

**What went in:** `firmware/core/diag.c` holds 11 conditions, every one
**amber**:
- **EGR (SPN 2791):** open load (/5), stuck open (/0) and stuck shut (/7),
  diagnosed only from 10 to 15 V.
- **Metering valve (SPN 1347):** open load (/5) and over current (/6).
- **Rail pressure:** not following its target (157/7).
- **Speed:** a high-speed warning at 1590 rpm (190/16), and turning on oil
  pressure with no crank teeth (190/8).
- **Oil pressure with the engine stopped** (100/2).
- **Battery:** high (168/16), and low while running (168/18).

Each condition has its own debounce and healing time (`diag_def`), stepped by
one Stateflow chart, `ecu_deb`, with an instance per diagnosis. It is the
19th component model, and back-to-back it is exact over four instances at
once.

**What did not go in, on purpose:**
- **The DSE keeps** oil and coolant shutdowns, fuel level, charging, crank
  attempts and the maintenance timers. The MD1CS162 has no pins for them, and
  "follow only Bosch".
- **No battery shutdowns.** A battery is no reason to stop a genset.
- **Only standard J1939 codes,** so the DSE4522 shows the right text. The
  sheet uses FMI 22 (which J1939 doesn't define) and the maker's own SPNs.

**The sheet's mistakes, not copied:**
- Speed sensor erratic as written fires at standstill.
- The battery and alternator shutdowns aren't limited to running, so they
  would trip during cranking.
- The battery warnings use the shutdown enables.
- Three EGR codes share one condition.
- Two resistance bands look like normal readings.
- A filter row has no variable.

**Found on the way:**
- **The lamp rule called every speed fault red except underspeed.** A
  high-speed warning would have lit red and set Protect, and the DSE stops on
  Protect. Red is now overspeed only (FMI 0).
- **The unit tests powered the ECU from 24 V,** stale from before the field
  evidence settled a 12 V system. They also held every sensor at mid-scale,
  which is a stopped engine with 500 kPa of oil and a coasting EGR valve half
  open. Both are real faults now, so the test rig reads 13.5 V, 0 kPa and the
  valve shut.
- **The metering valve runs out of authority at no load on a hot coil or a
  low battery.** The rail deviation diagnosis caught it in scenario 17: a
  12.5 Ω coil on 12.0 V reaches 0.96 A of the 1.35 A that closes the
  normally-open valve. From 4.2 to 8.8 s, at no load, the rail sits on the
  relief valve at 1800 bar against 827. The scenario only checked 14–16 s
  at 20 kW, so this was never seen. At 11 V a cold coil (1.1 A) does the
  same. **It rests on the 10 Ω coil, which is an assumption.** Bosch
  metering units are nearer 3 Ω, and then the authority is ample. The real
  metering unit's coil resistance settles it, so read it off the part or
  measure it. Scenario 17 now keeps it as evidence, and scenario 18 runs
  loaded.
- **The fault table held 8 active faults.** It now holds 16; DM1 sends
  more than one as a BAM.

**Proven:**
- Unit tests for the debounce, every condition and its gating, and four
  end-to-end cases, all on both builds.
- Back-to-back exact.
- Scenario 18: EGR stuck open, then a battery that stops charging. Both
  amber, nothing else stored, the engine never stops.
- 18/18 scenarios on both builds.

**ABI unchanged (4).** `diag` reads only fields that already existed.

---

## 25. The metering valve's coil, measured: 2.5–5 Ω (18 November)

The owner measured the set's metering unit (pin 88): **2.5–5 Ω**. Everything
had assumed 10 Ω, a class guess from before any part was known. Bosch
metering units are about 3 Ω, so this fits.

**What it settled.** §24 found the valve out of authority: a hot 10 Ω coil on
a low battery could not reach the 1.35 A that closes it, so at no load the
rail sat on the relief valve. With the measured coil the worst corner (5 Ω at
+125 °C is 6.91 Ω) on 11 V still reaches 1.6 A. Scenario 17 now runs that
corner and holds the rail within 3 % at no load and 1.3 % at 20 kW, with no
rail-deviation fault.

**What it changed:**
- **The current loop** (`actuate.h`). Nominal is 3.75 Ω. The current that
  closes the valve, 1.35 A (`MU_I_FULL`), stays an assumption and is now
  separate from the coil: it is the metering unit's own data, from its part
  number. Feedforward is command × 5.0625 V ÷ battery. The gains are scaled
  by 3.75/10 so the loop keeps its dynamics (KP 0.075, KI 7.5). The
  integral range is widened to 0.4 to cover 1.85–6.91 Ω. `ecu_mucur` is
  regenerated; back-to-back exact.
- **"Valve closed" is a current now, not a duty.** The trip and the reset
  set a raw duty of 1.0. That was 1.35 A in a 10 Ω coil, but in a cold
  1.85 Ω coil it is 7.3 A, or 8.6 A at 16 V. They now set the feedforward
  duty for the closing current (`mu_ff`).
- **The measurement is trusted only while it reads sane.** With 1347/5 or
  1347/6 active the loop runs on feedforward alone, so a sense chain that
  reads low cannot wind the duty up. Feedforward alone puts at most 2.74 A
  into the coldest, lowest coil. So the over-current line moves from 2.5 A
  to 3.0 A, above anything legitimate and inside ISNS_MU's 3.3 A range.
- **R501 must be rated at least 0.5 W** (`bom_requirements.md` MU-ISENSE):
  2.74 A is 0.37 W in 50 mΩ.
- **The circuit block** (`metering_unit_pwm.cir`) runs 3.75 Ω, 11.25 mH
  (keeping the 3 ms time constant, since the inductance is still
  unmeasured), 18.75 % duty, and corners at 1.85 Ω and 6.91 Ω. Two new
  facts came out of it:
  - Open loop gives 0.52 A, not Ohm's 0.675 A. The freewheel diode's
    0.7 V matters against only 2.5 V across the coil.
  - At 100 Hz the current touches zero every period and no longer averages
    like 1 and 10 kHz. 100 Hz is out; the firmware drives 1 kHz.
- **The electronics feed's current bound (pin 04; the check still said "pin 21" until §26) no longer adds the coil's freewheel current.**
  D501 returns it into VBAT_PROT and back to the battery, so it runs
  against the feed's draw. Adding it was the safe direction at 0.86 A; at
  2.5 A it would have failed the L101 heating check for a current flowing
  the other way. The reverse current is bounded separately (2.48 A, under
  F101).
- **The SIL engine** uses a 3.75 Ω coil and the 1.35 A closing current.
- **The Simulink whole-ECU plant** (`mdl_ecu25kva.m`) uses the same coil. Its check "current = duty × 1.35" only held for 10 Ω (where full duty was 1.35 A); it now checks current = duty × 13.5 V ÷ 3.75 Ω. 20/20.

**Still open:**
- The closing current (part number on the pump).
- The coil's inductance.
- **There is no fast hardware current trip on pin 88.** A stuck-on FET puts
  8.6 A through R501, and only the 20 A fuse ends it.

**Proven:** the metering block at all corners, the power block, unit tests on
both builds (the loop at both corners, half and full command), back-to-back
exact, and 18/18 scenarios on both builds.

---

## 26. The water-in-fuel sensor's load, and the main relay's contacts (21–22 November)

The owner sent two more values: the water-in-fuel sensor (pin 21),
**20–50 mA and 1–4.7 kΩ**, and the main relay, **5–10 A at 250 VAC / 30 VDC**.

**Water in fuel.** The two numbers can't describe one thing: 1–4.7 kΩ at
12 V passes 2.6–12 mA, not 20–50 mA. So they're read as the sensor's
**supply current** (drawn from the main-relay line, not the ECU) and the
**load its output wants** at pin 21. If the sensor's label says otherwise,
this reading is the one to revisit (`bom_requirements.md` WIF-LOAD).
The owner confirmed the part on 22 November, **Bosch F 002 H23 583**. Its
public listings give no electrical data, so the count of wires on its
connector (3 = active, as read; 2 = a probe to ground) is what settles it.

The standard input channel is about 10 kΩ once its transistor conducts: too
light. Pin 21 alone changes:
- **R818 goes 10k → 3.3k.** It is now a 1210: `assign_passives.py` sizes it
  for 24 V continuous across it, which is 0.16 W.
- **R819 goes 4.7k → 1.5k,** so the threshold stays where the other
  channels have it.

The sensor sees 3.4–3.6 kΩ from 9 to 16 V at −40 and +125 °C. An open
output reads dry, and 6 V reads water. `discrete_input.cir` has a new
branch, W21, that checks all of it. The routed prototype took the change
through a migration (`WIF_MIGRATE`, refit R818/R819), then `sync`,
`finish` and `fab`: 26/26 tests pass, 0 design-rule errors, 0 unrouted.
The production board was rebuilt; 16 parts of the discrete block repacked.
The firmware doesn't change: active high, 2 s debounce.

**The main relay is off-board, but what flows through its contacts is
ours.** Terminal 87 feeds pins 04 and 06 (10 A fuse each) and the
main-relay line. The block bounds, added:
- **8.83 A running.**
- **13.8 A with the EGR stalled,** for up to 1.5 s per try.
- The fuses behind it allow 20 A.

**A 5 A relay is undersized. A 10 A relay has 13 % margin running, is
1.38× over in a stall, and would weld before a fuse blew.** Requirement: a
12 V automotive relay of **30 A or more** (`bom_requirements.md`
MAIN-RELAY), checked in `check_main_relay`. The relay's coil resistance is
still needed; 160 Ω is assumed.
**22 November: the requirement is reversed.** The owner gave the part
number of both the buzzer relay and the main relay, **4H.865.27.0.00**. It
is a KOEL "2½-relay board, 12 V DC", with both as PCB relays. It is the
set's own part and the Bosch ECU runs with it, so it stays; the ECU is
what gets replaced. The 30 A relay becomes the fallback. What decides it
is a clamp-meter reading of terminal 87 on the running set; the ECU must
not draw more than the Bosch one did. If the margin is thin, the fix is
on the ECU's side: the EGR stall limit and time, and the inrush into the
bulk capacitors (`bom_requirements.md` MAIN-RELAY).

**Found on the way: the electronics feed's checks still said "pin 21".**
That was the KOEL harness reading. Since the Bosch pinout (§18) it has been
pin 04 (F101 sits on V_BAT_1R), and the labels now say so. The numbers were
always pin 04's.


## 27. The metering valve's closing current: 1.8 A, from Bosch's data (22 November)

The owner gave the metering valve's part number, **Bosch 0 928 400 820**
(it was already confirmed against the drawing on 10 November). There is
no public datasheet for that number. Published Bosch metering-unit data
(third-party service pages, the same family) gives:

| | Bosch family data | This firmware before |
|---|---|---|
| Coil resistance, 20 °C | 2.3–3.15 Ω | measured on the set: 2.5–5 Ω (§25) |
| Idle current | **1.38–1.43 A** | the valve closed at 1.35 A |
| Maximum working current | **1.8 A** | — |

**The 1.35 A assumed since §23 is below the published idle current,** so the
rail loop could not have reached idle current. `MU_I_FULL`, command 1.0
("closed"), is now **1.8 A**:
- `MU_V_FULL` becomes 6.75 V (1.8 × 3.75).
- The loop gains are scaled by 1.8/1.35, to keep the loop's dynamics in amps: `MU_KP` 0.1, `MU_KI` 10.
- `MU_INTEG_MAX` goes to 0.5. The hot 5 Ω coil at 13.5 V needs +0.42 of duty over the feedforward.

**What it costs:**
- **A hot 5 Ω coil (6.91 Ω) cannot reach 1.8 A below about 12.4 V.** The set
  charges at 14.5 V, so it only matters with charging lost. Then the loop
  saturates at full duty: 1.59 A on 11 V. That is tested in `test_core.c`
  and pinned in `check_metering_unit_pwm`. **The engine scenario found what
  it means:** at no load on 11 V the valve can't shut far enough, so the rail
  runs 95 % over its target. That leaves it to the pump's pressure-limiting
  valve, and 157/7 (amber) is stored; the engine keeps running. Scenario 17
  now checks that the rail holds on 13.5 V (within 3 %) and pins the 11 V
  case as evidence. Before, it ran only at 11 V. If the bench shows the real
  closing current is nearer idle than 1.8 A, the 11 V case goes away.
- **Feedforward alone** (once the measurement is distrusted, 1347/5 or /6)
  gives the cold 2.5 Ω coil up to 3.65 A at command 1.0. That is over the
  3.0 A line, and was 2.74 A before. Up to idle current it stays under the
  line.
- **The main relay's running load** goes from 8.83 A to **9.28 A**, and to
  14.2 A with the EGR stalled. A 10 A relay now has 8 % margin. The 30 A+
  requirement stands.
- **The SIL engine and the Simulink plant** close the valve at 1.8 A.
  `ecu_mucur` is regenerated.

**Still to confirm on the bench:** the closing current itself, and the
coil inductance, with the real unit on a current-controlled supply.


## 28. The crank speed sensor: Bosch DG-6-K, 0 281 002 214 (22 November)

The owner gave the crank sensor's part number. Bosch's sensor catalogue
gives the DG-6-K family's data:
- winding resistance 860 Ω ±10 % at 20 °C, rising 0.4 %/°C;
- inductance 370 ± 60 mH at 1 kHz;
- 20–7000 rpm on a 60-2 wheel, the same as this engine's;
- output 210 V peak at a 0.3 mm gap and 7000 rpm, and 170 mV at 1.5 mm
  and 50 rpm.

The design had assumed 20 V at 1500 rpm and 2 V at cranking. Scaled by
speed, the real sensor gives:

| | Real sensor | Design |
|---|---|---|
| 1500 rpm, tightest gap | **45 V** | 20 V assumed |
| 1650 rpm (the trip), tightest gap | 49.5 V | under the SMAJ48CA's 53.3 V minimum breakdown |
| Where the TVS starts to clip | 1777 rpm | clipping keeps the zero crossing, so no teeth are lost |
| Clamp current per leg at 1650 rpm | 4.6 mA | 4.7k per leg |
| 150 rpm cranking, widest gap | **0.51 V** | 2.6× the ±198 mV hysteresis |
| Slowest speed still seen at 1.5 mm | 58 rpm | |
| Coil at 1500 Hz | 3.6 kΩ | 1.7 % lost into the 100k bias |

**No circuit change.** The front end was sized for a signal 2.25× smaller
at speed, but its zero-crossing design doesn't depend on amplitude, and
every corner above passes. These are now checks in
`check_vr_conditioner`. The TVS note on the schematic still says "about
20 V at 1500 rpm"; its conclusion (48 V clears the trip) holds.

**Still worth doing on the machine:** the crank sensor's voltage while
cranking, cold. It confirms the real gap.


## 29. The cam (segment) sensor: Bosch Hall, 0 281 002 667 (22 November)

The owner gave the camshaft segment sensor's part number. Bosch's
aftermarket catalogue (2013/2014, "Hall speed sensor without cable") has
this exact number:
- supply: 5 V rated, range 4.7–18 V, 5.6 mA typical;
- output: open collector, sinks 0–20 mA, saturation ≤ 0.5 V, switching ≤ 1 µs / 15 µs;
- air gap 0.2–1.8 mm, speed 0–4500 rpm, −40 to +150 °C.

It is what `cam_frontend.cir` assumed from the pinout: a 3-pin, open
collector Hall sensor on 5V_SENSOR (pin 45). New checks in
`check_cam_frontend`:
- the 10k pull-up sinks 0.53 mA, 38× inside the rating;
- the saturated low (≤ 0.5 V) is under the pad's 0.99 V;
- the 22 nF filter delays the edge 93 µs, 0.84° of crank at 1500 rpm,
  which is irrelevant for a sensor that only picks the cycle;
- the cam turns at 825 rpm at the trip.

**One near miss, kept as evidence:** in `sensor_rail.cir`, a healthy
sensor group holds 4.69 V during a short on another group, at the
stacked cold corner. That is 10 mV under this sensor's 4.7 V minimum,
during a fault only. The nominal rail is 5.0 V.

**Open: how many segments the cam wheel has.** The firmware's decoder
(`crank.h`) expects one cam pulse per cycle. "Segment sensor" may mean a
wheel with several segments, typically one per cylinder plus a marker.
That changes the decoder, not the circuit.

**23 Nov (owner's crop of the drawing):** pins 3/2/1 to ECU 45/46/44,
the three wires twisted, as the circuit assumed. The crop doesn't give
the segment count, so the question stays open. It matters at the first
start: with several segments per cycle the decoder sees a cam pulse in
every revolution: `crank.c` resets the revolution count at every gap and
its phase flag flips on and off each turn, so it never holds a phase it can
inject on reliably. Bring-up: count pin 46's pulses over two crank revolutions
(scope, or the service tool) before the first start. **Answered by §39:** the decoder now learns the wheel; the count is still
wanted for the TDC check.


## 30. The rail pressure sensor: Bosch 0 281 006 425 (22 November)

The owner gave the rail pressure sensor's part number. Listings give it
as an **1800 bar** Bosch rail sensor, M18 × 1.5, cross-referenced to
Cummins 5.9 L parts (0 281 002 851, 5093112AA). That is the RDS4 family.
The firmware already scales the rail at 0.5–4.5 V = 0–1800 bar
(`sensors.c`), so the range now comes from the part; the 0.5–4.5 V curve
is still the common Bosch one, not this part's own data sheet. No change
in code, only the comment.

What it means in volts, on a 5 V supply:
- 0 bar (engine stopped) is 0.50 V;
- the rail table's 827 bar at no load is 2.34 V;
- its 1171 bar at full load is 3.10 V.

**A check on the set confirms the curve.** Ignition on, engine stopped:
pin 35 (signal) to pin 08 (its ground) should read about 0.5 V. Below 0.2 V or
above 4.8 V the firmware calls the sensor faulty (SPN 157 FMI 4 / 3).


## 31. The oil pressure sensor: Honeywell PX3AN2BF010BSDAX (22 November)

The owner gave the oil pressure sensor's part number, a **Honeywell PX3**
heavy-duty transducer. Honeywell's PX3 data sheet decodes it as:

| Code | Means |
|---|---|
| A | Metri-Pack 150 connector |
| N2 | 1/8-27 NPT port |
| B, F | brass housing, F-code O-ring |
| 010B | **0–10 bar** |
| S | sealed gauge |
| DA | **ratiometric 5 V, 10–90 % of supply (0.5–4.5 V), diagnostics on** |

Its other figures:
- 5 V ±0.25 V supply, 3.0 mA max, protected to ±16 V;
- total error band ±1.0 % FSS (±10 kPa) from −20 to 85 °C;
- response under 2 ms.

**This is what the firmware assumed:** oil at 0.5–4.5 V = 0–1000 kPa
(`sensors.c`), now from the part's own data sheet. **Its diagnostics mode
fits the fault checks.** An internal fault (EEPROM, bridge, low supply)
rails the output at 2.5 % (0.125 V) or 97.5 % (4.875 V), and so does a
lost ground. The firmware's limits, 0.2 V (oil) and 4.8 V, catch both, as
SPN 100 FMI 4 / 3. The new unit test `test_sens_oil_px3` checks the two
rails and full scale. No code change, only the comment.

On the set: oil is pin 80, with its own return on 36. Engine stopped, it
should read 0.5 V; the oil-at-rest diagnosis (100/2) uses 100 kPa
(0.9 V).


## 32. The coolant sensor: Bosch 0 281 002 209, and Bosch's NTC table (22 November)

The owner gave the coolant sensor's part number. Bosch lists it as an
NTC, **2.5 kΩ ±6 % at 20 °C**, which is the firmware's assumed 20 °C point.
Bosch Motorsport publishes the characteristic of its 2.5 kΩ NTC (NTC
M12-H), −40 to 150 °C, ±1.4 °C at 25 °C and ±0.8 °C at 100 °C.

**The firmware's beta law (β 3450) did not follow it at the hot end:**

| Real | 60 °C | 80 °C | 100 °C | 110 °C | 130 °C |
|---|---|---|---|---|---|
| Read with β 3450 | 60.7 | 81.7 | **102.8** | **113.9** | 135.9 |

This matters because the ECU sends the temperature to the DSE in ET1. With
the 20 kVA sheet's limits, 100 °C warning and 104 °C stop, **a real 101 °C
coolant would have stopped the set.** *Corrected in §35:* those are the
20 kVA set's limits. The 25 kVA set's DSE is set at 150 / 200 °C, so on this
set the ECU's own reading is what protects the engine. That makes an
accurate hot end matter more, not less.

**Fixed:**
- Bosch's 20-point table is in `sensors.c` (`ntc_t`, `ntc_r`), interpolated in ln(R).
- The Simulink `ecu_sensors` model reads it through `ecu_params`. Wrapped C tables are now read as one row.
- The model is regenerated and checked bit-exact against the C (b2b).
- The PC engine model and the Simulink plant use the same table.
- `test_sens_convert` checks the table's own points (−40, 0, 80, 100, 150 °C) and 104 °C to 0.1 °C, and both ends.

Below −40 °C the reading holds −40 until the open-circuit fault (above 4.8 V).
Above 150 °C it holds 150 until the short fault (below 0.1 V).

**The table is the family's, from Bosch Motorsport,** and matches this part's
20 °C value and tolerance. A check on the set: unplugged, the sensor's
resistance at a known coolant temperature, e.g. 323 Ω at 80 °C.


## 33. The boost sensor's NTC answers U2, and two faults on the sensor inputs (22 November)

The owner gave the boost sensor's part number, **Bosch 0 281 006 102**.
Bosch's catalogue lists it as a **DS-S3-TF**:
- 50–400 kPa absolute;
- 4.75–5.25 V supply, output load −1 to +0.5 mA, 1 ms response;
- −40 to 130 °C;
- **pin 2 an NTC**, pin 1 ground, pin 3 +5 V, pin 4 output.

Bosch's pinout wires pin 2 to ECU pin 79 (`I_A_BTS`) and pin 1 to pin 34.
**That answers U2:** the charge-air element is a bare thermistor. The
boost pressure scaling (50–400 kPa at 0.5–4.5 V) was already right.

Following it through the boards found two faults, both there since the
schematic was first drawn:

1. **The sensor grounds went nowhere.** SGND_34 and SGND_36 reached only
   the INA592s' −IN. Pin 34 (`G_R_BPS`) is the ground of the boost and
   coolant sensors, and pin 36 of the oil and EGR position sensors. Their
   supply current had no return, so those four sensors could not have
   worked. `sensor_differential.cir` modelled a grounded return the
   schematic did not have. Fixed: **R633 and R634, 0 Ω, tie them to GND.**
2. **The coolant NTC (pin 33) had no pull-up**, and nor would pin 79. Both
   were drawn as INA592 channels, which suit a sensor that drives its
   output. The firmware assumed a 2.49k pull-up the board did not have.
   - The INA592's +IN is 18k to ground, ±20 % absolute. Adding a pull-up in
     front of it would put an open sensor at 4.3–4.5 V, on top of a −40 °C
     one.
   - Fixed: **a 2.49k 0.1 % pull-up to 5V_SENSOR_A, then 100k/160k**. That
     is a 260k load the firmware takes out exactly (`NTC_LOAD`). An open
     sensor reads 4.95 V and −40 °C reads 4.71 V, so the common 4.8 V open
     limit separates them.
   - Two INA592s go (×5 → ×3). The ADC scaling for those pins goes from
     G = ½ to 16/26.

**Charge-air temperature in the firmware:**
- It is read from pin 79 with the same table (`sens_aux_step_1ms`).
- Its faults are SPN 105 FMI 3/4.
- It is sent to the DSE as J1939 IC1, SPN 105, every second.
- The channel sits outside the five-sensor arrays, so the end-of-line
  record keeps its format.
- **ABI 5** adds `v_bts` and `bts_c`. The Rust simulator lags, as before.
- In Simulink since §34 (`ecu_sensaux`).
- The table is the coolant's, Bosch's 2.5 kΩ NTC. It is the same Bosch
  family, but not confirmed for this part.

**Boards:**
- **Prototype:** migration `ntc` drops U602, U605 and their tails, and
  `sync` places the new parts. The old channels keep their reference
  numbers as "ghosts", so no other part renumbers.
- **Production:** rebuilt.

**Self-heating:** 2.5 mW in the NTC at 20 °C. That is about 1.4 °C in
still air, much less in coolant or moving charge air.


## 34. Fixes without new data: the metering valve when its reading fails, and the netlist gate (23 November)

The owner asked for everything fixable without new data to be fixed.

**The netlist gate now asks the questions §33's faults escaped** (`hw/check_netlist.py`, both boards):
- pins 34 and 36 must reach GND through 10 Ω or less;
- pins 33 and 79 need one pull-up to 5V_SENSOR, and no INA592.

Run against the design as it was before §33 (9ee3025), all four fail and
name the parts. **Pin audit:** every one of Bosch's 46 pins was checked (the other 48 are unconnected, as on the drawing)
against the netlist. The sensor returns 08, 30 and 44 go straight to GND,
the CAN channels match Bosch (55/77 J1939 at 250k, 87/86 service at 1000k),
and nothing else was found. **Open:** the EGR position sensor's type
(Padmini, pin 37). If it is a bare potentiometer, the INA592's 18k load
bends it by up to 6 %.

**The metering valve when its current reading fails** (prototype only:
production has no ISNS_MU). A new scenario, 19, cut the reading at 20 kW
on the cold 2.5 Ω coil. That found three things:

1. **The loop trusted an impossible reading for 500 ms**, the DTC's
   debounce, and wound its integral up. **The coil drew 3.7 A.** Now a
   reading that cannot be right stops being trusted after
   `MU_DISTRUST_MS`, 10 ms or three coil time constants. "Cannot be right"
   means driven with no current, or over 3 A. The DTC keeps its 500 ms.
2. **Open load was judged by duty above 20 %.** A cold 1.85 Ω coil runs a
   loaded set at 15 % on 14.5 V, so a dead reading there was never
   flagged. Now it is judged by the current the highest coil (6.91 Ω)
   would draw at that duty and battery: over 0.25 A, the coil must show
   current (`DG_MU_DRIVEN`).
3. **The fallback assumed a nominal 3.75 Ω coil**, so a cold one got up to
   twice its current.
   - Now, while the reading is trusted and above 0.9 A, the coil's
     resistance as the loop sees it (duty × battery ÷ current) is learned,
     with τ 1 s. Above 0.9 A the freewheel diode's drop is under 8 %.
   - The fallback scales its command by learned ÷ nominal.
   - With nothing learned (production, or a reading bad from power-up)
     it stays nominal. Assuming the lowest coil there would leave a
     nominal one unable ever to close the valve.

**Scenario 19 now:** 1347/5 is raised, the coil peaks at 1.43 A (never
over 1.8 A), the rail holds within 8.5 % at 20 kW, and the engine keeps
running. **19/19 scenarios** on both builds.

**Charge-air temperature in Simulink:** a new component model,
`ecu_sensaux` (20 models now), matches `sens_aux_step_1ms` bit for bit in
b2b, both FMIs included.

**Left for data, not design:**
- the EGR position sensor's type;
- the cam wheel's segment count;
- the main relay's measured current, which sets whether the EGR stall
  limit or the bulk-capacitor inrush needs to come down;
- the metering valve's bench closing current and inductance;
- the injector's coil resistance.

The INA592's AEC-Q100 status is a production question, deferred with the
production board (owner, 23 Nov: the prototype first).


## 35. The 25 kVA set's own settings replace the 20 kVA sheet's (23 November)

The owner: "everything we build now is for 25 kVA, but some data was given
for 20 kVA; make changes according to that."

**What came from the 20 kVA set:**
- **§23:** the cascade's structure only. Every gain, limit and coil value
  was derived for this engine, so nothing there changes.
- **§24:** the DSM sheet's thresholds. The 25 kVA set's own figures are in
  its DSE4522 configuration (`refs/GP3.314.01.0.PR-DSE4522-config.pdf`,
  20 kW rating). Compared:

| | 20 kVA sheet | 25 kVA set's DSE | Now |
|---|---|---|---|
| Battery high | 14.8 V, 5 s | 15.0 V, back 14.5 V, 10 s | **the 25 kVA's**, with the return |
| Battery low | 11.9 V running, 5 s | 9.5 V, back 10.0 V, 10 s | **the 25 kVA's**, running only |
| Underspeed | 1300 rpm stop | 1310 rpm stop; 45 Hz pre-alarm | 190/18 at 1350 rpm (= 45 Hz) already matched |
| Overspeed | 1650 rpm | 1710 rpm; 55/56 Hz | 1650 rpm trip (55 Hz), already under both |
| Speed high warning | 1590 rpm | none | 190/16 at 1590 kept: no 25 kVA figure, harmless |
| Low oil | 200 kPa, the DSE's | 99 kPa, the DSE's | the DSE's job, unchanged. 190/8's "oil above 200 kPa = turning" stays conservative |
| Coolant | 100 °C warn, 104 °C stop | **150 °C / 200 °C**: never acts | **the ECU protects**, see below |
| ECU lamps | | Protect → shutdown; red, amber → warning | as before |

**Coolant is the one that matters.** On this set the DSE's coolant alarms
never act, so the engine relies on the ECU's Protect lamp. The firmware had
no coolant protection. The §24 note "the DSE keeps coolant" was true of the
20 kVA set, not this one. The owner chose:
- **110/16 above 100 °C** (amber), back below 98 °C;
- **110/0 above 104 °C** (red + Protect, so the DSE shuts down), back below 102 °C;
- 2 s each, and only from a good sensor.

These are KOEL's limits from the 20 kVA sheet, kept until the 25 kVA's own
are known. §32's Bosch table makes the hot end accurate to 0.1 °C. **§32
was corrected:** it had called 100/104 °C "the DSE's".

**Pin 43, coolant level** (Bosch `I_S_CLS`; the owner: closed = level OK).
The input was built but never read.
- ABI 6 adds `clt_low`.
- An open switch for 5 s raises 111/18 (amber).
- EFL/P1 now carries SPN 111 (100 % or 0 %), which the 25 kVA DSE is set
  to read from the ECU. Its level alarm is configured with action "None".

**Tests:**
- battery levels with their returns (`test_diag_cond`, `test_diag_battery_low`);
- coolant warn, stop and returns, and the level switch (`test_diag_coolant`).
  The red + Protect lamp is checked in the multi-frame DM1, which the test
  rig now reads.
- Scenario 18 loses charging at 9.3 V instead of 11.0 V.


## 36. The metering valve's and the EGR actuator's wiring, from Bosch's drawing (23 November)

The owner sent two crops of Bosch's terminal diagram. Each was read again on
the drawing itself, rendered at 6×.

**Metering valve (0 928 400 820):**
- its pin 1 goes to ECU 88 and its pin 2 to the main-relay line, as a
  twisted pair;
- it is a proportional solenoid with no diode inside, so D501, the board's
  freewheel diode, is required. It is there.

No change, beyond the pinout reference, the BOM note and bring-up step 4b.

**EGR actuator (Padmini):**
- pins 1 and 2 (the motor) go to 59 and 81, twisted;
- pin 3 goes to 15 (5 V), **pin 5, the wiper of a potentiometer, to 37**,
  and pin 4 to 36 (ground, via V4).

That answers §34's open question: the position sensor is a bare
potentiometer. On the INA592 its wiper saw 18k to ground, ±20 % absolute.
For a 5 kΩ track that is up to 4 % of full scale at mid travel, with a
±1.3 % spread from board to board that no calibration could take out.

**Pin 37 now gets the NTC pins' light divider, 100k/160k, with no
pull-up:**
- under 0.3 % of full scale for a 5 kΩ track (`check_ntc_frontend`);
- an open wiper reads 0 V, which is FMI 4.

U603 and its tail go (INA592 ×3 → ×2). R635, R636, R637, C619 and D612 are
placed last, so nothing renumbers. The prototype took migration `egr_pot`.
The chip layer reads pin 37 at 16/26. The netlist gate now fails if pin 37
meets an INA592 or a pull-up.

**Still to calibrate on the bench:** the pot's voltage at the valve's two
stops. The firmware assumes 0.5–4.5 V for 0–100 %.

---

## 37. The main relay's own drawing: a resistor across the coil (23 November)

The owner sent the relay's symbol (4H.865.27.0.00, main and buzzer
relay): **contact 30–87 normally open, coil 85–86, a resistor in parallel
with the coil.** No diode.

What it means for pins 50 and 69:
- **Wiring is unchanged and polarity-free.** Bosch's drawing (86 to
  Term. 30, 85 to pin 50) fits it; with no diode inside, swapping 85/86
  would also work.
- **Turn-off is softer, not harder.** The resistor carries the coil's
  current at release, so the drain sees 14.4 V + I × R. Pin 50's
  SMAJ48CA caps the rest (§18 already said the TVS works with or without
  a suppressor in the relay). Simulated corners: 330 Ω peaks at 43.8 V
  and the TVS never conducts; 2.2 kΩ peaks at 53.7 V in the TVS.
- **The driver carries a little more.** Coil plus resistor: 133 mA
  at 14.4 V with a 160 Ω coil and 330 Ω resistor. PMV280ENEA is rated
  1 A. That is 8 mW in the FET.
- **No sneak path.** Relay off, the TVS blocks; the resistor doesn't feed
  the board.

`main_relay.cir` part D and `check_main_relay` now check both corners.
No change to either board.

---


## 38. The injector's own drawing (23 November)

The owner's crop of Bosch's drawing shows each injector as **a bare
solenoid on two pins, no diode, with its two wires twisted.** That is
what the injector stage assumes:
- the stage takes the coil's turn-off energy itself: a diode from each
  low side returns it to the 100 V boost reservoir (`injector_turnoff.cir`).
  A diode inside the injector would have freewheeled it slowly and
  delayed the closing;
- the coil has no polarity, so which injector pin takes the high side
  changes nothing electrically. The ECU side is fixed by Bosch: high
  sides 03 (cyl 1 + 3) and 05 (cyl 2), low sides 73, 07, 29.

No change to either board. **Still needed: the coil's resistance** (a
meter across the two pins, injector disconnected), which sets the hold
current the stage is checked against.

**The owner's estimate, 23 Nov: 0.2–2 Ω, not sure.** The design uses
0.5 Ω (0.37–0.69 Ω over temperature). What the range means:
- **The low end is harmless.** A lower resistance reaches the 18 A peak
  sooner; the hold chops faster. Nothing is sized against it.
- **The high end is not.** The 10 A hold comes from the battery through
  the blocking diode (~0.9 V) and about 0.15 Ω of path. The highest coil
  that still holds 10 A is **0.79 Ω at 13.5 V and 0.68 Ω at 12 V**
  (rated at 20 °C, the owner's reference; +41 % at 125 °C). A 2 Ω coil,
  hot (2.83 Ω), carries at most 3.7 A from 12 V.
- **But a 1–2 Ω coil would also not be an 18 A / 10 A injector.** More
  turns need less current; the peak and hold figures would change with
  it. Bosch's CRI solenoid injectors are usually a few tenths of an ohm,
  which is inside the design.

So the reading decides it. **How to measure 0.2–0.5 Ω with a multimeter:**
touch the leads together and note the reading (lead resistance, often
0.1–0.3 Ω), then measure the injector, disconnected, and subtract. Better:
a clamp-on current probe on one injector wire with the old ECU running
gives the peak and hold currents directly, which is what the firmware
(`board.h` `INJ_PEAK_A`, `INJ_HOLD_*`) actually needs.

`check_injector_boost` now checks the highest coil the hold tolerates.

**The owner's rating, 23 Nov: 0.2–2.0 Ω at 20 °C.** A band that wide (10:1) is a
tester's pass/fail range for solenoid injectors in general: an open or a
shorted coil fails it. It is not this coil's value, so the numbers above
stand. What changed so the bench finds out at once, whatever the coil:
- **the peak** (from 100 V) is set by the inductance, not the resistance:
  18 A in 37–50 µs from 0.2 to 2.8 Ω (2.0 Ω hot) at 200 µH. Inside the
  60 µs timeout up to about 1.4 Ω even with the inductance 20 % high and
  the boost sagged to 85 V;
- **the hold** is now watched: an injection that ends with the battery
  high side on for 200 µs (`INJ_HOLD_SHORT_US`) without reaching 11 A is
  counted, `n_hold_short`, in `inj_hw_stats()`. A normal hold climbs from
  9 to 11 A in about 30 µs. `test_inj.c` case 12: 0.2 Ω holds 9–11 A,
  2.83 Ω (2.0 Ω hot) reaches the peak and is counted;
- bring-up step 4 now measures the coil first and checks the hold band.

If the coil turns out above about 0.7 Ω, it is a different injector
family from the CRI-2 figures assumed: its peak and hold currents (in
`board.h`) come from a clamp-probe recording on the old ECU, not from
here.

---

## 39. The cam decoder learns the cam wheel (23 November)

The cam wheel's segment count is still unknown (§29). The decoder
expected one cam edge per cycle. A "segment" wheel with several
segments (one per cylinder plus a marker is common) would have put a
cam edge in every revolution: the decoder would reset its revolution
count at every gap and never hold a phase. The owner asked for what is
best for the ECU, so the decoder no longer assumes a wheel.

**How it works** (`crank.c`, `crank.h`):
- each crank revolution's cam edges become a signature: how many, and
  the crank tooth of the first and of the last;
- two whole revolutions with different signatures teach it the wheel.
  The **marker** revolution has more cam edges; with equal counts, the
  earlier first edge, then the earlier last edge (2 teeth tolerance).
  The revolution after the marker is rev 0;
- on the one-segment wheel that is exactly the old rule, so
  `CRANK_TDC1_DEG` (90°) is unchanged for it;
- every revolution is then checked against the learned pair. A miss
  drops the phase. A wheel not yet confirmed by a clean cycle is
  forgotten at its first miss (it may have been learned from noise); a
  confirmed one rides out one stray edge and is forgotten after two
  misses with no clean cycle between. A missed revolution is never
  learned from;
- a wheel whose two revolutions look alike never phases. Not injecting
  is safer than injecting 360° out.

**The cost:** one more crank revolution before the first injection when
the cam edge falls in the first whole revolution (0.2–0.3 s at 200–300 rpm
cranking). The decoder must see two whole revolutions.

In the engine scenarios RUN came at 2.29 s instead of 1.75 s, and
scenarios 10 and 17 failed: their fixed 6–8 s "steady" window now held
the tail of the start's rail transient (7.4 % at 6.0 s). The window is
now anchored to RUN (`Sim.steady()`: RUN + 4.25 s to RUN + 6.25 s, which
is the old 6–8 s with the old decoder) and the load step's window to the
load step. Same limit (5 %); worst now 2.4 % (old decoder in the same
window: 2.3 %).

**Rejected: assume one segment until shown otherwise.** It gives back the
old start time, but on a multi-segment wheel it injects one revolution
360° out at every start before the miss corrects it.

**Tests:** the existing crank tests get the extra revolution. New:
3 + 1 segments (phased at edge 174, the same angle for four cycles), 2 + 2
segments told apart by the last edge, a wheel with alike revolutions
(never phases), and a stray edge while learning (at most one wrong gap,
then correct).

**Bring-up:** on a wheel other than one segment, `CRANK_TDC1_DEG` is set
against this rule: check cylinder 1's firing TDC with the engine turning
(timing light on the flywheel mark, or the old ECU's recording) before
the first start. If it is out by 360°, add 360.

---

## 40. The protection runs on model-generated code (24 November)

The owner: "our ECU runs with the Simulink model generated code, so please
be sure". The flashed image is `app_model`: the code generated from the
component models, plus the hand-written core that calls them. Until now
the diagnosis and protection conditions (`diag.c`: coolant 100 / 104 °C,
battery 15.0 / 9.5 V, coolant level, EGR, metering valve, rail, speed,
oil) were hand-written C in both builds, and the top model `ecu25kva.slx`
did not show them at all.

**Now:**
- **`ecu_diag`**, a new component model (the 21st), holds the 14
  conditions. Every threshold is `diag.h`'s, read by `ecu_params`. With
  `ECU_MODEL`, `diag_cond` is its generated code (`model_glue.c`); the C
  body in `diag.c` stays as the reference build.
- **Proven equal** by the back-to-back test: millions of ticks, a third
  of the inputs exactly on a threshold or one float step either side, and
  NaN now and then. 0 mismatches on all 14; every condition fired at least
  4,824 times. The test was itself checked: changing the 104 °C
  comparison from `>` to `>=` in a copy of `diag.c` gives 3,413
  mismatches and FAIL.
- **The top model** now carries the chain the firmware runs: `ecu_diag`
  into 14 `ecu_deb` instances on `diag.c`'s own debounce and healing
  times (read from its table), the active states fed back one tick later
  for the return levels. Fault 13 (110/0) is the Protect lamp; a "DSE"
  block stands in for the panel and drops the ignition on it. The battery
  voltage, the coolant temperature (through Bosch's NTC table) and the
  coolant level switch are profiles, flat by default; the plant's
  metering coil now runs from the battery profile.
- **Simulate** runs twice, 29 checks. The first run is unchanged and adds
  "no diagnosis in a normal start, load and stop". The second drives the
  protection: battery 9.2 V from 4 s gives 168/18 at 14.0 s; the level
  switch open at 5 s gives 111/18 at 9.999 s; the coolant ramp gives
  110/16 2 s past 100 °C (15.29 s) and 110/0 2 s past 104 °C (16.43 s),
  the engine running through the amber ones; Protect lights with 110/0
  and the engine is in SHUTDOWN 1 ms later.

**Still hand-written C in the flashed image** (said plainly, since the
owner relies on the model): the cam/crank decoder and per-tooth injection
timing, the injector stage (`firmware/stm32/inj_logic.c`), the metering
valve's coil learning and fallback (`actuate.c`, §34), the fault memory,
DM1 transport and which faults light Protect (`ecu.c` `lamps()`), UDS and
the bootloader. Each is covered by the unit tests and engine scenarios on
the model build. Moving any of them into a model is the same recipe as
`ecu_diag`.

---

## 41. More of the flashed code from the models (24 November)

Continuing §40 at the owner's word ("go ahead with all of them"). Five more
component models, 26 in all. Each keeps the hand-written body as the
reference build and is proven against it by the back-to-back test, and
each test was itself shown to fail on a deliberately broken copy.

| Model | Replaces | Back-to-back | Broken copy caught |
|---|---|---|---|
| `ecu_musup` | the metering valve's supervision: trust, coil learning, fallback (§34), lifted out of `ecu.c` into `mu_sup_step` | 0 mismatches; 683k distrusted, 2.0M learning, 968k fallback ticks | distrust limit `<` to `<=`: 2.7M |
| `ecu_muclose` | the closed-valve duty on the learned coil (start-up and trip) | 0, thresholds and NaN included | — |
| `ecu_lamps` | which faults light Protect (`fault_lamps`, was `lamps()` in `ecu.c`) | 0 over random fault tables with the near misses | 110/0 removed from Protect: 121k |
| `ecu_crank` | the crank decoder and cam-wheel learning (§39): tooth, cam and timeout events | 0 over a hostile wheel: 30-2500 rpm, five cam wheels, noise, missing teeth, stalls, the clock wrapping; 746k phased, 2.4M faulted events | cam tolerance `<=` to `<`: 9.0k; glitch filter `<` to `<=`: 85k |
| `ecu_crankrd` | what is read from it: rpm, angle, next angle, us per degree | compared after every event, with the above | — |

The models are pure: state comes in and goes out (the learned coil and the
distrust count; the crank state packed as 8 + 33 values), so `mu_sup_t`
and `crank_t` are the same structs in both builds. The C's unsigned
wraparound, truncating division and uint8 roll-over are written out in
the crank model; a first version used 64-bit arithmetic, which Embedded
Coder emulates on this target with "multiword" helpers, and was rewritten
in 32 bits for the tooth interrupt. The lamp bits are read from `j1939.h`
(hexadecimal) and the crank fault codes from `crank.h`'s enum, both
checked by `ecu_params`.

**Cost, measured on the Cortex-M4 code (`-Os`, the build's flags):** the
crank path is now the glue (68 instructions) and the generated step (390)
against the hand-written 239: a few microseconds per tooth, under 1 % of
the 667 us tooth period at 1500 rpm, about 0.03 deg of injection timing.

**Not moved: the injector stage** (`firmware/stm32/inj_logic.c`). Its
crossing handler runs in the ADC-watchdog interrupt that ends the 18 A
peak while the current rises about 0.5 A/us. The hand-written handler is
50 instructions; a model call with the state packed and unpacked would
add roughly 150-250, 1-1.5 us at 170 MHz: 0.5-0.75 A more overshoot on
every injection. The coil-model test (`test_inj.c`) reacts instantly, so
it could not show that. A timing-critical safety stage is not worth
degrading for a source format; it stays C, tested against the coil model.

**Also staying C, by kind:** the fault memory and event log, the DM1/DM2
transport, UDS, ISO-TP, the bootloader and flash storage. They move
bytes, not control; the unit tests and the bootloader tests cover them.

---

## 42. The models checked for errors, and the simulation completed (24 November)

The owner: "I think there are many bugs in the Simulink models", then "I am
getting errors". Two passes.

**Searched for errors.** Every model compiled with Simulink's strict
diagnostics on (unconnected ports and lines, integer overflow and
saturation, array bounds, signal range, algebraic loops, precision); both
closed-loop runs with the run-time checks on (`model/test/sweep_models.m`,
`sweep_sim_diags.m`). Result: no logic or arithmetic fault. All 26 models'
C regenerated from scratch is identical to the committed code, apart from
the date stamps. What a user does see, and is now fixed:

- **Yellow warnings on every Simulate**: "parameter precision loss" for
  constants such as 0.04, held as the nearest single-precision float.
  Single precision is the design and the C holds the same floats, so the
  notice is off in every model's settings (`lib/mb.m`).
- **"Undefined function" from the buttons** when `ecu25kva.slx` is opened
  outside `model/` (a double-click in Explorer): the top model now puts
  its folders on the path as it loads. Tested from another folder.
- **One intermittent FAIL of the Simulink step in `verify.sh`**: MATLAB
  started while another session was still closing. The step now retries
  once, only if MATLAB stopped before any check ran.

**Completed what the simulation and the J1939 model left out.**
- **EFL/P1 byte 8 (coolant level, SPN 111) and IC1 (charge-air
  temperature, SPN 105)** were filled in by hand-written C in both builds.
  Both are now in `ecu_j1939` (five PGNs, three more inputs);
  `j1939_eflp1` takes the coolant level, and `ecu.c` no longer patches
  byte 8. b2b: 0 mismatched frames; the level byte inverted in a copy
  fails every frame.
- **The top model now runs** `ecu_musup` ahead of the current loop (the
  coil learned, or the fallback), `ecu_sensaux` on a pin-79 voltage from
  the plant (charge air 30 °C + 0.6 °C/kW), and `ecu_lamps` on the active
  fault table: Protect, and so the DSE's shutdown, is now decided by the
  lamps model, as on the board. The plant's metering coil is a scenario
  input (3.75 ohm; 4.5 ohm in run 2).
- **Simulate: 36 checks.** New: no lamp in a normal run; the coil stays at
  3.75 ohm on a 3.75 ohm plant, and **learns a 4.5 ohm coil from the
  nominal 3.75 by 13 s** (a check that would pass without learning would
  prove nothing); IC1 carries 42 °C at 20 kW; EFL/P1 byte 8 reads 250 with
  the level switch closed and 0 with it open; amber, without Protect,
  after the level fault.

**Still outside the simulation, by nature:** the crank decoder. The top
model steps every 1 ms and a tooth comes every 0.67 ms at 1500 rpm; it is
proven by b2b, the unit tests and the 19 engine scenarios, which do
generate teeth.

---

## 43. Gaps closed without the engine (26 November)

The owner: "Is there any gaps still in our ecu design please fix it".
What could be closed without the engine's data:

- **The EGR target lookup is generated** (`ecu_egrtgt`, the 27th model).
  It was the last control table still hand-written in the flashed build.
  The table stays in `actuate.c` (zeros until the emissions calibration)
  and `ecu_params` reads it into the model. b2b: 0 difference over a
  million fuel values. The top model now feeds it the governor's fuel
  while running, as `ecu.c` does.
- **Simulate: 44 checks in four runs** (was 36 in two). The top model's
  stand-ins for what it cannot generate (`i_valid`, `crank_fault`) and the
  100 V boost rail (now a profile) are driven by two new runs:
  - run 3: the metering current reading lost from the start: the set
    still holds 1500 rpm and its rail on the feedforward, nothing is
    learned from a reading that is not there, and no metering diagnosis
    is raised; the boost rail at 110 V from 10 s: SHUTDOWN 20 ms later
    (`ecu_boostg`), the boost stopped;
  - run 4: the crank signal lost while running: SHUTDOWN within 2 ms of
    RUN, no fuel after it.
- **13.5 V marked as an assumption** (owner: "I have mentioned you 12v
  battery"). It is the usual charging voltage of a 12 V battery with the
  set's alternator (owner's photo, 9 Oct) charging it; the ECU uses the
  measured battery. Stated in Work Step 1 and the top model's notes; the
  running reading replaces it.
- **Documents corrected** (25 Nov): the metering coil (3.75 ohm nominal,
  not 10 ohm), the crank decoder (generated), the CAN messages (IC1, the
  coolant level byte), the starter (the DSE's, not the ECU's).

**Still open, and why they cannot be closed here:**
- The independent overspeed trip: needs the trip module and the main
  relay's coil feed from the machine, and the owner's choice.
- A smoke limit (fuel against boost pressure): needs the engine's own
  limit; designing one without data would only guess it.
- Calibration (gains, diagnosis thresholds, plant constants), the
  metering valve's closing current and inductance, the injector coil
  reading, the TDC check, the EGR pot at its stops, terminal 87 current,
  the J1939 trace: all need the engine or the owner.
- The S32K148 port: needs the evaluation board and a debugger.
- Still hand-written C, by design (§41): the fault table and memory,
  DM1/DM2 sending, the transport, UDS, the bootloader, the injector
  current shape.
- The Rust simulator: left alone until asked.

---

## 44. Boost-assisted injector hold (3 December)

> **Corrected in §48.** The energy budget below is wrong: with the peak
> and the converter's 17.6 mA standing load counted, the rail dips to
> about 74 V, and a whole budget every injection needs about 55 mA from
> a converter designed for 50 mA. Injections were lost. Each injection's
> budget now follows the rail at its start.

The owner asked for improvements, then: "can we fix any one of them".
Chosen: the injector hold for a resistive coil. It is the risk §38 left
counted but not handled, and it needs no hardware.

**The problem (§38).** The hold (9-11 A) came from the battery high side
alone. 13.5 V pushes 10 A only through about 0.8 Ω of coil and wiring.
The injector is rated 0.2-2.0 Ω at 20 °C. A coil above about 1 Ω never
reached the band: the stage counted it (`n_hold_short`) and held at
whatever current the battery could make.

**The fix (`firmware/stm32/inj_logic.c`).**
- **Switching to assist.** If the battery has been on for
  `INJ_HOLD_SHORT_US` (200 µs) without reaching 11 A, that bank switches
  to assisted hold, for the rest of the injection and every later one
  until reset:
  - the battery switch stays on;
  - the 100 V boost switch tops the current up from 9 to 11 A in short
    pulses.
- **Why it is safe to switch both on.** The battery switch's series
  blocking diode (`hw/gen_sheet_injector.py`) makes the two a diode-OR:
  with the boost on, the battery's diode is reverse-biased. No rail feeds
  the other.
- **Energy budget.** The boost converter refills about 5 W
  (`boost_converter.cir`, 50 mA at 100 V): 133 mJ per injection at 1500
  rpm, about 24 mJ of it for the peak. Boost-on in hold draws about
  1 mJ/µs. So the boost's total in one injection's hold is capped at
  `INJ_ASSIST_MAX_US` = 60 µs:
  - about 60 mJ;
  - the 41 µF rail sags to about 84 V;
  - it refills in about 13 ms of the 26.7 ms to the next injection.

  Past the cap the battery holds alone, and it is counted
  (`n_assist_capped`).
- **Safety.** One top-up pulse longer than `INJ_ASSIST_ON_MAX_US` (40 µs)
  means the current sense has stopped answering: the injection ends, as
  the peak timeout does (`n_assist_timeout`). Without it, a dead sense
  took the coil to 27.7 A in the test, over the 26 A trip.
- **Where it lives.** The chip layer, hand-written, as the whole injector
  stage is (§41: interrupt timing). The core and the models are
  unchanged, so b2b is not affected.

**Reach, from the coil model** (`test_inj.c`, 100 V and 13.5 V rails):

| Coil | ~450 µs (no load) | ~850 µs (20 kW) | 1.5 ms |
|---|---|---|---|
| up to 1.0 Ω | battery alone, as before | same | same |
| 1.2-1.6 Ω | held | held | held |
| 1.8-2.0 Ω | held | held (2.0 Ω: 59 of 60 µs) | capped |
| 2.2-2.8 Ω (a 2 Ω coil hot) | held | capped | capped |

Before: held up to about 0.8 Ω. Now: up to 2.0 Ω at 20 °C through a
20 kW pulse.

One detail: from about 1.0 to 1.25 Ω the battery alone settles a little
above 11 A (13.5 V / 1.2 Ω = 11.25 A), because in assisted hold the
battery stays on. That is bounded by the battery's own V/R, far under the
26 A trip.

**Proof.**
- `test_inj.c`: 16 cases (was 12). The new ones:
  - a 2.0 Ω coil found short once, then held in band on the next
    injection, inside the budget;
  - bank B finds its own;
  - a 2.83 Ω coil capped at exactly 60 µs, ending on time;
  - a sense that dies mid-hold ends within 40 µs.
- Each new safeguard was broken in a copy and caught:
  - the fallback off: 5 failures;
  - the budget off: 2 failures (239 µs of boost);
  - the pulse limit off: 2 failures (27.7 A).

**Still assumed.** The 50 mA refill is the boost model's figure, not a
measurement. On the bench, watch the boost rail while a resistive coil is
held (bring-up step 4): it must stay above 80 V. The real injector's
hold currents are still U5.

---

## 45. The DSE4522's ECU-related settings, audited (3 December)

The owner: "in the DSE4522 did you take the values related to ecu", then
"yes go ahead". This re-reads the set's own configuration
(`refs/GP3.314.01.0.PR-DSE4522-config.pdf`, recorded in
`refs/field-evidence-2026-09-18.md`) against the ECU.

**Already used:**
- the source address 234. **Wrong: corrected in §51.** 234 is the DSE's
  own address, the one it talks to the ECU from (DSE's manual); ours is
  now 0. (A note added here on 4 December called it settled the other
  way, from where the setting sits in the printout. DSE's own definition
  says otherwise.);
- oil, coolant and coolant level read from the ECU (EFL/P1, ET1);
- Protect → shutdown, and amber or red → warning;
- ECU Data Fail → shutdown (we send in every state);
- overspeed 1710 rpm and 56 Hz (ours 1650);
- underspeed 1310 rpm and 45 Hz (ours 1350);
- battery 15.0 / 9.5 V, 10 s (§35);
- coolant alarms 150 / 200 °C, so the ECU protects (§35);
- low oil 99 kPa, the DSE's.

**Added: the DSE's crank disconnect, in Simulate.**
- **Before.** The top model's starter came from a sequencer inside
  MODEL (simulation only), released at RUN (400 rpm).
- **Now.** A `DSE_crank` block plays the panel. It cranks from the
  ignition until the engine speed it reads **in our EEC1** reaches its
  crank-disconnect **600 rpm** (configuration page 15). It does not crank
  again until the ignition is cycled.
- **Left out.** Its other disconnect source, generator frequency 15 Hz
  (450 rpm), needs the alternator excited. Without it, 600 rpm is the
  later and harder case.
- **What it checks.** That our EEC1 speed is good enough for the panel
  to stop cranking: a frame every 20 ms, from the start.
- **Simulate: 47 checks.** New:
  - the DSE cranks from the ignition;
  - it disconnects within 25 ms of the engine passing 600 rpm, as EEC1
    reports it;
  - it does not crank again.

**Corrected: engine hours.** "Module to Record Engine Hours = Yes": the
DSE counts its own hours, so the hours the panel shows do not depend on
the ECU. Carrying the old ECU's hours over at installation (suggested 3
Dec) matters only for the ECU's own records, not the set's service
history.

**Not used yet, and why:**
1. **"Disable ECM Speed Control = No".** The DSE may send speed commands
   (TSC1). The ECU ignores them. The code sheet or a 55/77 recording will
   show whether it does.
2. **"Check Oil Pressure Prior to Starting = Yes".** The DSE reads our
   oil value before cranking. We send it with the engine stopped. With
   the oil sensor faulted we send "not available": what the DSE does
   then is unknown.
3. **Exhaust temperature trip, 650 °C.** There is no exhaust sensor on
   the pinout, so the DSE gets none. Probably harmless; unconfirmed.
4. **Pre-heat / post-heat at 50 °C (U14).** Most likely the DSE's.
5. **The engine profile `[Development] KOEL 4R4K6KSL90 CRS-878`.** It sets
   what the DSE decodes and sends; its contents are not in the printout.
6. **The DSE's crank time limits and attempts.** Not in the printout's
   pages read here. Simulate's DSE cranks for as long as needed.

---

## 46. The battery: measured, not assumed (4 December)

The owner, 26 Nov: "I have mentioned you 12v battery and where did you
get the reference of 13.5". §43 then called 13.5 V an assumption, "not
measured". **That was wrong.** The old ECU's own recording on the 25 kVA
set (`refs/field-evidence-2026-10-14.md` §1, 23 Sep 2026) had already
read **14.52-14.62 V running**; it was missed. Found while answering the
owner's question about the MD1CS162; the owner: "yes go ahead and update
it".

**Measured:**

| Condition | Voltage | Source |
|---|---|---|
| Running, alternator charging | **14.52-14.62 V** | The old ECU's XCP recording, 25 kVA set |
| Running | 13.8-14.1 V | November 2025 UDS traces (machine not confirmed) |
| Stopped | 12.04 V | The same traces |

**Changed:**
- **The simulation's battery** (`mdl_ecu25kva.m`) is now **12.0 V
  stopped, 14.5 V once running**, switching at 1.5-2 s (just after RUN at
  about 1.1 s). That switching time is assumed; it was not measured.
  Simulate's run 2 starts the same way, then drops to 9.2 V at 4 s as
  before.
- **Simulate's metering check** reads the battery the run used (now
  logged) instead of a fixed 13.5 V.
- **The text:** Work Step 1, the top model's notes, and the trace note.

**Kept at 13.5 V, on purpose:**
- **`MU_V_NOM`, the fallback when the battery reading is implausible.**
  It lies between cranking (about 10-12 V) and running (13.8-14.6 V).
  Below the running battery is the safe side for the normally open
  metering valve:
  - the duty comes out high, so more current flows;
  - the valve closes further, so less fuel.

  The comment in `actuate.h` now says so. The value is unchanged, so the
  generated code is unchanged.
- **The circuit simulations' nominal battery, and the injector stage's
  coil model.** The injector hold is harder at a lower voltage.
- **The Python SIL** (`engine.py`, 13.5 V). The ECU measures the battery;
  the scenarios do not depend on its exact value.

**Worth knowing:** the battery-high warning (168/16, the DSE's own 15.0 V
setting, §35) sits **0.4 V** above the measured 14.6 V. That is fine for
a healthy charging system. A regulator that runs higher, as some do in
the cold, would bring it closer.

---

## 47. J1939 diagnostics, checked against J1939-73: five fixes (4 December)

The owner supplied SAE J1939-73, "Application Layer – Diagnostics", July
2013 edition, unsure whether it was genuine. It is: SAE lists that
edition; 56 of its 57 message numbers agree with their own PF/PS fields
(Table 4 prints DM3 as 62228, a typo for 65228); and our encoder already
reproduced its worked examples byte for byte. The copy is licensed to a
person at another company, so it stays out of git; the notes are in
`refs/j1939-73-notes.md`.

The owner then asked to "use the 2024" edition (Revised December 2024,
the current one). SAE sells it; it is not available here, and SAE's free
pages do not list what changed. **Fixes 1-3 were confirmed current**
against AUTOSAR's free J1939 specifications, release R24-11 (27 Nov
2024): the diagnostics manager (DM1 "periodically and on change"; NACK
for an unsupported request; ACK after a DM3 clear; DM2 under the current
lamps) and the request manager (the acknowledgement goes to the global
address and names the requester). **Fixes 4-5 rest on the 2013 text
alone** until the 2024 edition is bought. The owner: "go ahead", then
"and fix 4,5 also".

| # | J1939-73 says | Before | Now |
|---|---|---|---|
| 1 | A request addressed to us is always answered: the data, or a NACK for a PG we lack (§5.2.3). A DM3 clear asked of us is acknowledged (§5.7.3). A request to all is never acknowledged | Answered DM2, DM4 and hours; silent otherwise; no acknowledgement after DM3 | Also answers DM1, EEC1, ET1, EFL/P1 and IC1. Anything else asked of 234 gets a NACK; DM3 asked of 234 gets an ACK |
| 2 | DM1 every second **and on a change**; at most one change message per DTC per second (§5.7.1) | Every second only | Also on a change, at most once a second per fault. A shutdown's Protect lamp now reaches the DSE at once instead of up to 1 s later |
| 3 | DM2's lamps are those lit now (§5.7.2) | Always "all off" | The lamps lit now |
| 4 | The occurrence count is 2 on the second occurrence, and a key-off and key-on alone never raise it (§5.7.1.12) | DM1 always 1; the stored count rose at every power-up while a fault persisted | DM1 reports the stored count (127, "not available", if the memory had no room). The stored count rises only when a fault comes back after being seen healthy |
| 5 | A failed sensor's value is sent as the "error indicator" (Appendix A, FMI 3-6) | 0xFF, "not available" | 0xFE, "error": ET1 (coolant), EFL/P1 (oil pressure), IC1 (charge air). The J1939 model changed and was regenerated |

**The acknowledgement** is PGN 59392 to all (address 255): byte 1 the
control (0 ACK, 1 NACK), byte 2 the group function and bytes 3-4
reserved (all 0xFF), byte 5 the requester's address, bytes 6-8 the PGN
asked for. This is J1939-21's layout as AUTOSAR's request manager and an
open-source J1939 stack give it; check it against J1939-21 when bought.

**How fix 4 decides "seen healthy".** A fault still active when an
ignition cycle ends is **carried**: a new bit in the stored status (bit 7;
the state field narrows to bits 4-6, which holds all five states, so the
image layout is unchanged). Seen again before it is seen healthy, it is
the same occurrence. "Seen healthy" means:
- a whole ignition cycle in which the engine ran (reached RUN) without the
  fault coming back. A cycle in which the engine never ran keeps the mark;
- for the shutdown faults (190/0 overspeed, 636/2 crank position, 520192/0
  boost rail), reaching RUN: no shutdown monitor has tripped.

"The monitor reports no fault" is **not** used. A debounce that has not
decided yet reports no fault, and so does a diagnosis whose conditions
are not met. A first version used it, and two of the new tests failed on
exactly that (a sensor open across a key cycle, and one open at a power
loss).

**The limit:** a fault that clears and comes back within the next cycle,
with no run in between to show it healthy, keeps its old count. Counts
can fall one short; they never inflate.

**Found on the way:** DM1's buffer held 8 faults, but the fault table
holds 16 (`FAULTS_MAX`). With more than 8 active at once it would have
written past its buffer. It is now sized to the table, and a test sends a
full table.

**Proof:**
- 12 new unit tests, and 4 existing ones updated to the new behaviour.
  Before the code, 20 checks failed, each for the expected reason; after
  it, none, on both builds (hand-written and model-generated). Two
  exceptions, plainly: the overspeed-twice test passed from the start
  (it guards that a repeated trip still counts once fix 4 is in), and the
  fault-memory and full-DM1 tests were written after the code; the
  breakages below are what show they can fail.
- 15 deliberate breakages in a copy, one per safeguard, each caught.
- The J1939 model regenerated: the back-to-back check finds its frames
  identical to the hand-written C, failed-sensor cases included.

**Not changed:** the source address (234), the address claim and our own
J1939 identity (NAME) remain open (`refs/field-evidence-2026-12-02.md`).
Until the address claim is built, a request for it (PGN 60928) asked of
234 gets a NACK.

---

## 48. The boost-assist budget follows the rail (4 December)

The owner said "yes" to fixing the boost-assist sizing test-first, with a
limit from the measured rail, then "continue our work". This corrects §44.

**What §44 got wrong.** It weighed the boost's energy against the
converter's average output and counted only the assist: "sags to about
84 V, refills in about 13 ms". Simulated against the real reservoir it is
worse, for three reasons:
- **The peak was left out.** The peak and a whole 60 µs budget take the
  41 µF rail from 99.7 V to about **74 V**.
- **The sag slows the top-ups.** A 2.0 Ω coil uses its whole 60 µs even
  in a 20 kW pulse; §44's table said 59 of 60 µs on an ideal 100 V rail.
- **The standing load was missed.** 17.6 mA of the converter's 50 mA
  design output stands on the rail: the bleed, the gate rail, the
  controller's own supply, the zener bias and the monitor
  (`bom_requirements.md` BOOST-SLOPE). About 32 mA is left for the
  reservoir.

So refilling a whole budget by the next injection (26.7 ms at 1500 rpm)
needs about **55 mA** from the converter. At its 50 mA design figure,
each injection starts on a slightly lower rail until peaks time out:
**5 of 30 injections lost** on a 2.0 Ω coil at 20 kW (6 of 30 at
1.5 ms). Not a thin margin: a shortfall, in the design's own numbers.

**The fix** (`firmware/stm32/inj_logic.c`, `inj_hw.c`). Each injection's
boost budget follows the boost rail at its start:
- at or above **95 V** (`INJ_ASSIST_FULL_V`), the whole 60 µs; at or
  below **90 V** (`INJ_ASSIST_NONE_V`), none: the battery holds alone. In
  proportion between;
- the reading is BOOST_MON from ADC2's continuous scan, passed on every
  1 ms tick (`inj_hw_sync` → `inj_set_rail`). Before an injection the
  rail has been refilling for about 25 ms, so the monitor's 0.24 ms
  filter and the tick lag it by under 1 V;
- **why at the start, not during the hold:** the whole budget is spent
  within about 0.8 ms of the start, about as long as the filter and the
  tick take to see it. A limit inside the hold would act on a reading
  that lags the rail. And what the limit protects is the *next* peak;
- **why 95 V:** under the lowest full-rail reading a healthy board can
  give (setpoint 99.7 V − 2 % = 97.7 V, read 2 % low = 95.7 V). A
  converter that keeps up always gives the whole budget;
- **why in proportion, not on/off:** in the same model, an on/off gate at
  95 V lost 1 of 30 at 40 mA and 5–6 at 37 mA, and helped fewer holds (9
  of 30 at 40 mA, against 23). In proportion lost none down to 37 mA;
- a new counter, `inj_hw_stats()->rail_low`: injections that started on
  a low rail and had their budget cut.

**Result** (`test_inj.c`'s reservoir, a 2.0 Ω coil, 30 injections, the
cylinders in turn at 1500 rpm, 850 µs and 1.5 ms pulses):

| Converter output | Before | Now |
|---|---|---|
| 55 mA or more | none lost | none lost; the whole budget every time |
| 50 mA (the design figure) | 5–6 lost | none lost; 19–23 of 30 started on a low rail |
| 37–45 mA | 10–18 lost | none lost |
| 35 mA | 19–20 lost | 2–3 lost: the converter cannot keep up with the peaks alone |

The cost moves from the injection to the hold. With the design converter,
a 2.0 Ω coil gets about 70 % of its budget on average, so more of its
hold sits below the 9 A band. Whether the needle stays open there is the
injector's hold current, still open (U5).

**Not fixed: a hot high-resistance coil.** 2.0 Ω at 20 °C is 2.83 Ω at
125 °C. Its peak needs about 94 V at the start to reach 18 A inside the
60 µs peak timeout. With the design converter, one injection's whole
budget leaves the rail at 94.0 V at the next start: **every other
injection is lost (15 of 30), with or without this limit**, which acts
one injection too late for it. From 60 mA up, none are lost. Two things
would settle it:
- the converter measured: running from 14.5 V, the TPS40210 at its
  1.94 A minimum current limit could deliver several times 50 mA, if its
  control loop asks for it. 50 mA is its design point at the 6 V
  cranking corner;
- the coil measured: §38 reads 0.2–2.0 Ω as a tester's pass band. Bosch
  CRI coils are a few tenths of an ohm, where the hold never needs the
  boost, and a 2 Ω injector would not be an 18 A / 10 A one.

**Proof.**
- `test_inj.c` gained a reservoir model for the new cases (the old ones
  keep the ideal 100 V): 41 µF; the converter's output while under its
  setpoint; the 17.6 mA standing load, each part at its own voltage; the
  coil's draw and its turn-off return; BOOST_MON's 24.3 kΩ / 10 nF; the
  1 ms reading. 19 cases (was 16):
  - **17:** the design converter, 2.0 Ω, 20 kW pulses. It failed first
    (5 of 30 lost); now none are lost and the boost still helps every
    hold;
  - **18:** a converter that keeps up, on a board at the bottom of both
    tolerances: the whole budget every time. It passed before too; it
    guards against a limit set too high;
  - **19:** the mapping. Halfway gives half; the bottom gives no boost
    in the hold at all; a monitor that reads 0 V (an open divider) gives
    none either.
- 8 deliberate breakages, one at a time in a copy, each caught: the limit
  off, no clamp at either end, a zero budget still switching the boost
  on, the counter not counting, the band 4 V too high, the band 10 V too
  low, the timer ignoring a cut budget. The first run missed one (no
  clamp at the bottom: no test read below 90 V); the 0 V check was added
  for it.
- The figures above come from sweeping that same model (with this change,
  and with it undone), not from a hand calculation; §44's error was a
  hand calculation.

**Corrected:** `board.h`'s comment, §44 (a note points here) and bring-up
step 4. Its "the rail must stay above 80 V between injections" fails a
correct board, which dips to about 74 V. The checks now: the rail back at
its setpoint before the next injection, `rail_low` staying 0, and the
converter's own current measured.

---

## 49. The battery-only hold is watched for over-current (4 December)

Found while reviewing §48's change: a gap in my own §44 work.

**The gap.** §44 added a phase in which the battery holds alone once the
boost budget is spent (`PH_ASSIST_SPENT`). The logic told the chip layer
to watch for nothing there, and the chip layer then stops ADC1 (`inj_hw.c`
`apply`). That also stopped the over-current watchdog (AWD2, 26 A) for
the rest of the hold. A short in that phase (a chafed harness, a failed
injector) would have run to the injection's end, up to 5 ms, limited only
by the wiring. §48 makes the phase more common: whenever the rail is low,
it starts with the hold.

**Why the tests missed it.** `test_inj.c`'s ADC checked over-current on
every sample, whatever the logic was watching. The chip does not: ADC1
runs only while something is watched.

**The fix.** A fourth watch, `W_OVER`: no crossing to wait for, over-current
only. The battery-only hold uses it, after a spent budget and after a zero
one. The chip layer needed no new code: its AWD1 window for `W_OVER` is
[0, 4095], which every sample is inside, so AWD1 never fires and AWD2
stays armed.

**Proof.**
- `test_inj.c`'s ADC now runs only while the logic watches something, as
  on the chip. The 19 earlier cases all still pass with it.
- Case 20: a short (50 mΩ, 2 µH of harness) in the battery-only hold,
  reached both ways. Before the fix it was never cut: the model's current
  rose to 270 A until the injection ended. Now it is cut 3 µs after the
  short, at 26.7–27.6 A.
- Each route put back to "watch nothing", one at a time: both caught.
  With §48's eight breakages, 10 of 10.

---

## 50. The start-up check made fast (7 December)

The owner said "yes" to fixing the slow start-up (4 December), then
"continue our work".

**The problem.** At reset the bootloader checks the whole application
before running it (§16): a CRC-32 over about 51 KB, on the 16 MHz reset
clock. The CRC (`firmware/core/nvm.c`) went bit by bit: seven Cortex-M4
instructions per bit at the build's `-Os`, about 80 cycles a byte. That
is **about 0.25 s** before the application runs (I had estimated 0.2 s).
The DSE's pre-heat is 0 s, so it may crank straight away: about one
cranking revolution with the ECU not yet running.

**The fix.** The same CRC, a byte at a time from a 256-entry table in
flash (1 KiB): seven instructions per byte, about 11 cycles. **About
40 ms**, with the bootloader's 256-byte reads. The application's own uses
(the fault memory, the end-of-line record) get faster too. Not taken:
- the full 170 MHz clock first. The application is entered with the chip
  as reset left it (§16), and undoing the clock costs more than a table;
- the chip's CRC unit. Faster still, but chip-specific, for a few
  milliseconds.

**Room.** The bootloader is now 23.9 KB of its 32 KiB: the table added
1 KB, and 8.8 KB stay free before `boot_info`. (A first reading of its
HEX file said the bootloader was full. That file is padded up to
`boot_info`, which is pinned at the end.)

**Proof.**
- A new test, `test_crc32_matches_bitwise`, holds the CRC to the
  bit-by-bit loop: every byte value from four running states (so every
  table entry), a 64 KB buffer, and that buffer split at nine points, as
  the bootloader carries the CRC across its reads. It passed on the old
  code first, as the safety net for a rewrite must.
- Six breakages, one at a time in a copy, each caught: a wrong first or
  last table entry, no inversion on the way in, a 7-bit index, a shift of
  7, one byte short. A wrong table entry was caught only by the new test:
  the old check value alone would have passed it.
- The bootloader tests and the signed-image check pass unchanged: same
  CRC. `verify.sh` all pass.
- **The timings are estimates** from the Cortex-M4 build's instruction
  counts, not measurements. Bring-up step 2 now measures the start-up on
  a scope.


---

## 51. Our J1939 address is 0, not 234 (7 December)

Found while building the address claim: the claim needs our identity, and
checking it against the public J1939 register showed the address was
wrong. The owner had asked me to work things out from the documents rather
than ask ("cant you figure out this").

**What was wrong.** Since September our ECU sent everything from address
234, read from the DSE4522's configuration: "CAN source address (engine
messages) 234" (`refs/field-evidence-2026-09-18.md`). §45 doubted it ("it
may be the DSE's own"), and on 4 December I wrongly called it settled.

**What the sources say:**
- **DSE's own manual** defines the setting: the DSE7410/7420 MKII
  Configuration Suite manual (057-262 issue 7, p. 94), whose settings
  carry the same names as your DSE4522's printout: "Set the CAN Source Address
  the DSE module uses to communicate with the engine's ECU over the
  CANbus connection", set "to suit the engine ECU's default requirement".
  So it is the address the DSE *sends from* when it talks to the engine:
  its requests and speed commands. The 44 is its address for the
  generator instrumentation it offers (J1939-75).
- **DSE's engine guide** (057-004) lists, per engine type, the source
  address the DSE uses towards that ECU: 0xEA (234), 0xDC, 0x2B and others.
- **The J1939 register** (isobus.net, the same codes as SAE's): in
  industry group 5, gensets, address 234 is "Generator Set Controller".
  Address 0 is "Engine #1", for NAME function 0 (engine), instance 0.

**What it would have done.** Two devices on 234, our ECU and the DSE. The
DSE listens for the engine at its usual address, so it would not have
recognised our data: "ECU Data Fail", which your DSE is set to answer with
a shutdown, at the first run.

**The fix.** `J1939_SA` is 0 (`firmware/core/j1939.h`). Requests to 0, or
to everyone, are ours; anything addressed to 234 is the DSE's and is left
alone. The models are unchanged: the identifiers are built in C, and the
Simulink DSE reads our EEC1 payload, not its identifier.

**Proof.**
- Test first: the tests' identifiers and requests moved to address 0, and
  a new test (`test_j1939_address_is_engine1`): EEC1 from 0; a request from
  the DSE (234) to 0 answered (a NACK naming the DSE, for DM5); a request
  to 234 not answered (no DM2, which goes out only when asked of us).
  45 checks failed before the change, none after, on both builds.
- On the way: two tests asked "us" at 234. One then passed for the wrong
  reason: it checks that DM1 is not starved while a tool polls freeze
  frames, and its polls were now ignored. Both ask 0 now.
- Breakages: the address back to 234 fails 47 checks; accepting requests
  to any address fails the new test. One more, also treating 234 as ours
  in the acknowledgement path, changes nothing: requests to 234 are
  already dropped by the request parser before it.
- `verify.sh` all pass.

**Still to confirm on the bench:** the first power-up with the DSE shows
our speed, oil pressure and temperature, or "ECU Data Fail" at once.

---

## 52. The J1939 address claim (7 December)

The owner: "continue our work"; I had said I would build it, with our own
identity. Every J1939 ECU must announce itself at power-up and answer when
asked, and a service tool such as KOEL's iKonnect (a plug-in tool, owner,
4 December) may find ECUs exactly that way. Until now we did neither, and
answered a request for it with a NACK.

**Sources** (J1939-81 itself is not to hand): AUTOSAR CP R24-11's J1939
network management specification (free), and the open-source
python-can-j1939 for the NAME's bit layout; both agree with what follows.

**What our ECU does:**
- **At power-up, before anything else,** it sends Address Claimed (PGN
  60928) from address 0, to everyone. The data follow at once: J1939-81
  waits 250 ms only for addresses 128-247, which 234 was and 0 is not.
- **Asked for it**, to us or to everyone, it claims again, always to
  everyone (J1939Nm 7.6).
- **Another device claims address 0.** The lower NAME wins (J1939Nm 7.5).
  If ours is lower, we claim again and carry on. If theirs is, we send
  "cannot claim" (the same frame from the null address, 254) after 0-153
  ms (a delay from our NAME's low byte, J1939-81's pseudo-random delay),
  log `EV_J1939_LOST`, and send nothing else on J1939 until power-off.
  The DSE then sees "ECU Data Fail" and stops the set, which is right: two
  engine controllers at one address is a wiring or configuration fault.
- **Once per power-up:** the claim state lives outside the per-ignition
  reset.

**Our NAME** (the identity in the claim):

| Field | Value | Why |
|---|---|---|
| Identity number | 21 bits of the CRC-32 of the unit's serial (EOL record) | Unique per unit, the same at every power-up |
| Manufacturer code | 0 | The J1939 register: "for experimental or developmental use only". Kirloskar has no code there |
| Function, instances | 0 (engine), 0, 0 | The register reserves address 0 to exactly this NAME |
| Industry group | 5 | "Industrial-Process Control-Stationary (Gen-Sets)" |
| Arbitrary address capable | no | The DSE expects the engine at 0; no other address would work |

Not Bosch's code (50 or 51 in the register): our ECU must not present
itself as a Bosch unit. **Before production, KOEL needs its own code**
from SAE (or a decision to use another). Code 0 also means a tool cannot
tell whose proprietary SPNs we send (our boost-rail fault, SPN 520192):
J1939-73 decodes those through the sender's NAME.

**Proof.**
- Five tests, written first (11 checks failed before the code): the claim
  is the very first frame and carries the NAME worked out in Python from
  J1939-81's layout, not from our code; a unit's serial sets its identity;
  a request for the claim is answered, not refused; a weaker claim on 0 is
  defended; a stronger one makes us send "cannot claim" inside 154 ms, log
  it, and fall silent, answering only "cannot claim" when asked again.
- Ten breakages, one at a time in a copy, each caught: no claim at
  power-up, the claim after the periodic frames, the request unanswered,
  the contest decided the wrong way, not silent after losing, the loss
  not logged, the delay out of range, the industry group a bit low, the
  identity not from the serial, the claim sent big-endian.
- Both builds pass; `verify.sh` all pass.

**Still to confirm on the bench:** a PCAN on 55/77 at power-up shows
`18EEFF00` first (bring-up step 3). Whether iKonnect looks for the
claim, or for Bosch's identity, shows when it is plugged into our ECU.


---

## 53. Corrections, and one decision recorded (7 December)

**Corrections to my own notes**, found on 2 December and made now. None
changes the code:
- **Trace 3's calibration data** (`refs/field-evidence-2026-12-02.md`
  §6.3), re-decoded from the paste: the two 20-point axes start at 0
  (0, 600 ... 11600 and 0, 50 ... 1200) and sit together under a header
  `00 14 00 14`, most likely one 20 × 20 map, which appears twice; and
  not every curve is the neutral 1.0: one falls from 1.5 to 0.
- **Fault-code names** stated as the SAE titles, which Bosch's own text
  may not match: P2265 is "range/performance" of the water-in-fuel
  sensor; P0487 is the EGR *throttle* control circuit, not necessarily
  the valve.
- **P0562 does not "fit" 12.04 V:** that is a normal battery. The code was
  stored from an earlier dip, and its status says it was not failing then.
- **The traces' times:** the traffic was at about 11:59:41, 12:26:08 and
  12:52:11, not PCAN's start times (11:56, 12:22, 12:52).
- **Work Step 1:** the underspeed warning arms in RUN only once the
  governor's setpoint has ramped up to its target; otherwise every start
  would raise it.
- **Status §1:** every circuit block marked "FAILS" there passes today
  (all 28). The cells now say so, keeping how each first failed.

**Decision recorded: a failed coolant or oil sensor while running stays a
warning.** With either sensor failed, nothing stops the engine for
overheating or low oil: our coolant shutdown needs a good reading, the
DSE's coolant alarms are at 150/200 °C, and its low-oil shutdown reads our
value. Asked on 30 November and 2 December, unanswered; the owner has
since asked me to work things out rather than ask again. The owner's rule
is "follow only Bosch", and a Bosch ECU typically substitutes a value and
lights the lamp rather than stopping. So it stays as built: the fault is
amber, the DSE shows it, the engine runs. **To check at bring-up:** with
the old ECU running the engine, unplug the coolant sensor and note what
it does and what the DSE shows. If it shuts down, ours should too.

---

## 54. The Simulink models verified for code generation (7 December)

The owner is starting to study the models and asked for errors and
improvements, whether they match the schematic, and, above all, whether
what is flashed is the code they generate. §42 (24 Nov) did a one-off
version of the first and last; this makes them permanent checks and adds
the schematic.

**What is flashed is what the models generate.** All 27 models generated
again in MATLAB R2026a into a scratch folder: each of the 113 files equals
`firmware/gen` apart from its date and version stamp lines. The models
rebuilt from their `mdl_*.m` scripts and generated again: identical too.
So the scripts, the `.slx` models and the C in `app_model` agree, and
either can be studied.

**The models match the prototype schematic.** The models see volts and
amps: the chip layer scales the ADC with `board.h`, and the sensor models
are built with the NTC front end in `sensors.c`. All 18 such numbers,
worked out from the parts in the prototype's netlist, agree:
- the 2.49k NTC pull-ups on pins 33 and 79 and the 100k/160k across them
  (`NTC_PULLUP`, `NTC_LOAD`);
- the 10k/16k and 100k/160k dividers (`G_RATIO`), and the INA592s at
  G = ½ (`G_DIFF`);
- the 5V_MAIN, battery, boost-rail and pin-09 dividers;
- the 5, 20 and 50 mΩ shunts on INA181A1s (`A_PER_V_*`).

Every threshold a model compares a measurement with is inside what its
circuit reads (the table is in `model/README.md`). The closest is the
metering valve's 3.0 A over-current against about 3.28 A readable. The
three sensor supplies (TPS7B4253, ADJ on 5V_MAIN) track the rail the 5 V
monitor measures, so the ratiometric correction uses the right one.
**Now checked on every `verify.sh`** (`prototype/check_scaling.py`, a new
step): it derives each constant from the parts. Six deliberate breakages,
each caught: `G_VBAT`, `NTC_PULLUP`, `A_PER_V_MU`, `G_DIFF` and
`G_BOOST_MON` changed in a copy of the C, and R309 10k → 12k in a copy of
the schematic. Until now only the pins and ADC channels were checked
(`build.py --check`), though `board.h`'s header said the whole file was.
*Correction, the same day (§55):* the battery row checked the wrong
divider. The firmware reads pin 04's R601/R602 on PA0; R308/R309 is
VBAT_MON on PB12, which nothing reads. Both are 120k/10k, so `G_VBAT` was
right, but the R309 breakage proved nothing. The check, now
`prototype/check_io.py`, starts from the pin the firmware reads.

**The generated C suits the chip.** Single precision only (no double, no
non-finite support), no heap, no stdio, no state outside the structures
the glue owns. Every model is called at the 1 ms its integrators assume
(`ecu_params.m`'s `DT`, every caller's `dt_s`). The microsecond timer
wraps every 71.6 minutes: the crank decoder's time differences come out
modulo 2³², and `test_crank_wrap` passes on the generated build. In b2b,
26 of its 28 lines differ by exactly 0, the rail-setpoint and
start-of-injection tables in the last bit.

**Fixed.**
1. **Generating one model could break the build.** Four models
   (`ecu_soi`, `ecu_railset`, `ecu_egrtgt`, `ecu_sensors`) kept their
   tables in one shared file, `firmware/gen/shared/const_params.c`, which
   Simulink writes with the constants of the models built in its work
   folder. After **Clean project**, or on another PC, `gen_code({'ecu_soi'})`
   (the single-model run the learning guide and the handoff teach) rewrote it
   with 2 of the 7 constants. Shown: the firmware then fails to link, 5
   undefined symbols, the other three models' tables. Now each model's
   constants are in its own files (`GenerateSharedConstants` off, in
   `lib/mb.m` and saved in all 27 models), and every `gen_code` run
   starts from an empty work folder, so the C depends on the models alone.
   Generated again with the fix: the four models' tables moved from
   `shared/const_params.c` into their own `<model>_data.c`
   (`<model>_ConstP`, the same values, each naming the block it belongs
   to), `const_params.c` is gone, and no other model's C changed beyond the
   stamp lines. `gen_code({'ecu_soi'})` from an empty folder now leaves the
   firmware linking. b2b: the same 28 lines, the same differences.
2. **Nothing checked that the flashed code is what the models generate.**
   A model saved without **Generate code** left `firmware/gen`, and with
   it the board, b2b and the scenarios, on the old code while Simulate ran
   the new. `gen_code({}, 'check')` generates every model into a scratch
   folder and fails on any difference from `firmware/gen` but the stamp
   lines; it is the first MATLAB step of `verify.sh --matlab`. Tried: one
   constant in `firmware/gen/ecu_gov/ecu_gov.c` changed by hand (1500 →
   1501 rpm, then put back), and the check named the file and failed. The
   trial also showed that a shared file's header names the model that
   first needed it, which depends on the run, so that line is a stamp too.
3. **The bring-up never flashed the model build.** Step 2 flashes
   `app_standalone.hex` and then `app_signed.hex`, both the hand-written
   reference; `app_model_signed.hex`, the build that goes on the engine
   (and the one the **Bootloader** button flashes), was not mentioned, nor
   was its tick time. Now step 2 ends with the bootloader and
   `app_model_signed.hex`, and `tick_max_cycles` is read again on it; the
   reference build stays for telling a model problem from a board
   problem. `firmware/stm32/README.md`'s table and commands said the same
   and now name the model build.
4. **Documents.**
   - The learning guide called `ecu_gov` a MATLAB Function model (it is a
     block diagram) and named two kinds of model. There are three: 6 block
     diagrams, 12 MATLAB Function blocks, 9 Stateflow charts.
   - `model/README.md` said six charts (nine), two tables (three) and two
     closed-loop runs (four). It now has the models-to-schematic table.
   - `build_all.m`'s help said to edit only the scripts, while the README
     said to edit in Simulink. Both now say an edit goes into the script too.
5. **Generate code with a model open and unsaved** generated the unsaved
   edits into the C, then closed the model without saving. The C came from
   a model that existed nowhere, and the edits were lost. `gen_code` now
   stops and names the model, and closes only the models it opened.
   Tried: a test edit to `ecu_gov`, refused, the edit kept.

**For studying:** `study_report('ecu_gov')` opens Embedded Coder's report
for one model: block to C and back, and the code's size and stack. It is
generated in a scratch folder, and the model is not changed (learning
guide, Lesson 4).

**Noted, not changed.**
- **NaN.** With non-finite support off, the generated code assumes finite
  numbers: the sensors' `!(v <= 4.8)` came out as `v > 4.8`, so a NaN would
  read as a good sensor where the hand-written C calls it a fault. It
  cannot reach the models on the board: ADC counts are finite, the VDDA
  reading is guarded (`adc_vdda`), and the trims are range-checked before
  use, with NaN failing (`eol_trims_ok`).
- **The last bit on the chip.** b2b builds with `-ffp-contract=off`; the
  STM32 build uses clang's default, which may fuse a multiply and an add on
  the Cortex-M4F. The board can then differ from the proven arithmetic in
  the last bit, harmlessly; the flag in `build.py` would make the proof
  cover the board exactly.
- **`ecu_injdur`'s float-to-integer conversion** is generated with a wrap
  emulation (`fmodf`, `truncf`): correct and a little slower, and the
  durations are in range anyway (`EfficientFloat2IntCast` would remove it).
- **The top model is a harness, never flashed.** Its underspeed arming
  uses 1499 rpm, the isochronous setpoint less 1, where `ecu.c` arms at the
  drooped setpoint. The harness runs with droop off, where the two agree.
- **Calibration is compiled in** (inlined parameters): a calibration change
  is a rebuild and a reflash. Right for the prototype. A production ECU
  usually keeps its tables in a calibration area, with an A2L file for a
  calibration tool; that is for later.

**Checks.** `./verify.sh --matlab`: all 18 steps pass, the 47 Simulink
checks included, and so do its two new ones (the scaling against the
schematic, and the generated code against the models). The diagnostic
sweeps were run again (last on 24 Nov). Every model compiles clean under
the strict checks. The two closed-loop runs raise no overflow,
saturation, bounds or range warning; they raise only single-precision
rounding notices, which the project's settings switch off on purpose,
on simulation-only blocks: three plant gains, and the scenario's battery
and boost-rail profiles. The learning guide's Lesson 1 answers still hold
on today's models, after the starter and battery changes of 3–4 December:
RUN at 1.11 s, the coolant stop at 16.43 s.

---

## 55. The whole prototype schematic against the code the models run in (7 December)

The owner: check the full circuit against the Simulink models and make the
generated code work on the PCB. The models see the board only through
the chip layer (`firmware/stm32`) and `ecu.c`, so every signal between them
was followed in the prototype's netlist, from the pin the firmware reads
or drives.

**Everything agrees.** No circuit and no constant would make the generated
code misbehave on this PCB.
- **Analog inputs (12):** each one's divider, amplifier or shunt, and
  where it comes from. The battery is pin 04's R601/R602 on PA0 (§54's
  check had looked at VBAT_MON; corrected there).
- **Switch inputs (6):** every pad has an NPN buffer, which inverts.
  - Ignition and water in fuel are active-high inputs, read `!pin_get`.
  - Stop, diagnosis and droop are contacts to ground, pulled to 5 V at the
    input: closed reads high.
  - The coolant level switch is the same kind, and `clt_low` is its open
    state, read `!pin_get`.
- **Outputs:**
  - **Main relay:** a buffer, always enabled, drives a low-side FET, so
    high holds the relay. Pin 71 closes it through its own FET, which is
    why the after-run works.
  - **Boost cutoff:** a diode into the TPS40210's DIS/EN, so high stops
    the converter.
  - **EGR bridge:** `EGR_EN` goes to both half-bridge drivers' shutdown
    inputs. Positive `egr_duty` drives 59 against 81, and Bosch names 59
    `O_T_EGRPOS`, the bridge's +.
  - **Metering valve:** a low-side driver turns on the FET over the 50 mΩ
    shunt. The shunt carries coil current only while the FET is on, so
    the mid-on-time sample is the average.
- **Crank and cam:**
  - The crank comparator does not invert (IN+ from pin 52), so a tooth's
    centre is a falling edge, as `CRANK_FALLING` says. `board.h` claimed
    the sheet did not fix this; it does.
  - The cam sensor is open collector, pulled up on the board, so its
    active edge is falling.
- **Injectors:** cylinder k fires `INJ_LS_k`, which reaches Bosch pins 73,
  29, 07: cylinders 1, 2, 3 by Bosch's pinout. Bosch numbers those low
  sides 1, 3, 2, its "control order Inj1, Inj3, Inj2", and the board
  follows the cylinders, not the numbers. Cylinders 1 and 3 share bank A,
  pin 03 and shunt A, and cylinder 2 has bank B, as the injector stage
  assumes.
- **Timing:**
  - CAN is at 87.5 % sample point at 250 kbit/s (J1939-11) and 88.2 % at
    1 Mbit/s.
  - The ADC's 47.5-cycle sampling suits even the 61.5k NTC channels: the
    22 nF at each pin supplies the sample, and 16× oversampling leaves
    about 0.2 °C of channel-to-channel error at 104 °C. `adc.c`'s comment
    said "a few k" and now says why it holds.
- **Boost thresholds:** the rail runs at 99.7 V ±2 %, and the zener cuts
  it at 105–119 V. The firmware warns when the rail is held over 104 V,
  which is what a low-corner zener clamping looks like, and trips at
  106 V.

**Now checked on every `verify.sh`** (`prototype/check_io.py`, which
replaces `check_scaling.py`; 46 checks). Each starts from the firmware:
- `read_inputs`' channel, then `board.h`'s scan list and ST's pin data,
  then the pin's circuit;
- each `!` against its buffer;
- each output's drive path;
- the edges the timer captures;
- `inj_logic.c`'s cylinder order and banks against Bosch's pinout.

It also asserts where each analog input comes from. Rail pressure and
EGR position share one ratio, so swapping their channels would have
passed every other check.

Twelve deliberate breakages, all as expected:
- eleven caught: two polarities, the relay, `CRANK_FALLING`, the EGR
  sign, the low sides in Bosch's channel order, cylinder 3 on bank B, the
  rail and EGR channels swapped, `NTC_PULLUP`, `G_DIFF`, and R602 in the
  schematic;
- one passed, as it should: R309, which the firmware does not read.

**Added to the bring-up:**
- **Step 3:** the crank and cam edges, with a signal generator, then once
  on the engine. `board.h` had sent this to a step that did not have it.
- **Step 4:** the EGR's direction with the real actuator, before any
  target over 2 %. Bench + on the 59 wire must open the valve and raise
  the wiper. The wiper's closed and open volts are noted too, against the
  0.5–4.5 V the firmware assumes. Until the emissions calibration the
  target table is zeros and the bridge only coasts, so nothing depends on
  it yet.

**Noted, not changed:**
- **Measured, not used:** pin 06, the EGR bridge's own feed (PA1), and
  VBAT_MON (PB12). The EGR diagnoses' battery window reads pin 04, which
  a broken pin-06 feed leaves healthy. The EGR would then show open load
  (2791/5) rather than a missing supply. That is still a fault the
  operator sees, and Bosch's window most likely uses the ECU's own
  battery reading. A diagnosis of the feed itself would be a new DTC,
  for when Bosch's code for it is known.
- **The sensor supplies:** a 5 V fault falls back to the nominal 5 V
  without a DTC. The three tracking regulators (U204–U206) show a short
  only as range faults on their own sensors.

---

## 56. The final check (8 December)

The owner asked for a final check of everything.

**Ran:** `./verify.sh --boards --matlab`, and all 20 steps pass (43 minutes):
- circuits and schematics: the 28 circuit blocks, the production netlist,
  the symbol library, the prototype schematic, its MCU pins and its I/O
  against the firmware (46 checks);
- firmware: the unit tests on both builds, the bootloader, the models
  against the hand-written C, and the 19 scenarios on each build, with
  their libraries; the service tool;
- the STM32 chip layer: the injector sequencing, and the build, pins and
  images;
- the boards: the production board's checks and the prototype's 26 tests;
- Simulink: the generated code is what the models generate, and the
  closed loop's 47 checks.

**The repository** is clean, and the same commit as GitHub. Nothing that
must stay out of it is in it: no `.dat` calibration data, no copy of SAE
J1939-73 (only our notes), and no keys. The memory index and the two new
skills (`simulink`, `circuits`) are well-formed.

**Fixed, documents only:**
- **The handbook's EGR figure** drew BATT+ on OUT1's node, which shorts
  that output to the battery. The netlist never did; its battery feeds
  the high sides. Now the battery goes to the driver and the motor alone
  sits between OUT1 and OUT2. The driver is labelled with the board's
  part, two AUIRS2184S, not "part TBD".
- **`docs/firmware.md`** said 16 scenarios and two tables. There are 19
  scenarios and three tables; the EGR target's agrees exactly.
- **`README.md`:**
  - the circuit reference has 28 blocks, not 24;
  - the firmware build names `app_model_signed.hex`, the flashed image;
  - editing a model includes its script.
- **`docs/status.md` §9 ("Resume here")** was two weeks old. It is
  rewritten for today, with the 23 November handover kept below it.

**Left as they are:** the dated entries, which record their day, and a
"TBD" in Phase 1's research (U5, the injector part).

---

## 57. KOEL's tester can read and clear our faults (8 December)

The gap found in the old ECU's UDS traces (`refs/field-evidence-2026-12-02.md`
§4): KOEL's service tester reads the fault memory with `19 02 AF`, clears
it with `14 FF FF FF` and reads the software identification `F181`. Our
ECU refused all three, so a technician could neither read nor clear its
faults. It now answers each as the old ECU does, on the same link: pins
87/86 at 1000 kbit/s, `0x7E0` / `0x7E8`.

**Read (`19 02 <mask>`):** `59 02 AF`, then each stored fault the mask
matches, as 3 bytes of DTC and a status byte. Any session, engine running
too, as Bosch's. Only sub-function `02` is served; others are refused
with `7F 19 12`.
- **The DTC.** Bosch's full table is not known; the DSM sheet gives J1939
  codes only. So:
  - **the four codes the old ECU was seen to send keep Bosch's bytes,
    failure-type byte included:**
    - P0562-04, battery low (168/18);
    - P2265-05, water in fuel (97/31);
    - P0487-05, EGR open load (2791/5);
    - P0406-00, EGR position high (27/3).
  - **The other 31 take SAE J2012 codes by their titles**, checked against
    published code lists, with the J1939 FMI as the third byte: P0118-03
    is 110/3 in DM1.
  - The coolant warning and stop share P0217, told apart by that byte, and
    so do the overspeed warning and trip (P0219).
  - The metering valve uses P0001/P0004 (fuel volume regulator).
  - The 100 V boost rail uses P2147/P2148 (injector group A supply
    voltage).
  - Underspeed uses P0506 (rpm lower than expected), the weakest fit, and
    P0490's title varies by maker.
  - A fault not in the table reads P1FFF with its FMI, never hidden.
  - The table is `core/dtc_code.c`.
- **The status** comes from the fault memory's own bits:
  - failing now (`01`);
  - failed this ignition cycle (`02`);
  - pending: this cycle, or carried from the last (`04`);
  - confirmed and failed since the last clear, being stored (`08`, `20`);
  - its lamp (`80`), which every active fault lights.

  The two "not completed" bits are not kept, so the availability mask is
  `AF`, not Bosch's `FF`. It is the same mask the tester asks with.

**Clear (`14 FF FF FF`):** `54`. It clears as DM3 does: the stored faults
go, those still failing stay, as they would be found again at once, and
the clear is logged as a new event, `EV_UDS_CLEAR`. The two clears now
share one function.
- Bosch answers "pending" while its EEPROM is written (about 0.3 s).
  Ours answers at once, and the memory reaches flash within its 10 s rate
  limit. A power cut in those 10 s brings the cleared faults back.
- The rate limit stays: without it, a tester stuck in a loop could write
  the sector ten times a second.
- Clearing one DTC or a group other than all is refused (`7F 14 31`), as
  KOEL's tester never asks for it.

**Identification (`22 F181`):** 32 ASCII bytes, zero-padded as Bosch's.
It reads `ECU25KVA V1.00 MODEL` for the build generated from the models,
and `REF` for the hand-written one, so a tester shows which build is
flashed. Bosch's live-data identifiers (`0074`, `10xx`) are still not
served, their meanings being inferred; nor is `F190`.

**Our tool too:** `ecu_service.py faults` reads the memory the same way,
with the status decoded. `clear-faults` clears it, and `info` now starts
with the identification. That allows a bench check before KOEL's tester
is there (bring-up step 3).

**Tests first:**
- Seven unit tests, on both builds:
  - the whole table;
  - an empty memory;
  - the status through a fault's life, failing, healed, the next cycle
    and carried;
  - the refusals;
  - the tester's own frame, byte for byte;
  - the clear, with its log, its save and its refusals;
  - F181.
- Two tool tests.
- They failed first: 56 checks before the code.
- Sixteen deliberate breakages, each caught, including:
  - Bosch's byte lost;
  - the FMI byte gone;
  - an unmapped fault hidden;
  - the lamp, pending, this-cycle and mask bits;
  - any sub-function or group accepted;
  - the clear unlogged, unsaved, or taking the failing faults;
  - F181's padding and build tag.

  "Unsaved" was missed the first time: an earlier save was still pending
  under the rate limit, so the test now waits for quiet before the clear.

---

## 58. The DSM sheet again: its emission and fault-action columns (9 December)

The owner sent the DSM sheet again: "Hope this helps for understanding
Our Design". It is the 18 November file (§24). Its spreadsheet has the
same 51 rows, and two columns the PDF does not print: Cause and Remedy.
The PDF prints two more, Emission Related? and Fault Action, on pages
without row labels. They are now matched to their rows
(`docs/research/13-dsm-20kva.md`, at the end).

**Nothing in the firmware changes.** What the comparison found:
- **Emission related: the 11 EGR rows, each amber, as ours are.**
  - Our DM1 never lights the MIL, the lamp J1939-73 keeps for
    emission-related codes.
  - Whether Bosch's does is not known: no DM1 from the old ECU has been
    recorded.
  - The 25 kVA set's DSE treats Malfunction as a warning, like Amber, so
    on the set it changes nothing.
  - **To check with the old ECU:** unplug the EGR valve and read DM1's
    lamp byte. If the MIL is lit, ours lights it for our six EGR codes.
- **KOEL's sheet stops the engine on a failed oil or coolant sensor; ours
  only warns (§53).**
  - §53 followed Bosch's usual reaction without this column in view.
  - It stands, because the rule is "follow only Bosch", and the sheet is
    for a different controller, one that does all its protecting itself.
  - But the column is KOEL's one statement of its intent.
  - The check with the old ECU now names the oil sensor too: §53 covers
    both sensors, but its step named only coolant.
  - If the old ECU stops on either, ours makes that fault red + Protect.
- **The other differences were already decided:**
  - the rack faults, as our rail and metering valve, are amber (§24);
  - oil before cranking and the erratic speed sensor are amber (§24);
  - underspeed is a warning (§35);
  - there are no ECU-voltage stops (§24);
  - the stop switch is an operator stop, with no lamp and no DTC (§18).
- **Cause and remedy:** service texts, unused. Two EGR ones do not fit
  their rows (the note's doubt 10).

**Corrected (documents only):**
- `core/diag.h`'s header still said the DSE keeps coolant. That has been
  untrue since §35, which made coolant too hot red + Protect.
- `core/diag.h` also pointed to `docs/research/dsm-20kva.md`, which does
  not exist: the note is `13-dsm-20kva.md`.
- The note's lamp paragraph called the stop switch a red shutdown. It has
  had no lamp since §18.

---

## 59. A failed oil or coolant sensor stops the set (9 December)

The owner, on §58's finding: "Your sheet stops the engine; ours only
warns". Read as: do as KOEL's sheet does. It replaces §53's decision, a
warning following Bosch's usual reaction.

**What changed:**
- **Lamps:** 110/3, 110/4, 100/3 and 100/4 now light red + Protect, as
  coolant too hot (110/0) does. The DSE4522 shuts the set down on Protect
  (its ECU Protect alarm is set to Shutdown). Our ECU does not stop the
  engine itself, as with 110/0.
- **Timing, the sheet's:**
  - the code comes 2 s after the reading leaves its range (the sheet's
    `actLOP_*` and `actECT_*` counts, 2 s);
  - it drops as soon as the reading is back ("immediately once the fault
    conditions are cleared");
  - a shorter glitch reports nothing, so a loose connector on a running
    engine stops the set only if it stays open for 2 s.
- **Only the code waits.** The sensor still flags itself after 100 ms:
  - its default takes over then;
  - the DSE sees "error" for the value;
  - a shorted coolant sensor never reads as an overheat (110/0 needs a
    good sensor).
- Every other sensor's fault stays amber, at 100 ms.

**Where:**
- The lamp rule is in the lamps model (`model/mdl_ecu_lamps.m`,
  regenerated into `firmware/gen/ecu_lamps`) and its hand-written twin
  (`core/safety.c`).
- The 2 s is four more instances of the debounce chart (`ecu_deb`) in
  `core/ecu.c`, wired as the diagnoses' are (`SENS_STOP_MS`,
  `core/sensors.h`).
- The whole model's fault table carries the diagnoses only, as before, so
  its Simulink checks are unchanged.

**Tests first:**
- **A new unit test, on both builds, for each of the four codes:**
  - a 1.5 s glitch reports nothing;
  - not yet at 1.99 s;
  - at 2.01 s, red + Protect in DM1, the ECU's state unchanged;
  - back in range, dropped;
  - and a rail sensor fault is still amber, at once.

  Twelve of its checks failed before the code, and so did DM2's lamp
  test (110/3 is now red + Protect).
- **The back-to-back test now draws oil faults too.** With only the C
  changed, it found 197,156 mismatched fault tables. With the model
  regenerated, none.
- **SIL:** scenario 8 now expects 110/3 2 s after the sensor opens, with
  red + Protect. Scenario 14's timeline is 2 s longer.
- **Other tests:**
  - those that used the coolant or oil sensor only as a handy fault now
    wait 2 s;
  - those about DM1's timing use the boost, rail, EGR-position and
    charge-air sensors instead, whose faults still come at once;
  - one of my edits first left oil at 500 kPa at rest over the longer
    wait, which raised the oil-at-rest fault (100/2). Those tests now
    rest at 0.5 V.

**J1939-73:** Protect is meant for a problem that is most probably not
electronic (§5.7.1.4), and a failed sensor is electronic. Like 636 and
520192/0, this is a deliberate difference, because the DSE4522 shuts down
only on Protect (`refs/j1939-73-notes.md`).

**Bench:** the old-ECU comparison planned in §53 and §58 no longer
decides this. The check moves to our ECU: with the DSE, unplug the
coolant sensor, then the oil sensor. After 2 s the DSE shows ECU Protect
and stops the set. The EGR valve's MIL check with the old ECU (§58)
stays.

---

## 60. Every stop in the DSM sheet, followed (9 December)

Asked whether the sheet's other red rows should stop the set too, the
owner: "we have to follow the sheet". So every fault the sheet stops the
engine on, that this ECU can detect, is now red + Protect; the DSE4522
shuts the set down on Protect. Thresholds stay the 25 kVA set's own where
it has one (§35); the delays are the sheet's.

**Now stops (red + Protect):**
- the sheet's fuel-rack rows, as our rail and metering valve:
  - the rail sensor (157/3, /4), after the sheet's 0.5 s out of range;
  - the rail off target (157/7);
  - the metering valve, open or over current (1347/5, /6);
- oil before cranking (100/2), after the sheet's 0.5 s. It is now checked
  only before the first crank (WAIT), as the sheet's pre-crank check: oil
  still falling after our own stop is not it;
- the speed sensor (190/8), after the sheet's 4 s.

**New:**
- **Underspeed stop (190/1):** at or below 1310 rpm (the 25 kVA DSE's own
  underspeed stop; the sheet's is 1300) for 4 s, armed as the warning
  is. The warning (190/18) stays, now after the sheet's 4 s.
- **ECU voltage (158/0, /1):** above 15 V, or below 10 V while running, for
  5 s. Running only: the sheet's row would stop a long crank (its doubt 2).
- **The stop switch held 2.5 s (970/31),** until the ignition cycles. The
  stop itself stays at once (§18).

**Delays now the sheet's:** speed high (190/16) 4 s; everything heals at
once. Two exceptions, both with evidence:
- overspeed still trips at once: the sheet's 4 s would only weaken it;
- 157/7 keeps its 2 s. The sheet's 0.5 s belongs to its rack's "actuator
  stuck" test. On this rail deviation it stored false faults in 3 of the
  19 scenarios (tried): scenario 17's 13.5 V run, which must hold, and
  scenario 14.

**Not followed, and why:**
- turning before cranking (608/13) needs the start request, which only
  the DSE has: it cranks;
- the genset controller's rows (low oil, fuel level, charging, crank
  attempts, filters): on this set the DSE is that controller and does
  them.

**Consequences worth knowing:**
- the 25 kVA DSE's battery-low warning (168/18, 9.5 V) sits under the
  sheet's 10 V stop: with the battery that low the set stops at 5 s,
  before the warning's 10 s;
- a dead metering-current reading (the ISNS_MU amplifier) reads as an
  open valve coil (1347/5), so it now stops the set. The ECU cannot tell
  the two apart;
- a 30 kW overload pulls the engine to about 1190 rpm. The underspeed
  stop now stops the set (scenario 16), where before only the warning
  came; the DSE's own 1310 rpm stop would too.

**Where:**
- the lamps: one table of stops, `core/safety.c` and the lamps model
  (regenerated);
- the diagnoses: four new conditions and four new inputs (before
  cranking, underspeed armed, the stop switch, 970/31's hold). The
  diagnosis model is regenerated and the whole model wired;
- the rail sensor's 0.5 s beside the oil's and coolant's 2 s
  (`core/ecu.c`);
- `UNDERSPEED_MS` 4000: the underspeed chart regenerated;
- UDS: 190/1 P0506-01, 158/0 P0563-00, 158/1 P0562-01. 970/31 has no SAE
  J2012 code and reads P1FFF-1F.

**Tests first:** 43 checks failed on the stubbed interface (the lamps of
11 codes, the new conditions, the delays, the codes). Then:
- unit tests on both builds: the rail sensor's 0.5 s, every code's lamp,
  the underspeed stop, ECU voltage, oil before cranking only, the stop
  switch held;
- back-to-back: the 18 conditions and the stops table, 0 mismatches;
- SIL: scenarios 16-19 now state the sheet's stops (16: 190/1; 17: 157/7;
  18: 158/1 at 5 s; 19: 1347/5), 19/19 on both builds. Tests that used
  the rail sensor as a quick fault use sensors that still report at once;
- Simulink: run 1 checks 970/31 at 18.5 s; run 2 no longer drops the
  battery; a new run 5 shows 158/1 at 5 s and the DSE's shutdown. 51
  checks, 47 before. The plot is now drawn light by the script itself
  (`theme`), not left to the desktop's dark theme.

**Bench:** with our ECU and the DSE, hold the stop switch 3 s, then
unplug the rail sensor: each time the DSE shows ECU Protect.

---

## 61. Each input, step by step; and why 27 models make one ECU (10 December)

The owner asked for a Simulink guide to see each step of what happens to
each input, and: why separate models, and how is the whole judged, since
the PCB is one?

**The answer** (`docs/simulink-input-guide.md` §1):
- **The whole ECU is one model,** `ecu25kva.slx`. The 27 are its parts, as
  Model blocks (Model Reference). The board was built the same way: 28
  circuit blocks simulated alone, then the whole board checked.
- **The parts are separate files** because:
  - each becomes one C function, called at its own moment by the chip's
    timers and interrupts;
  - what is flashed must be separable from what is only simulated: the
    engine, the DSE and the scenarios;
  - each is proven on its own (b2b), so a difference names the part;
  - a change regenerates one part;
  - one part runs many times (the debounce, 18);
  - the same generated C serves both chips.
- **One model generating one C file is possible and not chosen:** it ties
  the code to one chip, regenerates everything for any change, and proves
  only the whole.
- **The whole is measured at three levels:** the whole model (51 checks);
  software in the loop, all 27 parts' generated C (19 scenarios); the PCB
  at bring-up.

**New:**
- `model/trace_input.m`: runs the whole model with one input changing and
  draws each step, one panel per part. It covers eight inputs: coolant,
  battery, load and speed, oil, the stop switch, the level switch, the
  boost rail, the charge air. The pictures are in `model/test/trace/`;
  the guide explains each step.
- **The whole model now logs** the sensor pin volts, the sensors' fault
  codes and the scenario's inputs. It is simulation only: the flashed
  code does not change.
- **The PDF builder resolves an image** next to its Markdown document, and
  a figure takes the full text width.

**Checked:** the traces' moments are the Simulink checks' own:
- 110/0 at 16.43 s, SHUTDOWN 1 ms later;
- 158/1 at 9.00 s;
- 970/31 at 18.50 s;
- 111/18 at 10.00 s;
- the boost rail's trip at 10.020 s.

Writing the labels found one of mine backwards. The metering valve is
normally open, so a higher rail target lowers the duty (0.44 to 0.27 at
20 kW), not raises it.

**The justification, with evidence** (the owner: "you did not justify it
yet"; guide §1.2–1.3, measured 10 December):
- **The whole is judged as one:** 51 of 51 whole-model checks, among them
  RUN at 1.11 s, the 20 kW dip to 1444 rpm and back, and the rail at
  1171 bar on its 1170 target.
- **The chip calls the parts from different interrupts:** SysTick every
  1 ms, TIM2 at each crank tooth (about 1,450 a second at 1500 rpm), TIM2
  at each cam edge, TIM5 and ADC1 for the hand-written injector stage.
- **Hardware-free:** the 116 generated files contain no reference to the
  chip.
- **Proven per part:** with only the lamp rule's C changed (9 December),
  the part test reported 197,156 mismatches on the one line naming the
  part. The whole model's checks cannot see such a difference.
- **A change costs one part:** one part generates in 6–62 s; all 27 with
  the comparison take 9 min 18 s, and `firmware/gen` is again exactly
  what they generate.
- **The costs, measured:** the glue (556 lines), the crank path's run
  time (458 instructions against 239), and the wiring described twice,
  which the scenarios cross-check.

---

## 62. PID tuning, explained with an example (11 December)

The owner asked for the PID tuning to be explained with an example, and
for a document. `docs/pid-tuning.md` covers what P, I and D each do, with
the governor's own three lines of C. It goes through the four loops
(speed, rail, valve current, EGR position) and their gains, where today's
gains came from, a worked example on the governor, and the procedure for
the engine at bring-up. Nothing in the firmware or the models changes.

**New:** `model/tune_gov.m` runs the whole model five times, on copies in
a temporary folder, each with one pair of governor gains, through a
start and 20 kW on at 8 s, off at 14 s. Pictures and numbers go to
`model/test/tune/`; `tune_gov([], 'redraw')` redraws from the last runs.

**What the runs showed (measured 11 December):**

| Gains | Dip after 20 kW on | After that |
|---|---|---|
| today, P 0.5, I 2.0 | 1444 rpm | back inside ±15 rpm in 0.38 s |
| P 0.1 | 1393 | hunts ±35 rpm at 1.1 Hz while loaded |
| I 0 | 1552 → 1488 | settles at 1491: P alone is a 61 rpm droop |
| I 10 | 1456 | rings at 2.5 Hz for about 2 s |
| P 2.0 | 1474 | a 5 Hz wiggle, then a slow creep back |

**Found while working the example:**
- **The simple hand calculation is not enough.** It gave ζ 0.17 for P 0.1,
  but the model hunts. Two effects each take damping away: the fuel's
  40 ms lag (about lag × K × I, 1.8 per second today) and the generator,
  whose constant power makes its torque rise as the speed falls (0.45 per
  second at 20 kW). With both, ζ is 0.00, exactly the model's hunting.
  The script solves that equation too.
- **The rule for the bench:** the smallest P that does not hunt is about
  lag × I + 0.02 mg/rpm. Against the exact equation it holds within 10 %
  for lags up to 0.2 s. At a 0.2 s lag, today's gains would sit at the
  hunting edge (ζ 0.02).
- **On the model, more gain always looks better.** The model has no
  turbocharger lag and no firing ripple, and it dips 3.7 % where the old
  ECU dips 9.8 %. So the gains are not chosen from it: the guide's
  procedure tunes them on the engine, inside out (valve current, rail,
  then the governor against G2 and below the 1650 rpm trip), one gain at
  a time, by factors of 1.5.
- **Part of the dip is the fuel limit's.** At today's gains the fuel sits
  at its 45 mg limit from 8.17 to 8.30 s, where no gain makes a
  difference.

---

## 63. Every equation in one PDF (15 December)

The owner asked for all the equations, in mathematical form, in one PDF.
`docs/equations.md` (`docs/pdf/00c4-equations.pdf`, and in the bible) is
written from the code, not from the other documents. Each equation names
its file. It covers:

1. The plant: the Simulink plant, and the Python simulator's differences.
2. The board's scaling, pin to number.
3. The sensors.
4. The crank decoder.
5. The engine and speed states.
6. The governor.
7. The rail.
8. The metering valve.
9. Injection.
10. EGR.
11. The 18 diagnoses with their timing, the guards, trips and lamps.
12. J1939 and UDS scaling.
13. The records.
14. The loop analysis behind the PID guide.

The circuits are left to their SPICE blocks; §2 gives the equations by
which the firmware reads them. Nothing in the firmware or the models
changes.

**How the equations are drawn.** They are written in TeX, as GitHub shows
them: a `math` code block, or `` $`...`$ `` inside a sentence. Chrome,
which prints the PDFs, has no TeX. So `build_pdf.py` draws each equation
with matplotlib's mathtext, already in the venv, into an SVG. The SVG is
embedded as an image and stays vector in the PDF. An `aligned` block
becomes a table of images, so its = signs line up. mathtext cannot draw
`cases`, `\bmod` or `\lvert`; an equation it cannot draw stops the build,
naming it. No new package is needed.

**Checked while writing:**
- The steady state the plant implies at 1500 rpm agrees with what the
  whole model and the earlier documents report: 4.08 and 34.5 mg, 827
  and 1171 bar, duty 0.43 and 0.27 at 14.5 V, injection 397 and 850 µs.
- The injector thresholds come to 2234, 1117, 1365 and 3226 counts at
  3.30 V.
- One PWM period is 56 666 counts.
- The speed loop's damping budget is 11.11 − 1.78 − 0.42 = 8.91, ζ 0.67.
  The hunting edge is P ≈ 0.10 mg/rpm.
- The rail loop has ωn 5.5 rad/s and ζ 0.55. The current loop corrects
  in about 47 ms.

**Found:** `docs/work-step-1.md` §6 (25 November) predates §59–60. It
still lists 14 diagnoses, with 190/16 and 190/8 at 2 s, 100/2 at 2 s, and
the underspeed warning at 3 s. Its lamps rule names only four faults
that stop the set. The equations document has the code's values: 18
diagnoses; 4 s, 4 s, 0.5 s before cranking, and 4 s; and the 18-entry
stops table.

---

## 64. A Simulink model of the chip that generates its program (16 December)

The owner asked for a Simulink model of the microcontroller we used,
which can generate code, with the important points explained. Asked
which kind, the owner chose a **board model**: the STM32G474VET6 on the
STM32 Microcontroller Blockset (installed with R2026a), generating a
complete flashable program for bring-up and learning, separate from the
ECU firmware.

**What was built** (`model/mcu/`):
- `mdl_mcu_g474.m` builds `mcu_g474.slx` on the blockset's *STM32G4xx
  Based* target:
  - three ADCs, one channel each, every 10 ms: coolant on ADC1 IN8 (PC2),
    battery on ADC2 IN1 (PA0), the 5 V supply on ADC3 IN1 (PB1);
  - the ignition (PC10, inverted) and the stop switch (PD10);
  - the LED blinking at 1 Hz (PB7), and the watchdog kick toggled every
    5 ms (PC11), as `ecu.c`;
  - the main relay following the ignition (PD5), and BOOST_DIS held high
    (PD14);
  - the metering valve on TIM20 CH4 (PE1) at 1 kHz, its duty an
    ExportedGlobal parameter, 0 % by default and limited to 0–100 %.

  The readings are named globals for STM32CubeIDE's Live Expressions.
  Scaling is `board.h`'s, at VDDA = 3.30 V.
- `ecu25kva_g474/ecu25kva_g474.ioc` is the CubeMX project:
  - LQFP100, the 8 MHz crystal giving 170 MHz, the HAL time base on TIM6
    (SysTick is Simulink's scheduler, TIM2 the crank's), LL drivers, no
    `main()`;
  - every injector gate, the EGR bridge and the buzzer relay start low,
    BOOST_DIS high, and the dead-battery pull-downs are disabled.
- `test_mcu_g474.m` runs 35 checks, and all pass:
  - the model compiles;
  - each of the 10 chip blocks has its pin, ADC channel or timer set up
    for it in the `.ioc`;
  - the clock and PWM arithmetic (1000.012 Hz, as `board.h`);
  - the safe pin levels;
  - the logic simulated in a plain harness (volts, LED, a falling edge
    every 10 ms, relay, duty limits);
  - its C has no `double`.
- `docs/mcu-model-guide.md` (`docs/pdf/00c5-mcu.pdf`, and in the bible)
  explains the model and lists fifteen points to note.

**Not yet done: generating the board model's code.** The blockset's
first step stops: "GNU Tools for STM32, CMSIS, CMSIS-DSP tool is not
installed or registered ... run stm32setup". The owner installs these
once:
- `stm32setup`: GNU Tools for STM32 13.2.1, CMSIS and CMSIS-DSP, under
  Arm's licence;
- STM32CubeMX 6.12.0, the version this blockset requires, from st.com
  with an ST sign-in. STM32CubeIDE 2.3.0 is installed but no longer
  contains CubeMX;
- STM32CubeProgrammer, to flash.

Then `test_mcu_g474` generates the whole program.

**The `.ioc` is unconfirmed until CubeMX opens it.** It was written from
ST's own example projects in the blockset (84 of them) and from
`board.h`. Every key has the form of one in those examples (ADC2's and
ADC3's as ADC1's), except:
- `TIM20.Prescaler` and `TIM20.Period`, keys none of them has;
- the values `ADC_SAMPLETIME_640CYCLES_5`, `S_TIM20_CH4` and
  `board=custom`, which none of them uses.

These are written from knowledge of CubeMX. The guide lists what to
check in CubeMX before the first build.

**Found while building:**
- When the ADC block polls, it returns only the last conversion of a
  sequence (`stm_adc_ll.c`). Hence one channel per ADC here. The ECU
  firmware's DMA scans are not affected.
- The blockset refuses a project whose HAL time base is SysTick, or
  whose init functions are `static` or not generated.
- CubeMX keeps a project in a folder of its own name and writes `Core/`
  and `Drivers/` there; these are now kept out of git.
- The TPS3850's window makes a fast kick as fatal as none: toggling every
  1 ms would reset the board.
- The test's first version checked the blocks against the `.ioc` by
  looking for System-object blocks. The blockset's blocks are masked
  subsystems, so it found none and passed with nothing checked. It now
  finds them by mask type, checks all 10, and fails if the count is not
  10. Made to fail on purpose (PB7 set as an input in the `.ioc`), it
  reported exactly that block.

Nothing in the ECU firmware, its models or its tests changes. The
`verify.sh` gate is unchanged: this model is not part of the flashed
build.

---

## 65. Work Step 1's diagnosis section brought up to date (17 December)

§63 found that `docs/work-step-1.md` §6 (25 November) predated §59–60;
the owner asked for it to be updated. It now has the code's values,
each checked in the C (`diag.c`, `safety.c`, `safety.h`, `sensors.h`,
`ecu.h`, `ecu.c`):
- 18 diagnoses, not 14, each marked whether it stops the set. The new
  ones are 190/1, 158/0, 158/1 and 970/31.
- 190/16 and 190/8 at 4 s; 100/2 at 0.5 s and only before cranking; the
  underspeed warning at 4 s.
- Everything heals at once except the EGR checks and the coolant level.
- The extra debounce for the sensors whose faults stop the set:
  coolant and oil 2 s, rail 0.5 s.
- The stop switch among the trips. The boost-low guard runs while
  cranking or running, not only running.
- The 18-entry stops table.

Where each time comes from is stated from `diag.c`'s comments. The
model README's top diagram also said "14 x ecu_deb"; it is 18. Nothing
in the firmware, the models or the tests changes.

---

## 66. One model taught in full: the speed governor (17 December)

The owner asked for a Simulink model to be analysed and taught from the
basics: its objective and importance, the signal flow, how to build it,
every block, the mathematics, a numerical example, simulation, practical
use, code generation, and testing; then a summary, five engineering and
five interview questions, and text for a presentation, with nothing
assumed that the model does not show. No model came with the request;
asked which, the owner chose the governor, `ecu_gov`, as a PDF guide.

- **`docs/governor-model-guide.md`** (`docs/pdf/00c6-governor.pdf`, in
  the bible) follows the request's eleven sections and four endings.
  Where the model cannot say (the gains on the engine, the assumed
  45 / 34 mg and 4 %, the execution time on the chip), it says so.
- **`model/explain_gov.m`** makes the guide's three pictures and checks
  its numbers, 32 checks: each worked-example number by hand against the
  model (bumpless start 30.251 mg, setpoint 450.5 then 950.5 rpm, 1500
  at 2.099 s; 45 mg without the ramp; a 10 rpm dip 39.02 mg, the limit
  at 0.299 s, the integral's clamp at 0.549 s, 39.98 mg on the first
  tick high; droop 1440 / 1470 rpm; idle 0.599 / 1.999 s); the model
  against `govern.c`'s arithmetic in single precision at every tick; a
  closed loop with the whole model's engine speed equations; and the C
  generated again, identical to `firmware/gen/ecu_gov` apart from the
  stamp lines, with no double precision. Made to fail on purpose (one
  hand number changed, the reference's P gain × 1.001): 4 checks failed
  and it ended in an error; restored byte for byte, all 32 pass. The
  test set-ups live in a temporary folder; nothing in `model/` or
  `firmware/` changes.
- The back-to-back test, rerun: the governor's generated C against
  `govern.c` over 2,000,000 ticks, largest difference 0.

**Found while building it:**
- The governor with only the engine's speed equations (no crank sensor,
  rail or injection) answers 20 kW exactly as the whole model does: dip
  to 1444.3 rpm 0.149 s after the step, back inside ±15 rpm in 0.385 s,
  1554.2 rpm on rejection (the whole model: 1444, 0.15 s, 0.38 s, 1554).
  In simulation the response is the governor's, the fuel's lag and the
  rotating mass.
- With the droop switch closed the dip is deeper, 1397.3 rpm: the drooped
  target falls as the fuel rises, so the error driving the fuel is
  smaller. Under 20 kW it settles at 1437.0 rpm, 3.7 % (of 1500) below
  its no-load 1492.8 rpm, as the droop scenario expects (4 ± 1 %).
- Without the integral's clamp, the 10 rpm example keeps full fuel for
  0.2 s after the speed has gone high; with it, the fuel falls on the
  first tick.

No firmware, model or test changed, so `verify.sh` was not rerun.

---

## 67. The microcontroller design taught, pin to program (17 December)

The owner asked for the whole MCU-based ECU design to be taught, as a
senior embedded engineer would: fundamentals, selection and
configuration, every pin, the circuits around the chip, the firmware, the
sensors, actuators and communications, timing, faults, the execution
sequence, testing, how firmware and hardware are kept matching, the
advanced topics; then a summary, a pin table, calculations, a flowchart,
a test procedure, the issues, twenty technical and fifteen interview
questions, presentation text and a glossary. Verified facts,
interpretations and recommendations were to be kept apart, missing
information named with the document or measurement that would settle it,
and nothing assumed that the files do not show.

- **`docs/mcu-design-guide.md`** (`docs/pdf/00c7-mcu-design.pdf`, in the
  bible) teaches the **STM32G474VET6**, the only chip with firmware; the
  S32K148 has none yet. Every statement that matters is labelled
  Verified (a named file, or a check run on 17 December), Interpretation,
  Recommendation or Missing.
- **`prototype/mcu_pin_table.py`** writes the guide's 100-row pin table
  from ST's XML (positions, names, types; AF numbers from the GPIO modes
  file), `stm32_pins.py`'s assignment and `board.h`'s ADC lists, with a
  firmware note per signal. It fails on an ADC pin converted twice, an
  analog signal not converted without saying so, a missing AF, a wrong
  row count or a signal with no note; `--check` compares the guide's
  copy between its markers. 56 signals, 14 supply pins, NRST, BOOT0 and
  28 unused pins.
- Checks run for it: `stm32_pins.py` ("56 signals, pin map sound"),
  `check_io.py` (46/46), `build.py --check` (all four images; "31 pins, 9
  AF numbers and the ADC channels agree with ST"), the pin table check.
  The application's size read from the ELF: `app_model` 52.6 KiB of flash
  (53 860 bytes from 0x08008000), 48.6 KiB of RAM, 47.1 KiB left for the
  stack; the bootloader 23.3 KiB of flash.

**Found while writing it** (the guide's section 13.2 lists them with
sources):

- **The schematic guide is out of date** (§2 table and §4.6): it says
  coolant, charge-air temperature and EGR position go through INA592
  amplifiers; since §33 they are dividers, as `check_io.py` confirms. And
  the layout guide's §4 still says "SGND_34 and SGND_36 are not ground";
  §33 tied them to ground (R633, R634). Not corrected here: reported.
- **The INA592 channels no longer reject the return wire's drop.** With
  the 0 Ω tie, their reference sits at the ECU end of a return that
  carries the sensors' supply current; the simulation's "394 times
  better" was made without that current. An interpretation: re-run
  `sensor_differential.cir` with the tie.
- **The bring-up's battery check (step 3.3) measures VBAT_MON on PB12,**
  which the firmware does not convert; the firmware's battery reading is
  PA0, the identical divider.
- **No injector fault reaches a DTC:** open coil and over-current are
  counters read by a debugger; `diag.h` has no injector diagnosis.
- **With DBANK clear nothing is saved:** `main` loads stored data only if
  `flash_dual_bank()`, and the loop clears every save request otherwise.
  The option bytes are recorded nowhere: read them at bring-up.
- **The prototype's MCU is rated to 85 °C** (spec §3); the production
  S32K148 was chosen at 125 °C.
- The STM32 build still lacks `-ffp-contract=off`, so clang may fuse a
  multiply and an add where the proof does not (recorded, §54's "the last
  bit on the chip"; status, optional).
- Already recorded and only gathered: the buzzer relay never driven;
  PE6, PE0, PB2, PD9, WDT_FAULT, PA1 and the barometer unused; the
  TPS3850's straps marked *OPEN*; the sensor curves assumed;
  `tick_max_cycles`, stack depth and start-up time unmeasured; the
  input thresholds simulated against the S32K148's, not the STM32's.

No firmware, model or test changed, so `verify.sh` was not rerun.

---

## 68. Two guides brought up to §33, and lists in the PDFs (17 December)

The owner asked for the two out-of-date documents found in §67 to be
corrected, and for the PDF builder to print lists properly.

**The schematic guide and the layout guide:**
- `docs/schematic-guide.md`, §2's input table: coolant temperature is an
  NTC with a 2.49k pull-up to 5V_SENSOR_A, then 100k/160k (§33); EGR
  position a potentiometer wiper on 100k/160k (§36); oil and boost
  pressure INA592, gain 1/2. Charge-air temperature (pin 79, PC1,
  `v_bts`, `ecu_sensaux`, J1939 IC1), added in §33, had no row: it has
  one now. §4.6 says the same, and that the returns 34 and 36 are tied to
  ground by R633 and R634.
- `docs/layout-guide.md` §4: "SGND_34 and SGND_36 are not ground" is now
  "tied to ground by the 0 Ω links R633 and R634, at the connector side",
  each still routed with its signal as a pair to its INA592 (U601 boost
  pressure, U604 oil pressure).
- Checked against the sheet's generator (`gen_sheet_sensors_analog.py`)
  and the schematic itself: R633 and R634 are the 0 Ω ties, U601 and U604
  the only INA592s; U602, U603 and U605 are gone.

**Lists in the PDFs.** GitHub starts a list straight after a line of
text ("**Found:**" then "- one"); Python-Markdown wants a blank line first
and otherwise prints the items as running text. 237 lists in 24 of the
bible's documents printed that way, two of them inside block quotes.
`build_pdf.py`'s new `list_breaks` supplies the blank line before
`markdown` runs, as CommonMark would read it: a bullet or a "1." at the
margin (after any "> "), only when its block has no list item yet, never
inside a code fence. Every document's HTML was compared before and after:
the words, in order, are identical in all 33 sources, as are the code
blocks, tables and quotes; the glued lists went from 237 to 0 and the
printed list items from 1330 to 2342. The schematic guide's PDF uses the
same function.

**Not changed:** lists nested with two spaces (349 sub-items in 12
documents) print as items of the outer list, because Python-Markdown
nests only at four. GitHub nests them. Reported, not fixed.

No firmware, model or test changed, so `verify.sh` was not rerun.

---

## 69. The 1 ms tick held to the production chip's budget (18 December)

The owner asked why production runs at 80 MHz and the prototype at
170 MHz. Each runs as fast as it may: the STM32G474's maximum is 170 MHz;
the S32K148 runs at 80 MHz in RUN mode, and its 112 MHz HSRUN mode is not
valid at the 125 °C grade an engine-bay ECU needs (memo 05, the
datasheet's ordering table). The job is light at either speed, and the
injection times come from hardware timers, not from the CPU's speed.

**What the difference does matter for.** Bring-up step 2 asked for
`tick_max_cycles` "well under 170000". A tick that passes that easily
could still overrun the production chip's 1 ms, which is 80 000 cycles at
80 MHz. The owner agreed to hold it to **about 40 000 cycles**, a 2×
margin on the production chip. Cycle counts carry over between the two
chips only roughly (different flash wait states and caches), so the
production board is measured again once its firmware exists. Now in
bring-up step 2 (both builds), `firmware/stm32/README.md`, the comment on
`tick_max_cycles` in `app_main.c` (a comment only), the MCU design guide
(§9.3, §12.2, §14.6, §14.10, §15 E) and status.

**Memo 05 corrected.** It said a 667 µs tooth is "~75,000 CPU cycles at
80 MHz"; that is the count at 112 MHz, and at 80 MHz it is ~53,000. It
also gave "~28 µs, >2000 cycles" for a tooth at 6000 rpm; 28 µs is one
crank degree there, and a tooth of a 60-wheel is ~167 µs, >13,000 cycles.
Its conclusion stands. Corrected in place, with a dated note.

---

## 70. The board model generates and compiles its program (22 December)

The owner installed STM32CubeMX and a GNU toolchain and asked for the
board model's test (§64) to be continued.

**What was installed, and what the blockset wanted.** The STM32
blockset finds its tools through a MATLAB preference group, `MW_STM32`,
that `stm32setup` writes; it held nothing, because the setup window had
not been completed. On disk:
- **STM32CubeMX 6.19.0**, a per-user install in
  `AppData\Local\Programs\STM32CubeMX`. The blockset asks for 6.12.0
  (`CubeMXReqVersion` in its `setup.xml`) but accepts 6.2.0 and up, with
  a warning (`validateToolsVersion`). STM32CubeMX2, installed earlier, is
  a different program that does not support the G4; STM32CubeIDE 2.x no
  longer contains CubeMX.
- **GCC 13.2.1** (Arm GNU Toolchain 13.2.Rel1), with CMSIS and
  CMSIS-DSP, from the Embedded Coder Support Package for ARM Cortex-M
  Processors. The blockset found CMSIS there by itself; the error
  narrowed to "GNU Tools for STM32 tool is not installed or registered".
- **STM32G4 firmware V1.6.3**, downloaded by CubeMX into
  `STM32Cube\Repository`, the blockset's default folder.

GCC and CubeMX were registered with the blockset's own methods, the ones
its setup screens call on **Validate**:
`GNUToolsForSTM32Extension.findSelectedArmGnuToolchainValidity`,
`setCustomToolchainLocation`, `setCustomToolchainAsDefault(true)`, and
`stm32Tools.updateSTM32CubeMXPath`. MATLAB re-reads its preference file
on every `setpref` (`prefutils('loadPrefs')`, no cache), so this was
safe with another MATLAB open; an earlier worry that it was not, was
wrong. STM32CubeProgrammer 2.17.0 is not installed: needed only to
flash.

**The `.ioc` path.** The build then stopped with "Unable to find the
STM32CubeMX project file". `stm32cube.iocParser` checks the path with
`exist()`, so the model's relative `ecu25kva_g474/ecu25kva_g474.ioc` is
resolved from MATLAB's current folder during the build, not from the
model's folder as `mdl_mcu_g474.m`'s comment said; the test builds in a
scratch folder. The test now gives the build the full path (the saved
model keeps the relative one); the comment and the guide say to build
with `model/mcu` as the current folder.

**The test misreported it.** It counted any message naming STM32CubeMX
as "the STM32 tools are not installed", so the path error printed as
NOT RUN. Only "not installed or registered" counts as NOT RUN now;
anything else fails.

**Result.** CubeMX 6.19.0 generated the chip set-up from the
hand-written `.ioc`, and the generated `main.c` has the intended clock
(HSE /2 ×85 /2, 170 MHz), ADCs (IN8, IN1, IN1, 640.5 cycles, synchronous
/4), TIM20 (prescaler 2, auto-reload 56665, PWM 1 on CH4, PE1 AF6),
pin levels (14 outputs low, BOOST_DIS high, dead-battery pull-ups off)
and TIM6 time base: the five settings no ST example had are confirmed.
Step 5 of the test now compiles too (build action **Build**, no flash):
GCC 13.2.1 builds `mcu_g474.elf`, 10 048 bytes of flash and 2 088 of
RAM (12 data, 2 076 bss). **37 checks, all pass.** One GCC warning,
`'rtb_u100' may be used uninitialized`, is a false alarm in the
generated code: the duty is set under `TID[1] == 0` and used under
`tmp`, set from the same condition earlier in the step.

CubeMX tidied the `.ioc` as it generated: the pin list reordered, defaults
added (`ADCx.master`, `ADCx.CommonPathInternal`, `RCC.LSE_VALUE`,
`NVIC.ForceEnableDMAVector`, `ProjectManager.CompilerLinker=GCC`), its
version 6.19.0 and the firmware V1.6.3 recorded, the init list led by
`SystemClock_Config`; nothing removed, none of our values changed (291
keys before, 300 after, the same 29 pins). That version is committed. It
records the firmware as `..\..\..\..\STM32Cube\Repository`, relative to
the `.ioc`.

Not changed: the ECU firmware, its models and tests, and `verify.sh`
(the board model is not part of the flashed build). The model files the
test rebuilds from the unchanged script were put back.

---

## Where these came from

Nothing here was found by reading the schematic. Each one surfaced when a
part number was chosen and its datasheet was checked against what the
drawing assumed — which is the same shape as every earlier finding in
this project: a document and an executable check disagreeing, with
nothing comparing them until someone did.
