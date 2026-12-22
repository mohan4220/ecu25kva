# The 25 kVA ECU in Simulink and Stateflow

**New to the model?** Start with the learning path, `docs/simulink-learning.md`:
eight lessons with exercises. This page is the reference.

The ECU's application as models that Embedded Coder turns into the C the
board runs. Open **`ecu25kva.slx`**: it is the whole ECU in one model,
and its buttons generate the code, build the firmware and flash the board.

**Licence.** The MATLAB here is an academic licence, and every generated
file says so. This is for learning and bench testing. Before any
commercial use, regenerate the code under a commercial MATLAB, Simulink
and Embedded Coder licence and run `./verify.sh --matlab` again.

## `ecu25kva.slx`

```
 [Generate code] [Build firmware] [Bootloader] [Flash (ST-LINK)] [Flash (J-Link)]
 [Clean project] [Run all checks] [Simulate]   [Select_PCB ▾]    [software 0x0100]

 TRIGGERS ──────────────▶ MODEL ──────────────────────────────▶ PLANT (simulation only)
 initialisation            initialisation   trims
 cyl_event_isr             cyl_event_isr    ecu_soi, ecu_injdur
 one_ms_task               one_ms_task      ecu_sensors, ecu_safety, ecu_mode, ecu_gov,
                                            ecu_railset, ecu_rail, six guards,
                                            ecu_diag + 18 x ecu_deb (Protect -> DSE)
 twenty_ms_task            twenty_ms_task   Set PGNs (ecu_j1939), send EEC1
 five_hundred_ms_task      ...              send EFL/P1
 one_sec_task                               send ET1, the engine-hours count
 ten_sec_task                               send HOURS
```

- **TRIGGERS** is a Stateflow chart sending function-call events at the
  firmware's own rates. `cyl_event_isr` stands in for the crank-tooth
  interrupt, with one event per cylinder, because the plant has no teeth.
- **MODEL** holds the component models themselves, as Model blocks. What
  you simulate is what the code is generated from. The sequencer inside
  `one_ms_task` reproduces the order `ecu.c` sends the state machine its
  commands. It runs only in simulation; on the board, `ecu.c` does it.
- **PLANT** is the engine and generator: a mean-value model with
  `firmware/sim/engine.py`'s constants. It also models the rail, and the
  sensor voltages that the ECU then converts back.

### The buttons (double-click; each is also `ecu_project <action>`)

| Button | Does |
|---|---|
| Generate code | C from every component model into `firmware/gen/` |
| Build firmware | generate, then `firmware/stm32/build.py` and the image checks |
| Bootloader | build, then flash `boot.hex` and the application over SWD |
| Flash (ST-LINK) / (J-Link) | flash `app_model_signed.hex`, the code from these models |
| Clean project | delete the build folders (the committed `firmware/gen` stays) |
| Run all checks | `./verify.sh` |
| Simulate | `sim_ecu25kva`: run it closed loop and check it (51 checks, five runs) |
| Select_PCB | prototype STM32G474 (builds) or production S32K148 (no chip layer yet) |

To watch one input go through every part, run `trace_input('coolant')`
(or `trace_input` for the list): it runs the whole model and draws each
step, panel by panel (`docs/simulink-input-guide.md`). To see what the
governor's two gains do, run `tune_gov`: five runs of the whole model with
different gains, through a 20 kW step on and off (`docs/pid-tuning.md`).
To learn one model in full, run `explain_gov`: it draws `ecu_gov`, checks
the governor guide's worked example against the model and the model
against `govern.c`'s arithmetic, closes the loop with the engine's speed
equations, and generates its C again to compare
(`docs/governor-model-guide.md`; nothing in `model/` changes).

Errors from code generation, the compiler, the image checks or the probe
go to the command window and to a dialog.

## The component models

