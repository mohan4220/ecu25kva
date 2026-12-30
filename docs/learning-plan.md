# Learning Plan: The 25 kVA ECU in Two Weeks

**For the owner, 25 December 2026: learn what has been built, from the
ground up, and present it.**

Each part of the ECU is taught the same way:

- **why it matters**;
- **how it works**;
- **its circuit** on the board;
- **its Simulink model**;
- **the parallel between the two**: the number or idea they share.

Every fact here is taken from the project's files, which are named so you
can open them. Nothing in the project was changed to write this plan.

---

## How to use this plan

- **14 days, about 3–4 hours a day.** Each day has the same five steps:

| Step | Time | What |
|---|---|---|
| 1. Learn | 45 min | the day's points below |
| 2. Read | 60 min | the named documents (all in `docs/pdf/ECU-Bible.pdf`) |
| 3. Do | 60 min | the hands-on exercise: open the circuit, open the model, run the check |
| 4. Note | 20 min | write the day's "points to note" in your own words, on one page |
| 5. Check | 15 min | answer the three questions without looking. If you can't, re-read |

- **Days 7 and 14 are review days.** Day 7 ends with a 10-minute practice
  talk; day 14 is the full rehearsal.
- **The dates assume you start on Saturday 26 December** and present on
  Friday 8 January. If you start today, everything moves a day earlier.
- **Keep one notebook.** By day 14 its 14 pages are your speaker notes.

---

## 1. The whole ECU on one page

**What it is.** An engine control unit for a KOEL 25 kVA diesel generating
set: a three-cylinder common-rail engine (3GK550ETA4SR1) at 1500 rpm. It
does what the Bosch MD1CS162 does on this engine, and it uses the same
94-way connector and pins (Bosch terminal diagram 0 462 YU4 15D). The
panel controller is a DSE4522; it starts and stops the set and talks to
the ECU over CAN.

**The three layers.** Every signal passes through all three:

```
  ENGINE          CIRCUITS (the board)       CHIP (STM32G474)      FIRMWARE + MODELS
  --------        --------------------       ----------------      -----------------
  sensor  volts -> protect, scale, filter -> ADC / timer input  -> convert, decide
  actuator      <- drive, measure current <- PWM / timer output <- command
  DSE / tester  <- CAN transceiver        <- FDCAN              <- J1939 / UDS messages
```

**The flow of one engine cycle:**

```
  crank 52/74 -> VR comparator -> timer --+
  cam 46      -> Hall divider  -> timer --+-> ecu_crank -> speed, angle
                                          |
  rail 35, oil 80, boost 41,              |
  coolant 33, air 79, EGR 37 -> scaling -> ADC -> ecu_sensors -> bar, kPa, degC
                                          |
  switches 71 25 23 43 21 14 -> buffers -> GPIO -> ecu_mode, ecu_diag
                                          v
               ecu_mode (OFF/WAIT/CRANK/RUN/SHUTDOWN), ecu_safety, ecu_gov
                                          |  fuel in mg per stroke
          +-------------------+-----------+-----------+----------------+
          v                   v                       v                v
   ecu_soi, ecu_injdur   ecu_railset, ecu_rail,   ecu_egrtgt,     ecu_diag, ecu_deb,
   + injector stage (C)  ecu_mucur               ecu_egrpos       ecu_lamps, ecu_j1939
          |                   |                       |                |
   boost + battery FETs  low-side PWM 1 kHz       H-bridge         CAN 250 kbit/s
   injectors 03/05,      metering valve 88        EGR 59/81        DSE, pins 55/77
   73/29/07
```

**The numbers to know by heart:**

| What | Number |
|---|---|
| ECU pins used | 46 (of 94) |
| Prototype chip | STM32G474VET6: Arm Cortex-M4F, 170 MHz, 512 KiB flash, 128 KiB RAM |
| Production chip | NXP S32K148: Cortex-M4F, 80 MHz, 125 °C grade; schematic only, no firmware yet |
| Circuit blocks simulated | 28 (`sim/run_sim.py`) |
| Simulink component models | 27, each proven bit-exact against hand-written C |
| Engine scenarios | 19 (`firmware/sim/run_sil.py`) |
| Board checks | 46 I/O agreements (`check_io.py`), 26 prototype board tests |
| Documents | 35 in the bible, 705 pages |

---

## 2. The parallel: circuit and model, side by side

**The idea in one sentence.** The circuit turns a physical quantity into
volts the chip can read safely; the model turns those volts back into the
physical quantity and decides what to do. The two must share the same
numbers, and `prototype/check_io.py` checks that they do, on every
`./verify.sh`.

