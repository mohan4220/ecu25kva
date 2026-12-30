# Circuits and Simulink Models, Side by Side

Every signal in the ECU has two halves. A **circuit** on the board turns
something in the engine into a safe voltage for the chip, or turns the chip's
output into current for a valve. A **Simulink model** turns that voltage into
a value and decides what to do. This document puts each circuit beside the
model that uses it, with a few sentences on how they work together and why it
matters.

It goes with the learning plan ([learning-plan.md](learning-plan.md), whose
section 2 lists the same pairs as a table), the Simulink guide
([simulink-models-explained.md](simulink-models-explained.md)) and the
microcontroller guide ([microcontroller-explained.md](microcontroller-explained.md)).

**How to read the pictures**

- **The circuits are simplified.** Parts that protect the chip but do not
  change what the model sees (clamps, series resistors, filters, fuses) are
  left out. The full circuits are the KiCad sheets drawn by
  `hw/gen_sheet_*.py`.
- **Blue parts are numbers the software uses.** If a blue part changes on the
  board, the matching number in the firmware must change with it.
  `prototype/check_io.py` checks that they agree, every time `./verify.sh`
  runs.
- **The model pictures are the saved models** (`model/*.slx`), the same
  pictures as in the Simulink guide. For a Stateflow model the picture shows
  the chart inside it.

## The pairs at a glance

| # | What | Pins | Circuit | Model |
|---|---|---|---|---|
| 1 | Battery voltage | 04, 06 | 120k/10k divider | `ecu_diag` |
| 2 | Switch inputs | 71, 21, 14, 25, 23, 43 | transistor buffer | `ecu_wifg`, `ecu_deb` |
| 3 | Sensors | 33, 35 and others | pull-up and dividers | `ecu_sensors` |
| 4 | Crank and cam | 52, 74 (cam 46) | comparator | `ecu_crank` |
| 5 | Metering valve | 88 | low-side FET, 50 mΩ shunt | `ecu_rail`, `ecu_mucur` |
| 6 | Injectors | 03, 05; 73, 07, 29 | boost, high/low sides, 5 mΩ | `ecu_injdur`, `ecu_soi` |
| 7 | EGR valve | 59, 81 (position 37) | H-bridge, 20 mΩ shunt | `ecu_egrpos`, `ecu_egrg` |
| 8 | Main relay | 50, 71 | two low-side FETs | `ecu_relay` |
| 9 | Stop button | 25 | buffer and kill stage | `ecu_mode` |
| 10 | CAN to the DSE | 55, 77 (service 87, 86) | transceiver, split termination | `ecu_j1939` |
| 11 | Other models | – | – | `ecu_gov`, `ecu_safety`, … |

## One signal through every layer

![One input and one output through every layer](img/mcu/signal_path.png)

*One input (coolant temperature) and one output (the metering valve) through
every layer: the engine, the board, the chip, the chip layer, the boundary
`ecu_io`, and the models.*

## 1. Battery voltage

<img src="img/compare/battery.png" width="436" alt="Battery voltage divider">

*Circuit: pins 04 and 06 bring the battery in through the main relay; 120k and
10k divide it by 13, and 22 nF smooths it.*

<img src="img/models/ecu_diag.png" width="210" alt="ecu_diag as saved" style="float:right;margin:0 0 8pt 14pt">

*Model, right: `ecu_diag`, the 18 fault conditions. The battery voltage is one
of its 29 inputs.*

**How it works.** The divider fits anything up to about 43 V into the chip's
3.3 V range: 14 V on the battery reads as 1.08 V. The chip layer multiplies
back by 13, and `ecu_diag` compares the result with its limits: above 15.0 V,
or below 9.5 V while running, for 10 s sets a battery fault (SPN 168).

**Why it matters.** A low battery is the first suspect when the engine will
not crank, and a high one points at the alternator. The same voltage feeds the
metering valve's first guess in `ecu_mucur`, so a wrong divider would upset
fuel control as well as the warnings.

**The number they share:** 10/130 (`G_VBAT` in `firmware/stm32/board.h`),
which is the 120k and 10k on the board.

<div style="clear:both"></div>

