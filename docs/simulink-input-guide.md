# Simulink Model Guide: each input, step by step

**For:** learning what the ECU does with each of its inputs, by watching it
happen in the model, one step at a time. It goes with
`simulink-learning.md`, which teaches how the models are built, generated
and proven; this guide follows the signals.

**What you need:** MATLAB R2026a with Simulink, and in the command window:

```matlab
cd C:\Users\<you>\ecu25kva\model
addpath(pwd, fullfile(pwd,'lib'), fullfile(pwd,'test'))
trace_input                % lists the inputs
trace_input('coolant')     % runs the whole model and draws every step
```

Every picture below is what `trace_input` draws. Each panel is one step,
top to bottom: what the scenario changes, what the engine model makes of
it at the ECU's pin, what each component model does with it, and what
comes out: DM1's lamps, the engine mode, the CAN frames the DSE reads.

---

## 1. Why 27 models, and the one model of the whole ECU

### 1.1 There is one whole model

**The PCB is one board, and the ECU is one model: `ecu25kva.slx`.** Open
it (`open_system ecu25kva`) and you see the whole ECU, wired the way the
chip runs it, with the engine, the generator and the DSE around it. Its
**Simulate** button runs all of it at once, closed loop, and checks the
whole system's performance (51 checks, section 1.4).