| Model | Kind | Replaces (hand-written reference) |
|---|---|---|
| `ecu_sensors` | Simulink | volts to units, the 5 V correction, end-of-line trims, debounced range faults (`sensors.c`) |
| `ecu_safety` | Simulink | the trip decision (`safety_check`) |
| `ecu_mode` | Stateflow | the engine state machine: OFF, WAIT, CRANK, RUN, SHUTDOWN (`mode.c` `mode_cmd`) |
| `ecu_gov` | Simulink | speed governor, PI with droop and start ramp (`govern.c`) |
| `ecu_railset` | Simulink | rail setpoint table (`rail_set_bar`) |
| `ecu_rail` | Simulink | rail-pressure PI on the metering valve (`rail.c`) |
| `ecu_soi` | Simulink | start-of-injection table (`inject_soi_btdc`) |
| `ecu_injdur` | Simulink | injector law, fuel to energising time (`inject_dur_us`) |
| `ecu_boostg` | Stateflow | boost-rail overvoltage trip, latched (`boostg_step`) |
| `ecu_boostm` | Stateflow | boost-rail warnings, high and low (`boostm_step`) |
| `ecu_egrg` | Stateflow | EGR stall: coast, retry, lock out (`egrg_step`) |
| `ecu_wifg` | Stateflow | water-in-fuel debounce (`wifg_step`) |
| `ecu_underg` | Stateflow | underspeed warning (`underg_step`) |
| `ecu_relay` | Stateflow | main relay and after-run (`relay_step`) |
| `ecu_j1939` | Simulink | the J1939 PGNs' data: EEC1, ET1, EFL/P1, HOURS (`j1939.c`) |
| `ecu_mucur` | Simulink | metering valve current loop, the inner stage of rail → current → PWM (`actuate.c` `mu_step`) |
| `ecu_egrpos` | Simulink | EGR valve position PID, derivative on the measurement (`egrp_step`) |
| `ecu_spdst` | Stateflow | speed states: OFF, IDLE, OPERATING, STEADY; the governor's idle input (`spdst_step`) |
| `ecu_sensaux` | Simulink | pin 79, charge-air temperature: the coolant's NTC table and front end, its own range fault (`sens_aux_step_1ms`, decisions log 33/34) |
| `ecu_deb` | Stateflow | a fault's debounce and healing, one chart with an instance per diagnosis: the 18 of `diag.h` (`deb_step`) |
| `ecu_musup` | Simulink | the metering valve's supervision: trust, coil learning, fallback (`mu_sup_step`, decisions log 34/41) |
| `ecu_muclose` | Simulink | the closed-valve duty on the learned coil (`mu_close_duty`) |
| `ecu_lamps` | Simulink | which faults light Protect (`fault_lamps`) |
| `ecu_crank` | Simulink | the 60-2 crank decoder and the cam-wheel learning (`crank_edge`, `crank_cam`, `crank_poll`, decisions log 39/41) |
| `ecu_crankrd` | Simulink | rpm, angle, next angle and us per degree from the decoder's state |
| `ecu_egrtgt` | Simulink | the EGR target position by fuel, from `actuate.c`'s table (zeros until the emissions calibration) |
| `ecu_diag` | Simulink | the 18 diagnosis conditions and the coolant protection: EGR, metering valve, rail, speed, oil, battery 15.0 / 9.5 V, coolant 100 / 104 °C, coolant level, underspeed stop at 1310 rpm, ECU voltage 15 / 10 V, the stop switch (`diag_cond`, decisions log 40, 60) |

They have no rate of their own (sample-time independent). They take the
rate of whatever task calls them.

**What stays hand-written C, on purpose:** the parts that are driven by
bytes or by microsecond interrupts: the injector stage's peak-and-hold
(`firmware/stm32/inj_logic.c`, decisions log 41),
the fault memory and event log, the DM1/DM2/DM4 transport and requests,
UDS, ISO-TP, the bootloader, flash storage, and the chip drivers
(`firmware/stm32`). They are already tested; a model would add nothing.

## The models and the schematic

The models see volts, amps and switch states. The chip layer turns ADC
counts into those with the scaling in `firmware/stm32/board.h`; the sensor
models turn volts into units with the front-end values in
`firmware/core/sensors.c`. `./verify.sh` checks every row below against
the prototype schematic (`prototype/check_io.py`, decisions log §54, §55).
It starts from the pin the firmware reads, through `board.h`'s channel list
and ST's pin data, so it checks the circuit the code uses: a changed
resistor, or two channels swapped, fails it. The pins and alternate
functions themselves are `build.py --check`'s.