## 2. Switch inputs

<img src="img/mcu/switch_input.png" width="600" alt="Switch input buffer">

*Circuit: one transistor buffer design serves all six switch inputs (from the
microcontroller guide, section 4.2).*

![ecu_wifg chart](img/models/ecu_wifg_chart.png)

*Model: `ecu_wifg`, the water-in-fuel chart for pin 21.*

**How it works.** The buffer turns 12 V, or a contact to ground, into a clean
0 or 3.3 V for the chip, and its RC (about 15 ms) smooths contact bounce. The
chip layer turns every pin into 1 = active, whichever way the switch works.
The models then add time: `ecu_wifg` reports water only after 2 s without a
break and clears it after 2 s dry, and `ecu_deb` does the same job for each
fault.

**Why it matters.** A water sensor in a vibrating fuel filter flickers.
Without the circuit's smoothing and the model's 2 s wait, the panel would show
a warning that comes and goes, and people soon ignore a warning that does
that.

**The number they share:** the meaning of 1. An active 12 V input reads low
at the chip and a closed contact reads high; the chip layer evens that out, so
every model sees 1 = active.

## 3. Sensors: coolant temperature and rail pressure

<img src="img/compare/ntc.png" width="532" alt="Coolant temperature circuit">

*Circuit: coolant temperature. A 2.49k pull-up from the 5 V sensor supply and
the NTC thermistor in the engine form a divider; 100k and 160k scale it for
the chip.*

<img src="img/compare/rail.png" width="537" alt="Rail pressure circuit">

*Circuit: rail pressure. The sensor gives 0.5 to 4.5 V from its 5 V supply;
10k and 16k scale it for the chip. Coolant, EGR position and charge-air
temperature use the same 16/26 ratio; oil and boost pressure go through a
difference amplifier (gain 1/2) instead.*

![ecu_sensors as saved](img/models/ecu_sensors.png)

*Model: `ecu_sensors`, five sensor voltages into engine values, with a range
check on each.*

**How it works.** The chip layer divides each reading by its circuit's gain
(16/26 for these two) to get the volts at the connector pin. `ecu_sensors` corrects them for the measured 5 V
supply, then converts: rail pressure is a straight line from 0.5 V (0 bar) to
4.5 V (1800 bar), and the coolant's resistance is worked out from the 2.49k
pull-up and the 260k divider, then looked up in Bosch's table of resistance
against temperature.

**Why it matters.** The 0.5 to 4.5 V working range leaves room at both ends,
and a broken wire or a short pushes the voltage outside it. That is how the
model tells a real reading from a wiring fault: above 4.8 V, or below 0.2 V
(0.1 V for coolant), for 100 ms is a fault, and the model holds a safe value
(1000 bar, 90 °C) instead of acting on a false one.

**The numbers they share:** 16/26 (`G_RATIO`), and the 2.49k pull-up and 260k
divider written into `ecu_sensors`.

## 4. Crank and cam

<img src="img/compare/crank.png" width="675" alt="Crank sensor comparator">

*Circuit: the crank sensor is a coil on pins 52 and 74. A comparator turns its
AC wave into clean square edges for a chip timer.*

![ecu_crank as saved](img/models/ecu_crank.png)

*Model: `ecu_crank`, the 60-2 decoder. It runs on each edge, not every
millisecond.*

**How it works.** Every tooth of the 60-2 wheel makes one edge at the
comparator, and the chip's timer stamps its time in microseconds. `ecu_crank`
compares each tooth's time with the last: a tooth more than 1.5 times longer
is the gap where 2 teeth are missing, and two gaps exactly 58 teeth apart mean
it is in sync. The cam input (pin 46) then tells it which of the two crank
turns it is in.

**Why it matters.** Speed and engine position come from here, and without
sync the ECU does not inject. The coil gives only about 2 V while cranking, so
the comparator's ±0.2 V window must be small enough to switch on a weak signal
but big enough that noise cannot add teeth. Extra or missing teeth put the gap
in the wrong place, and the decoder drops sync.

**The numbers they share:** the edge time in microseconds (TIM2 capture), and
the wheel: 60 positions, 2 teeth missing (`CRANK_TEETH` 60).