| Part | Pins | Circuit (`sim/blocks/…cir`) | Model(s) | What ties them together | Why it matters |
|---|---|---|---|---|---|
| Power and protection | 04, 06, 01/02 | `reverse_battery`, `transient_clamp`, `load_dump`, `negative_pulses`, `emi_filter`, `feed_emi`, `buck_preregulator`, `power_path`, `sensor_rail`, `mcu_pdn` | `ecu_diag` (battery 15.0 / 9.5 V, ECU voltage 15 / 10 V) | the battery divider 120k/10k (`G_VBAT`): the circuit survives a transient in microseconds; the model judges the battery over seconds | a genset battery sees load dumps and cranking dips |
| Watchdog | — | `supervisor` | none: a hand-written kick every 10 ms | the kick stops if the 1 ms task or the background stops; the supervisor then cuts every gate | a hung chip must never leave an injector on |
| Main relay and wake | 71, 50 | `main_relay`, `relay_driver`, `discrete_input` | `ecu_relay`, `ecu_mode` | pin 71 closes the relay in hardware before the chip runs; the model holds it after ignition off (after-run) to save data | the ECU powers itself, and saves before it lets go |
| Rail pressure | 35 (supply 32, return 08) | `sensor_ratiometric`, `sensor_rail` | `ecu_sensors` | 10k/16k (`G_RATIO` 16/26); 0.5–4.5 V = 0–1800 bar; divided by the measured 5 V | the fuel-pressure loop runs on it; out of range stops the set in 0.5 s |
| Oil and boost pressure | 80 (39, 36); 41 (11, 34) | `sensor_differential` | `ecu_sensors` | INA592, gain ½ (`G_DIFF` 0.5); returns 34/36 tied to ground (R633/R634) | oil pressure protects the engine through the DSE |
| Coolant and charge-air temperature | 33, 79 (return 34) | `ntc_frontend` | `ecu_sensors`, `ecu_sensaux` | 2.49k pull-up and 100k/160k (`NTC_PULLUP`, `NTC_LOAD`); Bosch's NTC table; open reads 4.95 V, a fault | coolant 100 / 104 °C is the ECU's own protection (the DSE is set at 150 / 200) |
| Switches | 71, 25, 23, 43, 21, 14 | `discrete_input` | `ecu_mode`, `ecu_wifg`, `ecu_diag`, `ecu_deb` | an NPN buffer inverts the level, so the firmware reads `!pin_get` for the active-high inputs | ignition, stop, droop, coolant level, water in fuel |
| Stop switch | 25 | `stop_kill` | `ecu_safety`, `ecu_mode` | two independent paths: the hardware cuts the gates, the firmware trips and latches | the engine stops even if the firmware has crashed |
| Crank speed | 52 / 74 (shield 30) | `vr_conditioner` | `ecu_crank`, `ecu_crankrd`, `ecu_spdst` | a zero-cross comparator with ±0.2 V hysteresis gives one edge per tooth; 60-2 wheel, 6° per tooth, the gap marks the revolution | every injection is timed from it |
| Cam phase | 46 (45, 44) | `cam_frontend` | `ecu_crank` (cam learning) | open-collector pulled up, 10k/16k, falling edge | tells which of the two revolutions is the firing one |
| Speed governor | (fuel) | none of its own | `ecu_gov`, `ecu_underg`, `ecu_safety` | its output, mg of fuel, becomes injector time in `ecu_injdur` | holds 1500 rpm under load |
| Fuel metering (rail control) | 88 | `metering_unit_pwm` | `ecu_railset`, `ecu_rail`, `ecu_mucur`, `ecu_musup`, `ecu_muclose` | 50 mΩ shunt × INA181 gain 20 = 1 A per volt (`A_PER_V_MU`); PWM 1 kHz, current sampled mid on-time | rail pressure sets how much fuel each injection delivers |
| Injection | 03/05, 73/29/07 | `injector_boost`, `injector_turnoff`, `boost_converter`, `boost_ovp` | `ecu_soi`, `ecu_injdur`, `ecu_boostg`, `ecu_boostm`, and a hand-written injector stage | about 100 V boost to open the injector fast; the rail monitor divider (`G_BOOST_MON`) feeds the 106 V trip | the timing is in microseconds, so that stage stays hand-written C |
| EGR valve | 59/81; position 37 (15, 36) | `egr_hbridge` | `ecu_egrtgt`, `ecu_egrpos`, `ecu_egrg` | 20 mΩ shunt = 2.5 A per volt; stall at 5 A for 1.5 s; position pot on 100k/160k | emissions; the target table is zeros until the emissions calibration |
| Faults and lamps | — | — | `ecu_diag`, `ecu_deb`, `ecu_lamps` | 18 conditions → debounce → red + Protect → the DSE stops the set | follows KOEL's DSM sheet |
| Communication | 55/77, 87/86 | `can_termination` | `ecu_j1939`, plus hand-written UDS and bootloader | split 60 + 60 Ω termination; messages every 20 ms, 500 ms, 1 s, 10 s | the DSE gets speed and data; KOEL's tester reads and clears faults |

---

## 3. The fourteen days

### Week 1: the machine, the board and the inputs

#### Day 1 (Sat 26 Dec): The big picture

**Goal:** explain in two minutes what the ECU is, what it controls and
how the project is organised.

- **Why it matters:** every later day hangs on this map.
- **How it works:**
    - the genset runs at 1500 rpm for 50 Hz;
    - the ECU meters the fuel to hold that speed, and protects the engine;
    - the DSE starts and stops the set and shows the ECU's data;
    - common rail: a pump fills a high-pressure rail (its sensor reads up
      to 1800 bar), the metering valve controls the pressure, and the
      injectors open for a precisely timed moment, measured in
      microseconds.
- **How the project is organised:**
    - `hw/` and `prototype/`: the boards;
    - `sim/`: the circuit simulations;
    - `firmware/core`: the engine logic, hand-written;
    - `firmware/gen`: the same logic generated from the models;
    - `firmware/stm32`: the chip layer;
    - `model/`: the Simulink models;
    - `docs/`: everything written, collected in the bible.
- **Read:**
    - `docs/status.md`: "At a glance";
    - `docs/work-step-1.md`: how the ECU works;
    - the field handbook (`docs/handbook/index.html`): the machine.
- **Do:**
    - open `docs/pdf/ECU-Bible.pdf` and read its contents page;
    - run `./verify.sh` in Git Bash from the repository and watch each
      step pass.
- **Points to note:**
    - Bosch's terminal diagram is the reference: where any other document
      disagrees, Bosch's drawing wins;
    - the flashed firmware is the one generated from the models
      (`app_model`);
    - nothing has run on real hardware yet: the prototype board is ready
      to order.
- **Check yourself:**
    1. What three things does the ECU control?
    2. What does the DSE do, and how does it talk to the ECU?
    3. What is in `firmware/core` and what is in `firmware/gen`?

#### Day 2 (Sun 27 Dec): Power, protection and the watchdog

**Goal:** explain how the board gets power, survives the battery's abuse
and makes itself safe if the chip hangs.

- **Why it matters:** an ECU that resets during a load dump stops the
  engine; one that hangs with an injector on can wreck it.