**The 27 `ecu_*.slx` files are its parts.** Each sits inside the whole
model as a **Model block** (Simulink's *Model Reference*). Open a Model
block and you are inside that part.

**It is how the board was built too.** The PCB is one board, but its
circuits were designed as 28 blocks, each simulated on its own in SPICE,
and then the whole board was checked (design rules, the schematic match,
every signal against the firmware). Proving the parts and then proving
the whole is the same method in both.

### 1.2 The justification, claim by claim

Each claim below comes with its evidence from this project, measured on
9 and 10 December 2026, and with what one big model would cost instead.

**Claim 1. The whole ECU is already one model, and its whole performance
is measured.** One run of `ecu25kva.slx` (24 parts, the engine, the
generator and the DSE, one closed loop) passes all 51 checks. Among them:

| What the whole ECU did | Measured | Limit |
|---|---|---|
| reached RUN | 1.11 s | under 3 s |
| start overshoot | 1540 rpm | under 1600 rpm |
| lowest speed after 20 kW | 1444 rpm | over 1350 rpm |
| speed 5 s after the load step | 1500 rpm | 1500 ± 15 rpm |
| rail pressure at 13 s | 1171 bar | its 1170 bar target ± 50 |
| coolant stop (110/0) | 16.43 s | 2 s after the reading passed 104 °C |
| the DSE's shutdown after Protect | 1 ms | under 5 ms |
| boost rail at 110 V to shutdown | 20 ms | 20 ms |
| crank signal lost to shutdown | 1 ms | under 2 ms |
| ECU voltage low (158/1) | 9.00 s | 5 s after the battery fell |

The generated C of all 27 parts, run as one program against an engine
model, passed all 19 engine scenarios (9 December). So the whole is
judged as a whole, twice (section 1.4).

**Claim 2. On the chip, the parts run at different moments, and hardware
decides them.** From `firmware/stm32/app_main.c`:

| Chip event | How often | What it runs |
|---|---|---|
| SysTick interrupt | every 1 ms | sensors, the 18 diagnoses and their debounces, governor, rail, metering, guards, engine mode, lamps; the J1939 frames every 20 ms |
| TIM2 capture, each crank tooth | about 1,450 a second at 1500 rpm, and it changes with the speed | the crank decoder; at each cylinder event, the start of injection and its length |
| TIM2 capture, each cam edge | with the camshaft | the cam learning |
| TIM5 and ADC1, highest priority | each injection, within about 1 µs | the injector stage, hand-written: a model call there would add 0.5–0.75 A of overshoot (decisions log §41) |

A tooth arrives when the engine says, not at a fixed rate. One Simulink
model can only be called from a tooth by the chip's own interrupt blocks,
and that puts the chip into the generated code (claim 3).

**Claim 3. The generated code must not contain the chip.** The 116
generated files contain no reference to it: searched for STM32, HAL,
NVIC, register addresses and the chip layer's headers, 0 files. They
include only `rtwtypes.h`, `string.h` and `math.h`. So the S32K148
production board uses the same 116 files; only the chip layer changes.
With the interrupts inside one model, the code would be generated, and
proven, once per chip.

**Claim 4. A part is proven alone more thoroughly than the whole can be.**
- The back-to-back test makes 28 comparisons on millions of random
  inputs each (3 million for most), a third of them exactly on a threshold. Every part equals its
  hand-written twin: 0 mismatches.
- On 9 December, with only the C of the lamp rule changed, it reported
  197,156 mismatched fault tables, on one line: "DM1 lamps". It named the
  part in seconds.
- The whole model, given the same change, starts, runs and stops just the
  same. It exercises a handful of fault cases; the part test tried 5
  million fault tables. A wrong lamp in an unusual combination of faults
  passes every whole-model check.
- Changing ">" to ">=" at 104 °C gives 3,413 mismatches in the part test
  (decisions log §40). In the whole model the coolant ramp crosses 104 °C
  within a fraction of a millisecond: nothing to see.

**Claim 5. A change costs one part.** Measured on 10 December: one part
generates in 6–62 s (13 s on average; the lamp rule, 15 s). All 27, with
the comparison against the flashed C, take 9 min 18 s. The 9 December
change touched 3 of the 27 generated folders: three small changes to
review, not one regenerated ECU.

**Claim 6. One proof, many uses.** The debounce part (`ecu_deb`) runs 24
times in the firmware, for the 18 diagnoses and the 6 sensor faults that
stop the set. It is one file, proven once.

**Claim 7. Even "one model" would be two.** The whole model holds the
engine, the generator, the DSE and the test scenarios, and none of them
may reach the chip. A model to generate the whole ECU from would have to
leave them out, so a simulation model would still be needed around it.
There is always a line between what is flashed and what is simulated;
here it is drawn around each part.

### 1.3 What the split costs

| Cost | Measured | How it is kept small |
|---|---|---|
| the glue between the firmware and the parts | `model_glue.c`, 556 lines | both builds pass the same unit tests and the same scenarios |
| a little run time | the crank path: 458 instructions against 239 hand-written, a few µs per tooth, under 1 % of the time between teeth (decisions log §41) | the injector stage stays hand-written |
| the wiring is described twice: in `ecu.c` for the chip, in `mdl_ecu25kva.m` for the whole model | the two could drift | the scenarios run the real `ecu.c` wiring with the real generated parts, and give the same moments as the whole model (110/0 2 s after 104 °C, 158/1 after 5 s, 970/31 after 2.5 s) |
| three parts outside the whole model | the crank decoder pair, the closed-valve duty | the scenarios run them on a simulated 60-2 wheel |

**Verdict: keep the 27 parts and the one whole model.** The whole ECU is
measured as one, by 51 checks and by 19 scenarios on the code that is
flashed. Each part is proven more thoroughly than a whole could be, the
same generated code will serve both chips, and the costs are small and
measured.

### 1.4 How the whole ECU's performance is measured

The whole is run and measured at three levels:

| Level | What runs together | What it shows |
|---|---|---|
| **1. The whole model** (**Simulate**) | 24 of the 27 parts, the engine, the generator and the DSE, in Simulink | 51 checks: the start (RUN at 1.1 s), the speed and its overshoot, the 20 kW load step and recovery, the rail following its target, every protection's timing, the DSE's shutdown |
| **2. Software in the loop** (`firmware/sim/run_sil.py`) | all 27 parts' **generated C**, with the hand-written core, against an engine model | 19 engine scenarios on the very code that is flashed, crank teeth and cam included |
| **3. The PCB** (`prototype/docs/bring-up.md`) | the image on the chip | the start-up time, the worst tick's run time (`tick_max_cycles`), then the engine |

The three parts the whole model leaves out are the crank decoder
(`ecu_crank`, `ecu_crankrd`), which works tooth by tooth at microsecond
times, and the closed-valve duty (`ecu_muclose`). The whole model gives
the speed directly and runs in 1 ms steps; the software-in-the-loop
scenarios run those three on a simulated 60-2 wheel. The injector stage,
the CAN transport, the fault memory and UDS are hand-written C, tested by
the unit tests and the scenarios (decisions log §41).

---

## 2. The whole model in one picture

```
 SCENARIO ─────▶ PLANT ──── pin volts, speed ────▶ MODEL ──────────────────────────────▶ outputs
 what a test     the engine,                      one_ms_task   sensors → diag → deb ×18 → lamps
 changes:        the generator,                                 mode, safety, gov, railset, rail,
 ignition,       the fuel rail,                                 mucur, guards, EGR ...
 load, stop      the metering coil,               cyl_event_isr soi, injdur (each injection)
 switch,         what each sensor                 20 ms ... 10 s: J1939 frames (EEC1, ET1 ...)
 battery,        reads                                   │
 coolant ...          ▲                                  ▼
                      └── fuel, metering duty ◀──────────┤
                                                         ▼
                                     DSE stand-in: cranks until EEC1 says 600 rpm,
                                     drops the ignition when DM1 lights Protect
```

`TRIGGERS` fires MODEL's tasks the way the chip's timers do: every 1 ms,
every 20 ms, 500 ms, 1 s, 10 s, and at each cylinder event.

**To see a signal that no picture shows:** right-click its line in the
model, choose **Log Selected Signals**, run **Simulate**, then open the
**Simulation Data Inspector**. To see inside a part, double-click its
Model block.

---

## 3. The inputs, one at a time

### 3.1 Coolant temperature (pin 33)

![The coolant temperature, step by step](../model/test/trace/trace_coolant.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `clt_degc` | The engine's true coolant: 85 °C, then warming 3.5 °C/s from 9 s to 106 °C at 15 s. |
| 2 | PLANT `Sensors` | °C becomes the volts pin 33 sees: Bosch's NTC table, the 2.49 kΩ pull-up and the board's divider. Hotter reads lower: about 0.50 V at 85 °C, 0.30 V at 106 °C. |
| 3 | MODEL `sensors` (`ecu_sensors`) | Volts back to °C, corrected by the 5 V reference and the end-of-line trims. Outside 0.1–4.8 V for 100 ms, the channel is faulted and reads 90 °C instead. |
| 4 | `diag` (`ecu_diag`) | Condition 12: over 100 °C. Condition 13: over 104 °C. Only from a good sensor. Once a fault is active, its condition holds until 98 °C or 102 °C, so a reading on the line does not chatter. |
| 5 | `deb_clt_warn`, `deb_clt_stop` (`ecu_deb`) | A condition must hold for 2000 ticks (2 s) to become a fault. It heals at once. |
| 6 | `lamps_m` (`ecu_lamps`) | 110/16 lights amber, a warning; 110/0 lights red + Protect, a stop. |
| 7 | the DSE stand-in, `ecu_mode` | On Protect the DSE drops the ignition, and the engine mode goes to SHUTDOWN 1 ms later. |
| 8 | `Set_PGNs` (`ecu_j1939`) | ET1 tells the DSE the coolant each second: byte 1 = °C + 40. |

**What to notice:** the reading passed 100 °C at 13.29 s and 110/16 came
at 15.29 s; it passed 104 °C at 14.43 s and 110/0 came at 16.43 s. That
gap is the 2 s debounce in step 5. SHUTDOWN followed at 16.43 s. The ET1
panel climbs in 1 s steps: the DSE sees the coolant once a second.

**Not in this picture:** a broken coolant sensor (110/3 or 110/4) is a
stop after 2 s (decisions log §59). That timing is in the hand-written
wiring (`ecu.c`), tested by the unit tests and scenario 8.

### 3.2 Battery voltage (pin 04)

![The battery voltage, step by step](../model/test/trace/trace_battery.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `v_bat` | 12 V before the start, 14.5 V once the alternator charges, then 9.2 V from 4 s: charging lost. |
| 2 | `mucur` (`ecu_mucur`) | The metering valve's current loop: with less battery, the same coil current needs more duty. The duty rises from 0.47 at 14.5 V to 0.69 at 9.2 V. The battery is also the EGR bridge's supply: outside 10–15 V its diagnoses pause. |
| 3 | `diag` + `ecu_deb` | Condition 17 (158/1): below 10 V while running, for 5 s. Condition 11 (168/18): below 9.5 V while running, for 10 s. Before cranking, a low battery raises neither: cranking pulls any battery down. |
| 4 | `ecu_lamps` | 158/1 is red + Protect: KOEL's DSM sheet stops the set on it (decisions log §60). |
| 5 | DSE, `ecu_mode` | Protect, then the ignition dropped: SHUTDOWN. |

**What to notice:**
- 158/1 came at 9.00 s, exactly 5 s after the drop, and SHUTDOWN 1 ms later.
- The fault then clears at once: 158/1 is checked only while running. The
  DSE has already latched its shutdown, so the set stays stopped.
- The 25 kVA set's own warning (168/18, 10 s) never comes: the stop is
  first. That is a consequence of following the sheet (decisions log §60).
- After the stop the duty is 0.73: the valve is held shut with its full
  1.8 A, which on 9.2 V and a 3.75 Ω coil needs 1.8 × 3.75 ÷ 9.2 = 0.73.

### 3.3 Load and speed

![Load and speed, step by step](../model/test/trace/trace_load.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `load_kw` | The generator takes 20 kW at 8 s. |
| 2 | PLANT engine | The load brakes the engine: the speed dips to about 1445 rpm. |
| 3 | `gov` (`ecu_gov`) | The governor (a PI loop on speed) answers with more fuel per injection: from about 4 mg at no load to about 34.5 mg, briefly up to the 45 mg limit. |
| 4 | `railset`, `rail` (`ecu_railset`, `ecu_rail`) | The rail target comes from speed and fuel: about 830 bar at no load, 1170 bar at 20 kW. The rail loop compares it with the rail measured (the rail pressure sensor, through `ecu_sensors`). |
| 5 | `mucur` (`ecu_mucur`) | The metering valve is normally open: less duty lets more fuel to the pump and raises the rail. So when the target rises, the duty falls, from about 0.44 to 0.27. |
| 6 | `injdur` (`ecu_injdur`), each cylinder event | The injection's length from fuel and rail: 323 µs of dead time + fuel ÷ (0.00191 × √rail). About 400 µs at no load, 850 µs at 20 kW. |
| 7 | `Set_PGNs` (`ecu_j1939`) | EEC1 tells the DSE the speed every 20 ms: 0.125 rpm per bit. |

**What to notice:** the start, before 4 s. The engine cranks with 30 mg,
the rail is pumped up, the speed ramps to 1500 rpm and RUN comes at about
1.1 s. Then the fuel falls to about 4 mg for no load.

### 3.4 Oil pressure

![Oil pressure, step by step](../model/test/trace/trace_oil.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | PLANT engine | The oil pump turns with the engine: no speed, no pressure. |
| 2 | PLANT `Sensors` | kPa becomes the volts at the oil pressure pin: 0.5 V is 0 kPa, 4.5 V is 1000 kPa. About 2.1 V at 1500 rpm. |
| 3 | MODEL `sensors` (`ecu_sensors`) | Volts back to kPa: about 400 kPa running. Outside 0.2–4.8 V for 100 ms, the channel is faulted and reads 300 kPa. |
| 4 | `diag` (`ecu_diag`) | Before the first crank, 100–200 kPa for 0.5 s is 100/2: the sensor reads pressure on a still engine. Above 200 kPa with no crank tooth for 1 s, held 4 s, is 190/8: the speed sensor is the suspect. Both are stops. Neither happens in this run. |
| 5 | `Set_PGNs` (`ecu_j1939`) | EFL/P1 tells the DSE the oil every 500 ms: byte 4 = kPa ÷ 4. |
| 6 | the DSE | Its own low-oil stop is 99 kPa. On this set the DSE is the genset controller, so low oil is its stop, not the ECU's (decisions log §35, §60). |

**What to notice:** the DSE sees the oil in 500 ms steps (panel 4). After
the stop switch at 16 s the engine coasts and the oil falls with it,
passing the DSE's 99 kPa at about 18.5 s.

**Not in this picture:** a broken oil sensor (100/3 or 100/4) is a stop
after 2 s (decisions log §59), in the hand-written wiring.

### 3.5 Stop switch (pin 25)

![The stop switch, step by step](../model/test/trace/trace_stop.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `stop_sw` | Pin 25 pressed at 16 s, and held. |
| 2 | `Sequencer`, `mode_m` (`ecu_mode`) | A trip: SHUTDOWN at once, at 16.000 s. It latches until the ignition has been off. |
| 3 | `gov` (`ecu_gov`) | No fuel in SHUTDOWN, and the metering valve closes. |
| 4 | PLANT engine | The engine coasts down: about 100 rpm at 20 s. |
| 5 | `diag` + `ecu_deb` | Condition 18: the switch pressed, and once active, held. After 2.5 s it is 970/31, at 18.50 s. |
| 6 | `ecu_lamps` | 970/31 lights red + Protect: the DSM sheet's emergency stop (decisions log §60). |

**What to notice:** the stop itself does not wait for the fault code. The
engine is stopped at 16.000 s; the code comes 2.5 s later, and only
because the switch is still held. On the board, pin 25 also switches the
injector gates off in hardware, without the firmware (decisions log §18).

### 3.6 Coolant level switch (pin 43)

![The coolant level switch, step by step](../model/test/trace/trace_level.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `clt_low` | Pin 43's switch opens at 5 s. Closed means the level is OK. |
| 2 | `diag` + `ecu_deb` | Condition 14: open. After 5 s, so sloshing coolant does nothing, it is 111/18, at 10.00 s. It heals after 1 s closed. |
| 3 | `ecu_lamps` | Amber: a warning. |
| 4 | `Set_PGNs` (`ecu_j1939`) | EFL/P1 byte 8 tells the DSE the level every 500 ms: 100 % closed, 0 % open. |
| 5 | `ecu_mode` | The engine keeps running. |

**What to notice:** one input, two timings. The DSE is told 0 % at once,
at 5 s (panel 4), while the fault code waits its 5 s (panel 2). The 25 kVA
DSE's own level alarm is set to "None" (decisions log §35), so the ECU's
amber is the warning that counts.

### 3.7 The 100 V injector boost rail

![The boost rail, step by step](../model/test/trace/trace_boost_rail.png)

The pictures show 9.95–10.1 s, so the 20 ms can be seen.

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `v_boost_rail` | The 100 V rail that opens the injectors fast, at 99.7 V; then 110 V from 10 s, as a failed boost converter would make it. |
| 2 | `boostg` (`ecu_boostg`) | Over 106 V for 20 ms: the boost converter is stopped (`boost_dis`) and a trip asked for, at 10.020 s. |
| 3 | `mode_m` (`ecu_mode`) | SHUTDOWN at 10.020 s. |
| 4 | `gov` (`ecu_gov`) | No fuel. |

**What to notice:** this guard is the ECU's own stop, not a diagnosis:
it does not wait for the DSE. In the firmware it is also DM1's 520192/0,
red + Protect; the whole model's lamps come from the 18 diagnoses only.
Below the trip, `boostm` (`ecu_boostm`) warns: over 104 V for 2 s
(520192/16) and under 80 V for 0.5 s while cranking or running
(520192/18), both amber. On the board, a 110 V zener on the converter's
enable pin backs the trip in hardware.

### 3.8 Charge-air temperature (pin 79)

![The charge-air temperature, step by step](../model/test/trace/trace_charge_air.png)

| Step | Where | What happens to the input |
|---|---|---|
| 1 | SCENARIO `load_kw` | 20 kW at 8 s. |
| 2 | PLANT `Sensors` | The charge air warms with load, 30 °C plus 0.6 °C per kW (a step in this model). It is an NTC, so hotter reads lower: the volts at pin 79 fall from about 2.0 V to 1.5 V. |
| 3 | `sensaux` (`ecu_sensaux`) | Volts back to °C: 30 °C, then 42 °C. Out of range for 100 ms: 105/3 or 105/4, amber, and it reads 40 °C. |
| 4 | `Set_PGNs` (`ecu_j1939`) | IC1 byte 3 = °C + 40, packed every 20 ms and sent each second. |

**What to notice:** nothing in the control uses the charge air yet. It is
measured, checked and reported to the DSE.

---

## 4. The inputs the whole model does not trace

These go into the firmware too. The whole model does not drive them, so
see them where the table says.

| Input | Where it goes | Where to see it |
|---|---|---|
| Crank teeth (60-2 wheel) | `ecu_crank` decodes each tooth into speed and angle; everything above uses them. Losing them while running is a stop (636, red + Protect) | software-in-the-loop scenarios 1, 6 and 15; the whole model's fourth run (crank signal lost) |
| Cam | `ecu_crank` learns the cam wheel and the cylinder phase | scenario 1; the back-to-back test (five cam wheels) |
| Rail pressure sensor broken | 157/3 or 157/4 after 0.5 s: a stop (decisions log §60) | unit test `test_rail_sensor_stop` |
| EGR position | `ecu_egrpos` drives the bridge to `ecu_egrtgt`'s target, all zeros until the emissions calibration; 2791/0, 2791/7, 27/3, 27/4 | scenario 18 (EGR stuck open) |
| EGR current | `ecu_egrg`: over 5 A for 1.5 s the bridge coasts (2791/6); open load 2791/5 | unit tests |
| Metering valve current | `ecu_mucur`'s inner loop; `ecu_musup` trusts it, learns the coil, falls back without it; 1347/5 and 1347/6 are stops | the whole model's third run; scenarios 17 and 19 |
| Water in fuel (pin 21) | `ecu_wifg`: 2 s wet is 97/31, amber | unit test `test_water_in_fuel` |
| Droop switch | `ecu_gov`'s setpoint falls 4 % from no load to full load | scenario 4 |
| Ignition | `ecu_mode` (WAIT and OFF), `ecu_relay` (the after-run, until the save is written) | scenario 7 |
| Boost pressure | read and range-checked (102/3, 102/4, amber); nothing uses it yet | unit tests |
| 5 V sensor reference | every sensor reading is corrected by it | unit tests |

---

## 5. Exercises

1. Run `trace_input('coolant')`. In panel 4, measure the time between the
   reading crossing 104 °C in panel 3 and 110/0 coming on. Find the line
   in `firmware/core/diag.c` that sets it.
2. Copy the coolant case of `trace_input.m` and make the coolant stop at
   103 °C. Which lamps light, and does the engine stop?
3. In the battery case, use 9.8 V instead of 9.2 V. Does 158/1 still come?
   Does 168/18? Why?
4. In the load case, find the speed's lowest point after 8 s. Then open
   `ecu_gov` and find the two gains that decide it.
5. Log a signal the pictures do not show, the rail loop's metering
   current command inside `one_ms_task`, with **Log Selected Signals**,
   and look at it in the Simulation Data Inspector.