| ECU pin | Signal | Prototype front end | Constant | Model |
|---|---|---|---|---|
| 33 | Coolant temperature, NTC | R625 2.49k pull-up to 5V_SENSOR_A, R626/R627 100k/160k, R628 1k, C617 22 nF | `NTC_PULLUP` 2490, `NTC_LOAD` 260k (`sensors.c`); `G_RATIO` 16/26 | `ecu_sensors` |
| 79 | Charge-air temperature, NTC | R629 2.49k to 5V_SENSOR_A, R630/R631 100k/160k, R632 1k | the same | `ecu_sensaux` |
| 35 | Rail pressure | R607/R608 10k/16k, R609 1k | `G_RATIO` 16/26 | `ecu_sensors` |
| 37 | EGR position, potentiometer | R635/R636 100k/160k, R637 1k | `G_RATIO` 16/26 | `ecu_sensors` |
| 80 | Oil pressure | U604 INA592, G = ½, against sensor ground 36 | `G_DIFF` 0.5 | `ecu_sensors` |
| 41 | Boost pressure | U601 INA592, G = ½, against sensor ground 34 | `G_DIFF` 0.5 | `ecu_sensors` |
| — | 5 V reference for the ratiometric correction | R207/R208 10k/15k on 5V_MAIN; the sensor supplies U204–U206 (TPS7B4253) track 5V_MAIN | `G_5V_MON` 15/25 | `ecu_sensors`, `ecu_sensaux` |
| 04 | Battery, pin 04 (V_BAT_1R), on PA0 | R601/R602 120k/10k, R603 1k | `G_VBAT` 10/130 | `ecu_diag`, `ecu_mucur`, `ecu_musup`, `ecu_muclose` |
| — | Injector boost rail | R438 + R439 2 × 499k, R440 24.9k, C421 10 nF | `G_BOOST_MON` 24.9/1022.9 | `ecu_boostg`, `ecu_boostm` |
| — | Metering valve current | R501 50 mΩ, U501 INA181A1 (gain 20) | `A_PER_V_MU` 1.0 A/V | `ecu_mucur`, `ecu_musup`, `ecu_diag` |
| — | EGR motor current | R507 20 mΩ, U503 INA181A1 | `A_PER_V_EGR` 2.5 A/V | `ecu_egrg`, `ecu_diag` |
| — | Injector current, banks A/B | R428 5 mΩ, U406/U407 INA181A1 | `A_PER_V_INJ` 10 A/V | (hand-written injector stage) |

Every threshold a model compares a measurement with is inside what its
circuit can read (ADC full scale 3.3 V):

| Measurement | Readable up to | Highest threshold in a model |
|---|---|---|
| sensor inputs through 10k/16k or 100k/160k | 5.36 V | 4.8 V, range fault high |
| oil and boost pressure through the INA592 | 6.6 V | 4.8 V |
| battery | 42.9 V | 15.0 V, battery high |
| boost rail | 135.6 V | 106 V, the trip |
| metering valve current | about 3.28 A (the INA181 on 3.3 V) | 3.0 A, `DG_MU_MAX_A` |
| EGR motor current | about 8.2 A | 5.0 A, the stall |

An open NTC reads 4.95 V through the 2.49k and 260k (range fault high);
an open pressure sensor or potentiometer reads 0 V (range fault low).

Measured, not used: pin 06, the EGR bridge's own feed (R604/R605, PA1),
and VBAT_MON (R308/R309, PB12, after the reverse-battery FET).

The switches and outputs, also checked by `check_io.py`:

| Signal | On the board | In the firmware |
|---|---|---|
| ignition (71), water in fuel (21) | NPN buffer: input high pulls the pad low | `!pin_get`: 1 = on |
| stop (25), diagnosis (14), droop | 10k to 5 V at the input, contact to ground, NPN buffer | `pin_get`: 1 = contact closed |
| coolant level (43) | the same; the switch is closed with the level OK | `!pin_get`: `clt_low` 1 = open |
| main relay (50) | buffer, always enabled, to a low-side FET; pin 71 closes it too | high = relay held |
| boost cutoff | a diode into the TPS40210's DIS/EN | high = converter stopped |
| EGR bridge (59 +, 81 −) | two half-bridge drivers, `EGR_EN` on both shutdown inputs | `egr_duty` > 0 drives 59 against 81: + opens |
| metering valve (88) | low-side driver to the FET over the 50 mΩ shunt | high = coil on; the current sampled mid on-time |
| crank (52 +, 74 −) | comparator, not inverting | a tooth's centre is a falling edge |
| cam (46) | open-collector sensor, pulled up | its active edge is falling |
| injectors | low sides 73, 29, 07 = cylinders 1, 2, 3 (Bosch); banks: 03 for 1 and 3, 05 for 2 | cylinder k fires `INJ_LS_k`; cylinder 2 on bank B |

## Changing something

**Edit the models in Simulink** (any `ecu_*.slx`), save, then press
**Generate code** and **Build firmware**. Then **Run all checks**:
- **The back-to-back test** compares every model with its hand-written
  reference. If you changed behaviour on purpose, it reports the
  difference. Then change the C reference to match, or retire it.
- **The scenarios** check the engine still starts, holds 1500 rpm and stops.