- **How it works:**
    - the main relay feeds pins 04/06;
    - reverse-battery FET → transient clamp → EMI filter → buck regulator
      to 5 V → LDO to 3.3 V → sensor supplies;
    - the supervisor (TPS3850) needs a kick every 10 ms, and cuts every
      gate if it stops.
- **Circuit** (`sim/blocks`):
    - `reverse_battery`, `transient_clamp` (ISO 7637-2 pulse 2a),
      `load_dump` (pulse 5b, 40 V), `negative_pulses` (pulses 1 and 3a);
    - `emi_filter`, `feed_emi`, `buck_preregulator`, `power_path`,
      `sensor_rail`, `mcu_pdn`, `supervisor`.
- **Model:** `ecu_diag`'s battery and ECU-voltage checks:
    - above 15 V for 5 s: 158/0, red;
    - below 10 V while running: 158/1, red;
    - 15.0 / 9.5 V for 10 s: 168/16 and 168/18, amber.
- **The parallel:** the circuit handles events in microseconds; the
  model sees the same battery through the 120k/10k divider and judges it
  over seconds. Neither does the other's job.
- **Read:**
    - the circuit reference (`docs/handbook/circuits.html`): the power
      blocks;
    - `docs/status.md` §1.1 and §1.7 (the six failing corners, and what
      each one bought);
    - memo 11 (supervisor and fail-safe outputs).
- **Do:**
    - `.venv/Scripts/python.exe sim/run_sim.py load_dump`, then
      `negative_pulses`;
    - read why each passes.
- **Points to note:**
    - every corner (−40 / +125 °C, tolerances) is simulated, not only the
      nominal;
    - six blocks failed at a corner and were fixed by specifying a part,
      never by loosening a check;
    - the watchdog's gate kill is hardware: it works with the chip dead.
- **Check yourself:**
    1. What is a load dump, and which block proves we survive it?
    2. What happens if the firmware stops kicking the watchdog?
    3. Which model watches the battery, and with what limits?

#### Day 3 (Mon 28 Dec): The microcontroller

**Goal:** explain the chip, why it was chosen, and how its pins, clocks
and peripherals serve the engine.

- **Why it matters:** the chip is where circuit meets software; every pin
  has one job.
- **How it works:**
    - a 1 ms task runs the engine logic;
    - the crank-tooth interrupt and hardware timers time the injections
      to the microsecond;
    - the ADCs read the sensors;
    - TIM20 makes the metering PWM, and FDCAN does the CAN.
- **The two chips:**
    - the prototype STM32G474 at 170 MHz;
    - the production S32K148 at 80 MHz (its 112 MHz mode is not allowed at
      the 125 °C grade);
    - so the 1 ms tick is held to about 40 000 cycles, half of the
      production chip's budget.
- **Circuit:** the MCU sheet: clock crystal 8 MHz → PLL 170 MHz,
  decoupling (`mcu_pdn`), SWD, USB-C (data only).
- **Model:** `model/mcu/mcu_g474.slx`, the chip itself in Simulink:
    - ADCs, pins, the TIM20 PWM and the watchdog kick;
    - it generates a whole bring-up program through STM32CubeMX
      (37 checks pass).
- **The parallel:**
    - `board.h` lists every pin and ADC channel;
    - `prototype/mcu_pin_table.py` checks it against ST's own pin data;
    - the board model uses the same pins, in blocks.
- **Read:** `docs/mcu-design-guide.md`:
    - sections 1–3 (the chip, its configuration, every pin);
    - section 9.3 (the tick budget).
- **Do:**
    - `.venv/Scripts/python.exe prototype/mcu_pin_table.py --check`;
    - open `model/mcu/mcu_g474.slx` and find the ADC and PWM blocks.
- **Points to note:**
    - the prototype's chip is an 85 °C part: bench only, or fit the 125 °C
      grade;
    - every output is active high, so all-low is the safe state;
    - the board model is a separate bring-up program, not the ECU
      firmware.
- **Check yourself:**
    1. Why does production run at 80 MHz and the prototype at 170 MHz?
    2. What runs every 1 ms, and what runs on each crank tooth?
    3. What is the safe state of the outputs, and why?

#### Day 4 (Tue 29 Dec): The analog sensors

**Goal:** follow a sensor from the engine to a number in the model, for
all three front-end types.

- **Why it matters:** rail pressure, oil pressure and coolant temperature
  decide whether the engine runs or stops.
- **How it works:**
    - **ratiometric** sensors (rail, EGR position): a divider into the ADC,
      divided by the measured 5 V;
    - **differential** sensors (oil, boost): an INA592 measures the signal
      against the sensor's own ground, so ground offsets on the shared
      return cancel;
    - **NTC** sensors (coolant, charge-air): a 2.49k pull-up makes a
      voltage from the resistance, and Bosch's table gives the
      temperature.
- **Circuit:** `sensor_ratiometric`, `sensor_differential`,
  `ntc_frontend`, `sensor_rail`.
- **Model:** `ecu_sensors` (coolant, oil, rail, boost, EGR position) and
  `ecu_sensaux` (charge-air):
    - volts → units, with the 5 V correction and end-of-line trims;
    - below 0.2 V (0.1 V for an NTC) is FMI 4, above 4.8 V is FMI 3, each
      after 100 ms.
- **The parallel:**
    - each circuit's divider ratio is a constant in the model;
    - the circuit's failure (open = 0 V, or 4.95 V for an NTC) is exactly
      what the model's range check catches;
    - the model README's table, "The models and the schematic", lists each
      pair.
- **Read:**
    - `docs/simulink-input-guide.md`: one input traced through each part;
    - the sensor reference (`docs/handbook/sensors.html`);
    - memo 09 (resistive sensor front ends).
- **Do:**
    - in MATLAB, `cd model` then `trace_input('coolant')`, and read every
      panel;
    - run `sim/run_sim.py sensor` and `ntc`.