## 5. Metering valve

<img src="img/compare/metering.png" width="554" alt="Metering valve driver">

*Circuit: the valve's coil sits between the main-relay line and pin 88. A
low-side FET switches pin 88 to ground at 1 kHz, and a 50 mΩ shunt with an
INA181 measures the current.*

![ecu_mucur as saved](img/models/ecu_mucur.png)

*Model: `ecu_mucur`, the valve's current loop. `ecu_rail`, above it, decides
how much current.*

**How it works.** `ecu_rail` compares the rail pressure with its target and
asks for a valve current. `ecu_mucur` turns that into a PWM duty: a first
guess from Ohm's law and the battery voltage, then a correction from the
measured current. The chip's TIM20 makes the PWM and samples the shunt in the
middle of each on-time.

**Why it matters.** The metering valve sets how much fuel reaches the
high-pressure pump, so it sets the rail pressure: no valve control, no
injection pressure. Measuring the current, not just setting a duty, keeps the
valve right as the coil warms up and its resistance changes.

**The numbers they share:** 50 mΩ × 20 = 1 V per amp (`A_PER_V_MU` 1), and the
full-scale current, 1.8 A (`MU_I_FULL`).

## 6. Injectors

<img src="img/compare/injector.png" width="688" alt="Injector bank driver">

*Circuit: one bank. The injector coil sits between pin 03 (the bank's high
side) and pin 73 (its own low side). The high side takes about 100 V from the
boost converter to open the injector, then the battery to hold it; a 5 mΩ
shunt measures the current.*

![ecu_injdur as saved](img/models/ecu_injdur.png)

*Model: `ecu_injdur`: the fuel quantity and the rail pressure give the
energising time.*

**How it works.** `ecu_injdur` decides how long: 323 µs of dead time plus
fuel ÷ (0.00191 × √rail pressure), so 20 mg at 1000 bar is 654 µs, and
`ecu_soi` decides when. The hand-written injector stage (`inj_logic.c`) then
drives the circuit for exactly that time: 100 V up to an 18 A peak, then the
battery switched on and off to hold 9 to 11 A, watching the shunt throughout.

**Why it matters.** The injector must be switched to the microsecond, which is
why its stage stays hand-written C while the models run in the 1 ms tick. The
high voltage opens the needle fast and the same way every time, so the time
the model computes turns into the same amount of fuel.

**The numbers they share:** the energising time in microseconds (`dur_us`).
The shunt's 0.1 V per amp (`A_PER_V_INJ` 10) is used by the hand-written
stage, not by a model.

## 7. EGR valve

<img src="img/compare/egr.png" width="688" alt="EGR H-bridge">

*Circuit: an H-bridge of four FETs (drawn as switches) drives the EGR valve's
motor on pins 59 and 81 in either direction; a 20 mΩ shunt measures the motor
current.*

![ecu_egrg chart](img/models/ecu_egrg_chart.png)

*Model: `ecu_egrg`, the stall guard, inside its chart: NORMAL, COAST and
LOCKED.*

**How it works.** `ecu_egrpos` moves the valve to its target with a PID
controller whose output runs from −0.95 to +0.95: plus drives leg A and opens
the valve, minus drives leg B and closes it, and the chip turns the size into
PWM on TIM1. `ecu_egrg` watches the motor current from the shunt: above 5 A
for 1.5 s means the valve is stuck, so it coasts for 5 s and tries again, and
locks the motor off after the third stall.

**Why it matters.** A stuck valve with full current on it would burn out its
motor or the bridge. Coast, with all four switches off, is the safe state: the
valve's spring closes it. (The EGR target table is all zeros today, so the
controller always coasts; Simulink guide, A4.)

**The numbers they share:** 20 mΩ × 20 = 0.4 V per amp (`A_PER_V_EGR`, 2.5 A
per volt), and the sign of the duty, which picks the leg.

## 8. Main relay

<img src="img/compare/relay.png" width="688" alt="Main relay drivers">

*Circuit: the main relay's coil is in the harness, between terminal 30 and
pin 50. Two FETs can pull pin 50 low: one from the ignition (pin 71), one from
the chip.*