Constants come from the firmware's C headers (`ecu_params.m`) when a model
is built from its script (`mdl_<name>.m`). The scripts lay a model out
from scratch: running `build_all` **overwrites edits made in Simulink**.
On 7 Dec 2026 every model was exactly what its script builds (rebuilt from
the scripts, all 113 generated files came out identical). Keep it so: an
edit made in Simulink goes into the model's script too, or the next
`build_all` of that model, which a calibration change needs, undoes it.

Code generation (`lib/mb.m`): ERT, reusable functions with root I/O as
arguments, inlined parameters, single precision, ARM Cortex-M, C99,
utilities in `firmware/gen/shared/`, each model's constants in its own
files (`GenerateSharedConstants` off). Every `gen_code` run starts from an
empty work folder, so the C depends on the models alone; one model can be
generated on its own on any PC. The generated C is committed, so the
firmware builds without MATLAB. To study how one model becomes C,
`study_report('ecu_gov')` opens Embedded Coder's report for it (block to C
and back, the code's size and stack), generated in a scratch folder.

## How it is proven

`./verify.sh` runs all of this except the two MATLAB steps; `--matlab`
adds them.

| Test | What it shows |
|---|---|
| `gen_code({}, 'check')` (`--matlab`) | **the flashed code is what the models generate**: every model generated again into a scratch folder, every file the same as `firmware/gen` apart from the date and version stamp lines |
| `firmware/sim` unit tests, built with `ECU_MODEL` | every firmware unit test passes on the generated code |
| SIL scenarios, `ECU_LIB=libecu_model` | the 19 engine scenarios pass on it |
| `test/run_b2b.sh` | each generated model against its hand-written C, on millions of random inputs. The PI loops, injector law, trip decision, all nine charts, the sensor conversion, the J1939 bytes, both cascade loops, the diagnoses, the metering supervision, the lamps and the crank decoder agree **exactly**; the rail-setpoint and start-of-injection tables within one or two units in the last place (the EGR target table, all zeros until its calibration, exactly) |
| `test/sim_ecu25kva.m` | the whole model, closed loop, five runs and 51 checks: start, load, stop, the stop switch held (970/31), the sensor chain, the injection, the J1939 frames; the protection (coolant level, coolant 100 / 104 °C, Protect, the DSE's shutdown); the metering reading lost and the boost rail at 110 V; the crank signal lost; the battery at 9.2 V (158/1, the DSE's shutdown) |
| `firmware/stm32/test_image.py` | the image built from this code is one the bootloader accepts |
| `test/sweep_models.m`, `test/sweep_sim_diags.m` | a diagnostic sweep, run by hand: every model compiled with strict checks (unconnected ports, overflow, bounds, algebraic loops), and both closed-loop runs with run-time overflow, saturation, bounds and range checking; every warning listed by kind. 7 Dec 2026: every model compiles clean; the runs raise only single-precision rounding notices (off on purpose in the project's settings), on simulation-only blocks: three plant gains, the battery and boost-rail profiles |

**Precision notices are off on purpose** (`lib/mb.m`): single precision is the
design, and a constant such as 0.04 is held as the nearest float, exactly as
the C's 0.04f is. **The top model puts its folders on the path as it loads**,
so it can be opened from anywhere.

The tables differ in the last place because Simulink's interpolation
orders its arithmetic differently from `table.h`. The back-to-back test
builds with `-ffp-contract=off`, because with fused multiply-add the
compiler, not the model, can move a result by one unit in the last place.

## Flashing it

**Build firmware** produces `firmware/stm32/build/app_model_signed.hex`:
these models' code plus the hand-written C and the STM32 chip layer.
Flash it with **Flash (ST-LINK)** or **Flash (J-Link)**, or over USB or
CAN with the service tool (`firmware/stm32/README.md`). It has been
compiled, linked and checked on the PC; it has not yet run on a board.

## The chip itself: `mcu/mcu_g474.slx`

A separate model of the prototype's STM32G474VET6, built on the STM32
Microcontroller Blockset: its pins, clock, ADCs and TIM20 PWM as blocks,
with the board's own pins and scaling. Unlike the models above it
generates a whole program, `main()` and drivers included, from the
CubeMX project `mcu/ecu25kva_g474/ecu25kva_g474.ioc`: a bring-up
program, flashed instead of the ECU firmware. `mcu/mdl_mcu_g474.m`
builds it and `mcu/test_mcu_g474.m` checks it (37 checks; the last two
generate the program with CubeMX and compile it with GCC, without
flashing). The STM32 tools must be registered first (`stm32setup`, or
the commands in the guide's section 4); build with `model/mcu` as
MATLAB's current folder.
`docs/mcu-model-guide.md` explains it and lists the points to note.