- **Points to note:**
    - a failed coolant, oil or rail sensor stops the set (red + Protect,
      after 2 s, 2 s and 0.5 s), as KOEL's DSM sheet requires;
    - the INA592 is there because pins 34 and 36 are shared returns;
    - the coolant table was corrected from a formula that read 2.8 °C high
      at 100 °C.
- **Check yourself:**
    1. Why do oil and boost use a difference amplifier?
    2. What does an open coolant sensor read, and what follows?
    3. Where in the model is the divider ratio, and who checks it matches
       the board?

#### Day 5 (Wed 30 Dec): Switches and the stop path

**Goal:** explain each switch input, its polarity, and the two
independent stop paths.

- **Why it matters:** the stop switch is the operator's emergency stop;
  the others change how the engine runs or warn.
- **How it works:**
    - active-high inputs (71 ignition, 21 water in fuel) carry 12 V when
      active;
    - contact-to-ground inputs (25 stop, 23 droop, 43 coolant level, 14
      diagnosis request) have a 10k pull-up to 5 V;
    - every input goes through an NPN buffer, which inverts the level.
- **What each does:**

| Pin | When active | What the ECU does |
|---|---|---|
| 71 | 12 V | ignition on |
| 25 | grounded | stop at once, latched; held 2.5 s: 970/31 |
| 23 | grounded | 4 % droop |
| 43 | open | coolant low: 111/18 after 5 s |
| 21 | 12 V | water in fuel: 97/31 after 2 s |
| 14 | grounded | read, no function yet |

- **Circuit:** `discrete_input`, `stop_kill`.
- **Model:** `ecu_mode` (Stateflow), `ecu_safety`, `ecu_wifg`, `ecu_diag`,
  `ecu_deb`.
- **The parallel:**
    - the buffer's inversion is in the firmware as `!pin_get`;
    - the circuit's RC filter and the firmware's debounce together reject
      contact bounce;
    - the stop has two paths: `stop_kill` cuts the gates in hardware,
      while `ecu_safety` trips and `ecu_mode` latches in software.
- **Read:**
    - the model README, "The switches and outputs";
    - `docs/mcu-design-guide.md`, the switch inputs;
    - `docs/simulink-learning.md` Lesson 3 (reading a component model:
      `ecu_mode`).
- **Do:**
    - open `model/ecu_mode.slx` and trace OFF → WAIT → CRANK → RUN →
      SHUTDOWN;
    - run `sim/run_sim.py stop_kill`.
- **Points to note:**
    - coolant level: closed = OK, so a broken wire reads "low", the safe
      side;
    - water in fuel is active high, as Bosch's drawing shows;
    - the stop switch works without the firmware.
- **Check yourself:**
    1. Why does the firmware invert ignition but not stop?
    2. Name the five engine states and what moves between them.
    3. What happens, in hardware and in software, when pin 25 is grounded?

#### Day 6 (Thu 31 Dec): Crank and cam: speed and angle

**Goal:** explain how the ECU knows the speed, the crank angle and which
cylinder fires.

- **Why it matters:** without crank teeth there is no injection; a timing
  error burns the engine.
- **How it works:**
    - **crank:** an inductive sensor (Bosch DG-6-K) beside a 60-2 wheel;
      its voltage grows with speed, from about 0.5 V cranking to 45 V;
    - a zero-cross comparator gives one edge per tooth (6°), and the
      2-tooth gap marks each revolution;
    - **cam:** a Hall sensor on the camshaft tells which revolution is the
      firing one. Its wheel's tooth count is not on Bosch's drawing, so
      the decoder learns the wheel itself (a test bench describes an
      asymmetric 4-tooth wheel).
- **Circuit:** `vr_conditioner` (TVS, 4.7k series, clamps, 100k bias to
  1.65 V, TLV3201 comparator, ±0.2 V hysteresis) and `cam_frontend`.
- **Model:** `ecu_crank` (the 60-2 decoder and cam learning),
  `ecu_crankrd` (rpm, angle, µs per degree) and `ecu_spdst` (speed
  states).
- **The parallel:**
    - the comparator's hysteresis sets the weakest signal seen (0.2 V);
    - the decoder's 50 ms timeout and its gap check set the slowest speed
      held (about 60 rpm);
    - the circuit gives edges, and the model gives angle.
- **Read:**
    - the sensor reference, crank and cam;
    - `docs/equations.md`, speed and angle;
    - decisions log §39 (the learning cam decoder).
- **Do:**
    - run `sim/run_sim.py vr`, then `cam`;
    - in `firmware/sim`, run `../../.venv/Scripts/python.exe run_sil.py
      crank` (the crank-loss scenario) and `lost_tooth`.
- **Points to note:**
    - overspeed trips at 1650 rpm, below the DSE's 1680 / 1710;
    - cylinder 1's TDC angle (`CRANK_TDC1_DEG`, 90°) is still to be
      measured on the engine;
    - a test bench's 0–5 V crank signal must be set to swing −2.5 to
      +2.5 V for this input.
- **Check yourself:**
    1. Why a zero-cross comparator and not a fixed threshold?
    2. How does the ECU find the missing teeth?
    3. Why is the cam needed if the crank gives the angle?

#### Day 7 (Fri 1 Jan): Review and first practice talk

- **Morning:**
    - redraw the one-page diagram (section 1) from memory;
    - fill in the parallel table (section 2) for the parts done so far,
      with the book closed.
- **Afternoon:** a 10-minute talk to yourself or a friend covering:
    - the machine;
    - power and safety;
    - the chip;
    - the sensors;
    - the switches;
    - crank and cam.
- **Note:** where you hesitated. Re-read those days.

### Week 2: control, actuators, communication, proof

#### Before Day 8: PID in plain words

**Goal:** explain where the ECU uses PID, what each part does, and why
the loops are built the way they are. Read this at the start of Day 8,
about 45 minutes; Days 9 and 11 come back to it.

- **Why it matters:** four of the ECU's jobs are control loops: the
  speed, the rail pressure, the metering valve's current and the EGR
  valve's position. They are the core of the control slide, and the
  most likely questions.