![ecu_relay chart](img/models/ecu_relay_chart.png)

*Model: `ecu_relay`, inside its chart: OFF, HELD and AFTER_RUN.*

**How it works.** The ECU has no permanent battery feed: the relay's contact
feeds pins 04 and 06. With the key on, the ignition FET closes the relay in
hardware, the board powers up, and `ecu_relay` goes to HELD and sets
`relay` = 1, which turns on the chip's FET. With the key off, the ignition FET
lets go but the chip's FET keeps the relay closed (AFTER_RUN) until the engine
has stopped and the data is saved, or for 60 s at most.

**Why it matters.** Without the after-run, turning the key off would cut the
ECU's power at once: no orderly stop and no saved fault memory. The 60 s limit
means a software fault can never keep the relay, and the battery drain, on for
good.

**The number they share:** `relay` = 1 → the RLY_MAIN pin high → the chip's
FET on.

## 9. Stop button

<img src="img/compare/stop.png" width="532" alt="Stop button paths">

*Circuit (block diagram): the stop button on pin 25 goes two ways, to the chip
and to a hardware kill stage.*

![ecu_mode chart](img/models/ecu_mode_chart.png)

*Model: `ecu_mode`, the engine's main state machine: OFF, WAIT, CRANK, RUN and
SHUTDOWN.*

**How it works.** Pressing the button closes pin 25 to ground. In hardware,
the kill stage raises GATE_KILL, which switches every injector, metering and
EGR gate off. In software, the firmware trips on the stop switch and sends
`ecu_mode` command 4, which takes it to SHUTDOWN from any state. SHUTDOWN is
left only after the ignition has been off, with the engine stopped, for at
least 500 ms.

**Why it matters.** A stop must work even when the software does not. The
hardware path does not depend on the chip at all, and the software path makes
sure the engine cannot restart until someone cycles the key.

**The numbers they share:** the stop switch as 1 = pressed (`stop_sw`), and
command 4 = shut down.

## 10. CAN to the DSE controller

<img src="img/compare/can.png" width="457" alt="CAN transceiver and termination">

*Circuit: the TCAN1042 transceiver joins the chip's CAN controller to the bus
on pins 55 (CAN H) and 77 (CAN L), with split termination.*

<img src="img/models/ecu_j1939.png" width="370" alt="ecu_j1939 as saved">

*Model: `ecu_j1939`: engine values packed into the 8-byte messages the DSE
controller reads.*

**How it works.** `ecu_j1939` packs each value in J1939's units: speed in
steps of 0.125 rpm (1500 rpm is 12000), coolant temperature + 40, oil pressure
in 4 kPa steps, and 254 for a faulty sensor. The chip's FDCAN1 sends the bytes
at 250 kbit/s, and the transceiver turns them into the two-wire signal the
DSE4522 reads.

**Why it matters.** The DSE controller learns the engine's speed,
temperatures, pressures and faults only from these messages. The termination
keeps the signal clean: without 120 Ω at each end of the bus, the signal
reflects and messages are lost.

**The numbers they share:** 250 kbit/s, and the byte layout of each message
(for example, EEC1 bytes 4 and 5 carry the speed).

## 11. Models with no circuit of their own

![ecu_gov as saved](img/models/ecu_gov.png)

*Model: `ecu_gov`, the speed governor.*

Some models work only on values that other models made, so no circuit sits
beside them. The most important is `ecu_gov`, which holds the engine at
1500 rpm by changing the fuel quantity, using the speed from `ecu_crank`.
Others are `ecu_safety` (stop now: overspeed above 1650 rpm, crank lost, or
ignition off), `ecu_railset` and `ecu_soi` (the rail pressure target and the
injection timing, from tables), and `ecu_lamps` (which faults stop the engine).

Their inputs still come from circuits, two steps back. A wrong divider or
shunt upsets these models too, which is why `check_io.py` checks every blue
number.

*Pictures: circuits drawn by `docs/draw_compare.py` from `hw/gen_sheet_*.py`
and `board.h`; models as saved, printed from MATLAB; switch input and signal
path from the microcontroller guide.*