- **What a PID controller is:** it compares what you want (the
  **setpoint**) with what you have (the **measurement**). The difference
  is the **error**. Its output is the sum of up to three parts:

| Part | Reacts to | On our engine | Too much of it |
|---|---|---|---|
| **P**, proportional | the error **now** | speed 10 rpm low → 5 mg more fuel at once (0.5 mg/rpm) | over-reacts: the speed swings |
| **I**, integral | the error **added up over time** | keeps adding fuel, 2 mg per second for every rpm low, until the speed is back at 1500 | overshoot, then a slow swing |
| **D**, derivative | how fast the measurement **is changing** | brakes a moving part before it overshoots (EGR valve only) | chatter on sensor noise |

- **Why the I part is needed:** at 20 kW the engine needs about 34 mg per
  injection, against about 4 mg at no load. P alone would need 60 rpm of
  error to give 30 mg more fuel. The I part keeps adding fuel until the
  error is zero, so the speed comes back to exactly 1500 rpm.

**The four loops.** All four run every 1 ms. Each is a Simulink model
whose generated C is what the chip runs.

| Loop | Measures | Adjusts | Type and gains (today) | Model / C |
|---|---|---|---|---|
| Speed governor | engine speed (crank sensor) | fuel per injection, mg | PI: P 0.5 mg/rpm, I 2.0 mg/(rpm·s) | `ecu_gov` / `govern.c` |
| Rail pressure | rail pressure (pin 35) | the metering valve's current command | PI: P 0.002 /bar, I 0.01 /(bar·s) | `ecu_rail` / `rail.c` |
| Valve current | coil current (50 mΩ shunt) | PWM duty on pin 88 | PI + feedforward: P 0.1, I 10 /s | `ecu_mucur` / `actuate.c` |
| EGR position | valve position (pin 37) | H-bridge duty, pins 59/81 | PID: P 0.02 /%, I 0.1 /(%·s), D 0.0005 s/% | `ecu_egrpos` / `actuate.c` |

**How the first three connect.** They form a chain, and the chain is the
heart of the engine control:

```
speed error
  ─► GOVERNOR (PI) ─► fuel, mg ─┬─► injection time (uses the measured rail pressure)
                                └─► rail setpoint table
                                    ─► RAIL (PI) ─► current command
                                    ─► CURRENT (PI + feedforward) ─► PWM, pin 88
```

- **A cascade:** the rail loop sets the current loop's target. The inner
  loop must be several times faster than the outer one. Ours is about
  7 times faster: the current settles in about 0.2 s, the rail in about
  1.3 s.
- **Feedforward:** the current loop first works out the duty from the
  battery voltage and the coil's resistance. Its PI only corrects what
  that estimate gets wrong, such as a coil anywhere from 1.85 Ω cold to
  6.9 Ω hot.
- **The rail loop is not inside the speed loop:** the injection time uses
  the measured rail pressure, so the two loops can be tuned one at a
  time.

**What matters as much as the gains:**
- **Limits:** fuel stays between 0 and 45 mg, and every duty between 0
  and 1. A real actuator has limits, and the code says so.
- **Anti-windup:** while the output is at a limit, the I part stops
  growing: it is clamped in the governor and rail loops, and frozen in
  the current and EGR loops. Otherwise it stores up error the actuator
  cannot act on, and overshoots when the limit releases.
- **A bumpless start:** when the engine enters RUN, the governor's I part
  starts at the cranking fuel (30 mg), and its target ramps up at
  500 rpm/s. Day 8 covers this.
- **The sign:** the metering valve is normally open, so more current
  means less fuel. The rail error is therefore rail − setpoint. A loop
  with the wrong sign does not swing; it runs straight to a limit. On
  the bench, check the sign first.
- **D on the EGR only:** the valve is a motor working against a spring,
  which can overshoot and bounce, so D brakes it. The D is taken on the
  measured position, so a jump in the target does not kick the motor,
  and it is filtered (about 10 ms), so sensor noise does not make the
  motor chatter. The other loops do not need a D.

**Where PID is not used:**

| Not PID | Controlled instead by |
|---|---|
| The injector current | an 18 A peak, then held between 9 and 11 A by switching on and off between the two limits; hand-written C, because it works in microseconds |
| The 100 V boost rail and the 5 V / 3.3 V supplies | their own controller chips, in hardware |
| Relays, the stop input and the overspeed trip | on/off logic, not loops |

- **The parallel:** each loop's measurement arrives through a circuit,
  and the scaling is the number the two share: the crank wheel for the
  speed, the 10k/16k divider for the rail pressure, 1 A per volt for the
  valve current, and the 100k/160k input for the EGR position.
- **Read:** `docs/pid-tuning.md` §1, §2 and §5. Its worked governor
  example (§4) is part of Day 8.
- **Do:**
    - in MATLAB, open `ecu_gov`, `ecu_rail`, `ecu_mucur` and `ecu_egrpos`;
    - in each, find the P path and the I path (the integrator and its
      limit), and in `ecu_egrpos` the D path and its filter;
    - find the gains in the C headers (`govern.h`, `rail.h`,
      `actuate.h`). `model/ecu_params.m` reads every gain from there, so
      a gain is changed in the header, never in the model.
- **Points to note:**
    - the gains are placeholders, tuned on the engine model. On a 20 kW
      step the model dips 3.7 %, while the old Bosch ECU's recording dips
      9.8 %, so the real engine will need its own gains;
    - on the engine, tune from the inside out: the valve current first,
      then the rail, then the governor, and the EGR when it has a target.
- **Check yourself:**
    1. Name the four loops: what each measures and what it changes.
    2. Why does only the EGR loop have a D?
    3. What happens if the rail loop's sign is wrong?

#### Day 8 (Sat 2 Jan): The speed governor

**Goal:** explain how the ECU holds 1500 rpm when the load changes.

- **Why it matters:** a genset's frequency is its speed; the governor is
  the heart of the control.
- **How it works:**
    - a PI controller on the speed error:
      C(z) = 0.5 + 0.002 · z / (z − 1), output in mg of fuel per stroke;
    - a start ramp from idle to rated speed;
    - a bumpless start at 30 mg;
    - the integral is clamped, and the fuel limited;
    - droop (pin 23) lowers the target by 4 % at full load.
- **Circuit:** none of its own. Its output becomes injector time, and the
  crank circuit gives its input.
- **Model:** `ecu_gov`; with `ecu_underg` (underspeed warning) and
  `ecu_safety` (overspeed trip).
- **The parallel:**
    - its input comes through the crank circuit and decoder;
    - its output goes through `ecu_injdur` to the injector circuit;
    - so the governor's quality depends on both circuits.
- **Read:**
    - *PID in plain words*, just above, first;
    - `docs/governor-model-guide.md` (every block, the arithmetic by hand);
    - `docs/pid-tuning.md` §4, the governor worked example.
- **Do:**
    - in MATLAB, `explain_gov` (32 checks, the model drawn);
    - `tune_gov` (five runs);
    - `run_sil.py load_step` and `droop`.
- **Points to note:**
    - a 20 kW load step dips to about 1444 rpm and recovers in about
      0.39 s (whole model);
    - the gains are still to be tuned on the real engine.
- **Check yourself:**
    1. What do P and I each do here?
    2. What is droop for?
    3. What stops the integral from winding up?

#### Day 9 (Sun 3 Jan): Fuel: rail pressure and the metering valve

**Goal:** explain how the rail pressure is controlled through the
metering valve's current.

- **Why it matters:** the fuel an injector delivers depends on rail
  pressure as much as on its open time.
- **How it works:** three loops in a chain:
    1. a rail-pressure setpoint from a table (`ecu_railset`);
    2. a rail PI that gives a current (`ecu_rail`);
    3. a current loop that gives a PWM duty (`ecu_mucur`): a PI on top
       of a feedforward. Loops 2 and 3 are the cascade in *PID in plain
       words*.
- **The valve:**
    - it is normally open: **more current, less fuel**;
    - its coil is 2.5–5 Ω (measured), driven at 1 kHz;
    - `ecu_musup` supervises it and learns the coil, and `ecu_muclose`
      gives the closed-valve duty.
- **Circuit:** `metering_unit_pwm`:
    - a low-side FET with a 50 mΩ shunt and INA181, and a freewheel path;
    - the current is sampled mid on-time.
- **The parallel:**
    - shunt × gain = 1 A per volt, in the model as `A_PER_V_MU`;
    - the 1 kHz PWM gives a smooth current that one mid-pulse sample reads
      correctly, and the current loop runs every 1 ms on it.
- **Read:**
    - the circuit reference, the metering unit;
    - `docs/equations.md`, the rail and the valve;
    - decisions log §25 and §27.
- **Do:**
    - `sim/run_sim.py metering`;
    - `run_sil.py rail` and `hot_coil`.
- **Points to note:**
    - the current loop exists because the coil's resistance changes with
      temperature, so a fixed duty would drift;
    - the valve open or over-current: 1347/5 or /6, red + Protect;
    - rail off target by more than 150 bar and 25 % for 2 s: 157/7, red.
- **Check yourself:**
    1. Why control current instead of duty?
    2. What does "normally open" mean for a fault?
    3. Name the three loops in order.

#### Day 10 (Mon 4 Jan): Injection and the boost rail

**Goal:** explain when and how long each injector opens, and why a 100 V
rail is needed.

- **Why it matters:** this is the fastest and most dangerous part of the
  ECU: microsecond timing, 100 V and 10 A.
- **How it works:**
    - `ecu_soi` gives the start of injection in degrees before TDC;
    - `ecu_injdur` turns mg of fuel into an energising time;
    - the hand-written injector stage fires from the crank-tooth interrupt
      and hardware timers;
    - a boost converter charges a ~100 V rail; each injection opens with a
      boost peak and holds on the battery;
    - turn-off energy goes back into the rail.
- **The banks:** pin 03 feeds cylinders 1 and 3, pin 05 cylinder 2; the
  low sides are 73, 29 and 07.
- **Circuit:** `injector_boost`, `injector_turnoff`, `boost_converter`,
  `boost_ovp`.
- **Model:** `ecu_soi`, `ecu_injdur`; `ecu_boostg` (overvoltage trip,
  latched) and `ecu_boostm` (high and low warnings).
- **The parallel:**
    - the rail's monitor divider (`G_BOOST_MON`) lets the model see the
      rail up to 135.6 V;
    - its trip sits at 106 V;
    - the timing itself stays hand-written because it is microseconds, not
      milliseconds.
- **Read:**
    - memo 04 (injector drive) and memo 10 (turn-off);
    - the circuit reference, injection.
- **Do:**
    - `sim/run_sim.py injector`, then `boost`;
    - `run_sil.py start`.
- **Points to note:**
    - TP12 on the prototype is HV (up to 116 V);
    - injector faults are counted, not yet reported as fault codes;
    - the injector coil's real resistance is still wanted.
- **Check yourself:**
    1. Why a boost rail?
    2. What decides the start and the length of an injection?
    3. Why is the injector stage not a Simulink model?

#### Day 11 (Tue 5 Jan): EGR, relays and the fault system

**Goal:** explain the EGR valve's control, the relays, and how a fault
becomes a stop.

- **Why it matters:** this is how the ECU tells the DSE to stop the set,
  and it follows KOEL's sheet row by row.
- **How it works:**
    - **EGR:** an H-bridge drives a DC motor (pins 59/81) to a target
      position read from a potentiometer (pin 37), through the ECU's only
      full PID, the one with a D (*PID in plain words*); it coasts after
      a stall;
    - **relays:** the main relay (pin 50) and the buzzer (pin 69) are
      low-side drivers;
    - **faults:** 18 conditions, each debounced, become J1939 fault codes;
      red + Protect makes the DSE stop the set.
- **Circuit:** `egr_hbridge`, `relay_driver`, `main_relay`.
- **Model:**
    - `ecu_egrtgt`, `ecu_egrpos`, `ecu_egrg` (EGR);
    - `ecu_relay` (main relay and after-run);
    - `ecu_diag`, `ecu_deb`, `ecu_lamps` (faults).
- **The parallel:**
    - the EGR shunt (20 mΩ, 2.5 A per volt) feeds the stall guard (5 A for
      1.5 s, coast 5 s, three tries);
    - the circuit's limits are where the model's thresholds sit;
    - the model README's second table lists each one.
- **Read:**
    - `docs/work-step-1.md` §6 (the 18 diagnoses);
    - decisions log §59–60 (the DSM sheet's stops).
- **Do:**
    - `sim/run_sim.py egr`, then `relay`;
    - `run_sil.py diagnoses` and `sensor_open`.
- **Points to note:**
    - amber is a warning, red + Protect a stop;
    - the DSE stops only on Protect;
    - the EGR target table is zeros until the emissions calibration.
- **Check yourself:**
    1. How does a fault reach the DSE, and what does it do?
    2. What does the EGR do after a stall?
    3. Why does the main relay stay on after the ignition goes off?

#### Day 12 (Wed 6 Jan): Communication: J1939 and the service link

**Goal:** explain what the ECU sends to the DSE, what the tester can ask,
and how the board is reprogrammed.

- **Why it matters:** the DSE gets the engine speed only over CAN, so the
  link is part of the safety chain.
- **How it works:**
    - **J1939 on pins 55/77, 250 kbit/s:**
        - the address claim, then EEC1 (speed) every 20 ms, EFL/P1 (oil,
          coolant level) every 500 ms, ET1 (coolant) and IC1 (charge-air)
          every second, HOURS every 10 s;
        - DM1 (active faults); DM2, DM3 and DM4 on request;
    - **UDS on pins 87/86, 1 Mbit/s:**
        - KOEL's tester reads and clears faults (0x19, 0x14) and reads the
          software number (F181);
        - the bootloader reprograms the board, with seed-key security.
- **Circuit:** `can_termination` (split 60 + 60 Ω, thin film, holds
  J1939's 120 Ω over temperature).
- **Model:** `ecu_j1939` (the messages' data). The UDS, ISO-TP and the
  bootloader are hand-written and tested.
- **The parallel:** the termination and the transceiver make the bits
  arrive; the model's tasks decide which data goes out and how often.
- **Read:**
    - the firmware guide (`docs/firmware.md`), CAN;
    - decisions log §47, §51, §52 and §57.
- **Do:**
    - `sim/run_sim.py can`;
    - `run_sil.py can_content` and `dm2_dm3_over_can`.
- **Points to note:**
    - our J1939 address is 0;
    - 55/77 and 87/86 are two separate buses at different speeds;
    - with both ends terminated, each bus measures about 60 Ω.
- **Check yourself:**
    1. Which message carries the engine speed, and how often?
    2. What can KOEL's tester do on our ECU?
    3. Why split termination?

#### Day 13 (Thu 7 Jan): How it is proven, and what is left

**Goal:** explain why we trust the design without hardware yet, and what
is still to be done.

- **Why it matters:** this is the question every audience asks.
- **How it is proven:**

| Check | What it proves | Count |
|---|---|---|
| Circuit simulations | each block meets its requirement at every corner | 28 |
| Unit tests | the engine logic, function by function | all pass |
| Engine scenarios | the firmware against an engine model: start, load, faults, power cycles | 19 |
| Back-to-back (b2b) | each model's generated C equals the hand-written C, bit for bit | 27 models |
| Regenerate and compare | the committed C is what the saved models generate | every `verify.sh --matlab` |
| `check_io.py` | the board's circuits match the firmware's numbers | 46 |
| Closed-loop Simulink | the whole model with the engine | 51 checks |
| Board tests | the prototype PCB | 26 |

- **How the code is made:**
    - Embedded Coder generates single-precision C from each model;
    - it is checked for no `double`;
    - it is built with the chip layer into `app_model` (52.6 KiB of flash).
- **What is left:**
    - order and bring up the prototype board;
    - measure on the engine: TDC angle, injector coil, the governor gains;
    - production firmware for the S32K148;
    - the EGR calibration;
    - regenerate under a commercial MATLAB licence before commercial use.
- **Read:**
    - `docs/simulink-learning.md` Lessons 4–5;
    - `docs/SOP.md`;
    - `prototype/docs/bring-up.md` (the bench plan);
    - `docs/status.md` §9.
- **Do:**
    - `sh model/test/run_b2b.sh` in Git Bash;
    - `./verify.sh` (add `--matlab` if MATLAB is free);
    - press **Simulate** on `ecu25kva.slx`.
- **Points to note:**
    - new checks were made to fail on purpose first (b2b against a broken
      reference, `explain_gov` with a wrong number), to show they can
      catch an error;
    - "tested on the PC" is not "tested on the board": say so plainly.
- **Check yourself:**
    1. What does b2b prove, and what does it not?
    2. How do we know the board matches the firmware?
    3. What are the three biggest things left?

#### Day 14 (Fri 8 Jan): Presentation

- **Morning:** build the slides (section 5), one per notebook page.
- **Midday:** rehearse twice, timed; trim to fit.
- **Afternoon:** practise the questions in section 6 aloud, then present.

---

## 4. Points to note: the twenty to remember

1. The ECU replaces the Bosch MD1CS162 on a KOEL 25 kVA genset: same
   connector, same pins, same sensors and actuators.
2. Bosch's terminal diagram is the reference: where other documents
   disagree, it wins.
3. Three layers: the circuit scales and protects, the chip converts, the
   models decide.
4. Every model shares its numbers with a circuit, and `check_io.py` proves
   they agree.
5. 27 Simulink models generate the engine logic that is flashed, each
   proven bit-exact against hand-written C.
6. The microsecond paths stay hand-written: the injector stage, the drivers
   and the bootloader.
7. Prototype STM32G474 at 170 MHz; production S32K148 at 80 MHz; the tick
   is held to the production budget.
8. All outputs are active high: all low is safe.
9. The stop switch stops the engine in hardware even if the firmware has
   crashed.
10. The watchdog cuts every gate if the chip hangs.
11. The crank's 60-2 wheel gives 6° per tooth; the cam tells the firing
    revolution, and the decoder learns the cam wheel.
12. Four PID loops run every 1 ms: the governor (a PI, with droop, a start
    ramp and an integral clamp), the rail pressure (PI), the valve current
    (PI + feedforward) and the EGR position (the only one with a D).
13. Rail pressure is held through the metering valve's current, at 1 kHz:
    more current, less fuel.
14. Injectors open from a ~100 V boost rail and hold on the battery.
15. Coolant 100 °C warns and 104 °C stops: the ECU's own protection on
    this set.
16. A failed coolant, oil or rail sensor stops the set, as KOEL's DSM sheet
    requires.
17. Red + Protect on J1939 is how the ECU makes the DSE stop the set.
18. Two CAN buses: J1939 to the DSE at 250 kbit/s, UDS for the tester at
    1 Mbit/s.
19. Every circuit is simulated at the temperature and tolerance corners;
    the failures were fixed by specifying parts.
20. Nothing has run on real hardware yet: the board is ready to order, and
    bring-up is planned step by step.

---

## 5. The presentation: twelve slides, about twenty minutes

| # | Slide | Show | From day |
|---|---|---|---|
| 1 | The problem | an ECU of our own for the KOEL 25 kVA set, doing what the MD1CS162 does | 1 |
| 2 | The machine | engine, rail, injectors, DSE: one picture | 1 |
| 3 | Three layers | the one-page diagram (section 1) | 1, 3 |
| 4 | Power and safety | the power chain, the watchdog, the hardware stop | 2, 5 |
| 5 | Inputs | sensors and switches; coolant traced from circuit to model | 4, 5 |
| 6 | Speed and timing | crank 60-2, cam, the decoder | 6 |
| 7 | Control | the four PID loops in one table; the governor, the rail cascade, injection | 8, 9, 10 |
| 8 | Actuators | injectors and boost, metering valve, EGR, relays | 9, 10, 11 |
| 9 | Protection | 18 diagnoses, red + Protect, the DSE stops | 11 |
| 10 | Communication | J1939 to the DSE, UDS to the tester | 12 |
| 11 | Model-based design and proof | models → C → chip; b2b; the check counts | 13 |
| 12 | Status and next steps | prototype ready to order; bring-up; open items | 13 |

**The one slide to make well is slide 5:** one sensor shown three times,
as its circuit, as its model and as the number that ties them. It shows
the whole method in one picture.

---

## 6. Questions you will be asked

| Question | Short answer |
|---|---|
| Why two chips? | The prototype uses the STM32G474, for which the firmware and tools exist today. Production uses the S32K148, an automotive-qualified 125 °C part (memo 05). The engine logic is the same C on both. |
| Why model-based design? | The control is designed, simulated and tuned in Simulink, and the code comes from the same models. b2b proves the generated C equals the hand-written reference. |
| How do you know the generated code is right? | Bit-exact back-to-back tests against hand-written C for all 27 models, regeneration compared on every check, and the 19 engine scenarios run on both builds. |
| What if the firmware crashes? | The watchdog cuts every gate, the stop switch cuts them in hardware, and all-low outputs are safe. |
| Where do you use PID? | In four loops, all every 1 ms: speed → fuel (PI), rail pressure → valve current (PI), valve current → PWM (PI + feedforward), and EGR position → H-bridge (PID). Only the EGR has a D, because a motor against a spring can overshoot. The injector current is on/off switching between two limits, not PID. |
| How is injection timed so precisely? | From the crank-tooth interrupt and hardware timers, in hand-written C, to the microsecond. The models give the angle and the length. |
| What happens if a sensor fails? | It is detected by its voltage range. Coolant, oil and rail stop the set (red + Protect) after 2 s, 2 s and 0.5 s; others warn. |
| How does the DSE know to stop? | The ECU sets red + Protect in DM1 on J1939; the DSE4522 stops the set on Protect. |
| What is verified, and what is not? | Circuits, logic, models and board-to-firmware agreement are verified on the PC. Nothing has run on the real board or engine yet. |
| Why 1 kHz on the metering valve? | A smooth current that one sample reads correctly, with the peak current low. A test bench's 165–195 Hz figure was compared and not adopted without a measurement of the old ECU. |
| What is left before production? | Prototype bring-up, engine measurements and calibration, the S32K148 firmware, the production board and housing, and a commercial MATLAB licence for the generated code. |

---

## 7. Where everything is

| To learn | Open |
|---|---|
| What is done and open | `docs/status.md` |
| How to work: circuits, boards, models, checks | `docs/SOP.md` |
| The Simulink models, lesson by lesson | `docs/simulink-learning.md`, `model/README.md` |
| One input through every part | `docs/simulink-input-guide.md`, `trace_input` |
| The governor in full | `docs/governor-model-guide.md`, `explain_gov` |
| The PID loops and how to tune them | `docs/pid-tuning.md`, `tune_gov` |
| Every equation | `docs/equations.md` |
| The chip, pin by pin | `docs/mcu-design-guide.md` |
| The chip as a Simulink model | `docs/mcu-model-guide.md` |
| Circuits, sensors and the machine | the handbook (`docs/handbook/`) |
| Why each decision was taken | `docs/decisions-log.md` |
| Firmware structure | `docs/firmware.md` |
| The board on the bench | `prototype/docs/bring-up.md` |
| Research behind the choices | `docs/research/01`–`13` |
