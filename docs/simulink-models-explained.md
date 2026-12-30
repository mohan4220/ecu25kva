# The Simulink Models, Explained Simply, and How to Build Them Yourself

This guide goes with the two-week learning plan ([learning-plan.md](learning-plan.md)).
It explains the 27 Simulink models that hold the ECU's logic, in plain words,
one by one. For each model it shows how to build your own copy in MATLAB and
test it.

By the end you should be able to:

- say what each model does, what goes in and what comes out;
- build the simple ones yourself, by clicking or by script;
- test your copy against the project's model and see that they agree;
- explain how a model becomes the C code that runs on the chip.

Every name, number and formula here is taken from the model scripts
(`model/mdl_ecu_*.m`) and the C headers they read (`firmware/core/*.h`).
Nothing in the project was changed to write this guide.

---

## 1. The big idea in six points

1. **A model is one job of the ECU.** For example: "decide whether to stop
   the engine" or "turn fuel into injector open time". Each model has the
   same inputs and outputs as one function in the hand-written C in
   `firmware/core`.
2. **Scripts build the models.** Each model `ecu_xxx.slx` is made by a script
   `mdl_ecu_xxx.m`. Nobody draws them by hand. `build_all.m` runs every script.
   So the script is the real source: an edit made only in Simulink is lost the
   next time the scripts run.
3. **The numbers come from the C.** `ecu_params.m` reads every constant
   (gains, limits, tables) from the C header files, so the model and the C
   always use the same values. `P = ecu_params();` gives you all of them,
   for example `P.GOV_KP` is 0.5.
4. **Each model becomes C code.** `gen_code.m` asks Embedded Coder to write C
   for each model into `firmware/gen/ecu_xxx/`. That generated C is what the
   chip runs (the `app_model` build).
5. **The glue calls them every millisecond.** `firmware/core/model_glue.c`
   calls each generated function, for example `ecu_safety_step(...)`, from
   the main 1 ms loop. One model is different: the crank decoder `ecu_crank`
   runs on every crank tooth and cam edge.
6. **Each model is proven equal to the C.** `model/test/run_b2b.sh` (the
   "back-to-back" test) feeds the same random inputs to the generated C and
   to the hand-written C for 2,000,000 steps. Their outputs must be identical.

```
 mdl_ecu_xxx.m  --build_all-->  ecu_xxx.slx  --gen_code-->  firmware/gen/ecu_xxx/*.c
   (script)                     (the model)                  (C for the chip)
                                                                   |
 firmware/core/model_glue.c  calls ecu_xxx_step() every 1 ms  <----+
                                                                   |
 run_b2b.sh: generated C == hand-written C, 2,000,000 steps   <----+
```

---

## 2. Safe practice: three rules

You will build your own copies. Keep the project's models untouched:

1. **Work in your own folder, outside the project.** For example a new folder
   called `simulink-practice` in your Documents. Make it MATLAB's current
   folder (`cd`) before you simulate, so Simulink's build files (the `slprj`
   folder) land there.
2. **Give your models new names:** `my_safety`, `my_rail`, and so on.
3. **Never run `mb.new` or `build_all` for practice.** `mb.new('ecu_safety')`
   deletes `model/ecu_safety.slx` and starts it again. `build_all` rebuilds all
   27 models. Both are for real changes only, followed by `gen_code` and
   `./verify.sh`.

You may freely **open** the project's models to look at them. Close them
without saving.

---

## 3. Starting a new model (every time)

Paste this into the MATLAB Command Window. Change the path to where the
project is on your PC.

```matlab
addpath('C:\path\to\ecu25kva\model')        % the model scripts and ecu_params
addpath('C:\path\to\ecu25kva\model\lib')    % the helpers: mb, mfun, sfb
cd('C:\path\to\simulink-practice')          % your own folder
P = ecu_params();                           % every constant, read from the C
m = 'my_safety';
new_system(m); open_system(m);
mb.config(m);                               % the project's settings (saves nothing)
```

`mb.config` only changes settings; it does not save or delete anything. Save
your model yourself with `save_system(m)` (it saves in your current folder).

What the settings mean (you can see them all with **Ctrl+E**, Model Settings):

| Setting | Value | In plain words |
|---|---|---|
| Solver | Fixed-step, discrete, step 0.001 | the model runs once every 1 ms, like the ECU's main loop |
| Stop time | 10 | a simulation lasts 10 s unless you change it |
| System target file | `ert.tlc` | Embedded Coder: writes C for a microcontroller |
| Hardware | ARM Compatible, ARM Cortex-M | the chip family (STM32G474 is a Cortex-M4F) |
| Default data type | `single` | 32-bit floating point: the chip has hardware for it |
| Code interface | Reusable function | the same code can run several copies (`ecu_deb` runs 18) |
| Default parameter behaviour | Inlined | numbers like 0.5 are written straight into the C |
| Non-finite numbers | off | no extra code for NaN and infinity |
| Generate shared constants | off | each model keeps its own tables, so one model can be regenerated alone |

**One rule matters most: use `single`, never `double`.** A Constant block
starts as `double`. Set its **Output data type** to `single` (or `uint8` for
on/off flags). A `double` on this chip is done slowly in software.

---

## 4. The four ways the models are built

All 27 models use one of four building styles, or a mix.

| Style | What it looks like | Models |
|---|---|---|
| **A. Lookup table** | one table block: a curve given as points | `ecu_railset`, `ecu_soi`, `ecu_egrtgt` |
| **B. Plain blocks** | Sum, Gain, Product, Switch, Saturation, Unit Delay wired together | `ecu_injdur`, `ecu_rail`, `ecu_gov` (and the input of `ecu_spdst`) |
| **C. MATLAB Function block** | a block that holds a few lines of MATLAB code | `ecu_safety`, `ecu_sensors`, `ecu_sensaux`, `ecu_crank`, `ecu_crankrd`, `ecu_muclose`, `ecu_mucur`, `ecu_musup`, `ecu_egrpos`, `ecu_diag`, `ecu_lamps`, `ecu_j1939` |
| **D. Stateflow chart** | boxes (states) and arrows (transitions) | `ecu_mode`, `ecu_deb`, `ecu_wifg`, `ecu_underg`, `ecu_boostg`, `ecu_boostm`, `ecu_egrg`, `ecu_relay`, `ecu_spdst` |

### 4.1 How a model remembers: the Unit Delay

A model that only calculates (like `ecu_safety`) needs no memory. A
controller does: an integrator must remember its last value.

In Simulink, memory is a **Unit Delay** block (Library: Discrete). Its output
is whatever went into it **one step (1 ms) earlier**. So the pattern is:

```
 new value = old value + change        old value = Unit Delay(new value)
```

The ECU models use it in two ways:

- **In block models** (`ecu_rail`, `ecu_gov`): a Unit Delay feeds back the
  integrator's last value.
- **In MATLAB Function models** (`ecu_mucur`, `ecu_egrpos`, `ecu_sensors`):
  the code has an input like `integ` (the old value) and an output like
  `integ_n` (the new value); a Unit Delay outside the block connects
  `integ_n` back to `integ`.

A Stateflow chart remembers by itself: which state it is in and its local
counters are kept from one step to the next.

If you wire a feedback loop **without** a Unit Delay, Simulink stops with an
"algebraic loop" error: the block would need its own answer to work out its
answer.

### 4.2 Recipe A: a lookup table

1. Library Browser (**View > Library Browser**), **Sources > In1**: drag in
   one input. Double-click it, **Signal Attributes > Data type: single**.
2. **Lookup Tables > 1-D Lookup Table**. Double-click it:
    - **Breakpoints 1**: the x points, for example `[6.5 8.5 9.5 10.5 14.5 16.5 18.5 20.5 25.5 26.5]`
    - **Table data**: the y points, the same count
    - **Interpolation method**: Linear point-slope
    - **Extrapolation method**: Clip (below the first point, give the first
     value; above the last, the last value)
    - **Use last table value for inputs at or above last breakpoint**: on
    - **Data Types** tab: set table, breakpoints, fraction, intermediate and
     output all to `single`.
3. **Sinks > Out1**: one output, data type `single`.
4. Wire In1 → table → Out1.

### 4.3 Recipe B: plain blocks

The blocks you need, all in the Library Browser:

| Block | Library | What it does |
|---|---|---|
| Sum | Math Operations | adds; with signs `+-` it subtracts the second input |
| Gain | Math Operations | multiplies by a fixed number |
| Product | Math Operations | multiplies two signals; with `*/` it divides |
| Sqrt, Abs, MinMax | Math Operations | square root, absolute value, the larger or smaller |
| Saturation | Discontinuities | holds a signal between a lower and an upper limit |
| Switch | Signal Routing | passes input 1 if input 2 is not zero, else input 3 (set **Criteria** to `u2 ~= 0`) |
| Relational Operator | Logic and Bit Operations | compares: `>`, `<=`, ... gives 1 or 0 |
| Data Type Conversion | Signal Attributes | changes type, for example single to `uint32` |
| Unit Delay | Discrete | the value one step ago (memory) |
| Constant | Sources | a fixed value (set its data type!) |

### 4.4 Recipe C: a MATLAB Function block

1. **User-Defined Functions > MATLAB Function**. Drag it in and double-click.
   An editor opens.
2. Type the function. The first line names the inputs and outputs. Put
   `%#codegen` on the second line (it tells MATLAB this code will become C).
3. Set each input's and output's type: in the editor, **Edit Data** (the
   Symbols pane and Property Inspector open); click each name and set
   **Type** to `single` or `uint8`.
4. Add an In1 for each input and an Out1 for each output; wire them in order.

**Or by script,** with the project's helper (it only adds a block):

```matlab
src = sprintf(['function why = decide(rpm, crank_fault, ignition, running)\n' ...
               '%%#codegen\n' ...
               '...the code...\n']);
mfun(m, 'decide', src, containers.Map( ...
    {'rpm','crank_fault','ignition','running','why'}, ...
    {'single','uint8','uint8','uint8','uint8'}));
```

**Rules for code that becomes C:** write numbers as `single(1650)` or
`uint8(1)`, never plain doubles in calculations; loop counters `int32`; no
growing arrays.

### 4.5 Recipe D: a Stateflow chart

1. **Stateflow > Chart**. Drag it in and double-click.
2. Chart settings (right-click the background, **Properties**):
   **Action language: MATLAB**; **Update method: Discrete**;
   **Sample time: -1**; tick **Execute (enter) chart at initialization**.
3. Add the data (**Modeling > Symbols Pane**, or the Model Explorer): each
   input (scope Input), output (Output) and counter (Local), each with its
   type. Inputs and outputs appear as ports on the chart; wire In1 and Out1
   blocks to them.
4. Draw the **states** (rounded boxes) and type each one's label inside
   (an example follows this list). `entry:` runs once when the chart enters
   the state; `during:` runs on every step while it stays.
5. Draw the **transitions** (arrows). The label is
   `[condition]{action}`, for example `[wif ~= 0]{n = uint16(1);}`: if the
   condition is true, do the action and move.
6. Draw the **default transition** (an arrow from nowhere into the first
   state). It says where the chart starts.
7. When several arrows leave one state, the small number on each is its
   **execution order**: 1 is checked first. Right-click an arrow,
   **Execution Order**, to set it.

An example state label (from `ecu_wifg`):

```
WET
entry: raise = uint8(1); drop = uint8(0);
```

**Or by script,** with the project's helper `sfb` (it only adds blocks):

```matlab
ch = sfb.chart(m, 'WaterInFuel', {'wif','uint8'}, {'raise','uint8'; 'drop','uint8'});
sfb.local(ch, 'n', 'uint16');
dg = sfb.state(ch, 'DRYING\nentry: raise = uint8(0); drop = uint8(0);\nduring: n = n + 1;', [40 60 200 80]);
...
sfb.tr(ch, dg, wg, '[wif ~= 0]{n = uint16(1);}', 1);
```

**A chart sets an output only when an action runs.** That is why each state's
`entry:` sets every output: the output then keeps that value for as long as
the chart stays in the state.

### 4.6 The quickest way to build any model by script

Every model has its script. To build your own copy of any of them:

1. Copy `model/mdl_ecu_xxx.m` into your practice folder and rename it
   `my_xxx.m`.
2. Inside, change the first line to `function my_xxx(P)` and
   `m = 'ecu_xxx';` to `m = 'my_xxx';`.
3. Replace `mb.new(m);` with `new_system(m); mb.config(m);`.
4. Replace `mb.finish(m);` with
   `Simulink.BlockDiagram.arrangeSystem(m); save_system(m);`.
5. Run `P = ecu_params(); my_xxx(P); open_system('my_xxx')`.

**Not for the three lookup tables** (`ecu_railset`, `ecu_soi`,
`ecu_egrtgt`): their scripts call `mdl_ecu_lookup.m`, which uses `mb.new`
and `mb.finish` and would save your copy into the project's `model` folder.
Build those by hand with recipe A; it takes two minutes.

Read the script line by line as it runs. Each `mb.b` adds one block, each
`mb.l` one wire, each `mb.k` one constant.

---

## 5. How to test a model

### 5.1 A test bench model

Make a second model that feeds your model and shows its outputs:

1. `new_system('tb_safety'); mb.config('tb_safety'); open_system('tb_safety')`.
2. **Ports & Subsystems > Model**. Double-click it, set **Model name** to
   `my_safety`. Its ports appear.
3. Feed each input from a **Constant** (with the right data type) or a
   **Step** (a value that jumps at a set time). For a Step, set its output
   data type too.
4. Show each output on a **Display** (a number) or a **Scope** (a graph over
   time).
5. Press **Run**. Change a Constant and run again.

### 5.2 Compare your copy with the project's model

Put **two** Model blocks in the test bench: one for `my_safety`, one for the
project's `ecu_safety`. Feed both from the same sources. Subtract their outputs
with a Sum block (`+-`) into a Display. If your copy is right, it shows 0.
This only reads `ecu_safety`; it changes nothing.

### 5.3 The project's own checks (for the real models)

From Git Bash in the project folder:

- `sh model/test/run_b2b.sh`: generated C against hand-written C, every model.
- `./verify.sh --matlab`: everything, including regenerating the C from the
  models and checking it matches `firmware/gen`.

---

## 6. The 27 models, one by one

Each card says:

- **What it does**, in plain words;
- **Ins and outs**, with types and units;
- **How it works**, step by step;
- **Build it**, the blocks or code;
- **Numbers**, the values it uses (from `P = ecu_params()`);
- **Try it**, inputs with the outputs you should see.

The models are in learning order, easiest first. "Plan day" points to the
day in the learning plan where the model belongs.

Under each card's title is the model as it is saved, printed from MATLAB
(`model/ecu_xxx.slx`), and for a Stateflow model also the inside of its chart.
The scripts place the blocks and states; Stateflow places the arrow labels
itself, so a few labels overlap in the prints. Open the model in Simulink to
see any picture closely: the governor (`ecu_gov`) in particular is easier to
read on screen.

The four control loops (B1, B2, D2, D4) have a second picture: the model
drawn as a PID block diagram (`docs/draw_pid.py`), easier to follow than the
print.

### Group A: start here

#### A1. `ecu_safety`: should the engine stop now?

<div markdown="1" style="break-inside: avoid">

![ecu_safety as saved](img/models/ecu_safety.png)

*`ecu_safety.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** every millisecond, checks three reasons to cut the fuel at
  once, most serious first. It matches `safety_check` in `safety.c`.
  Plan day 5.
- **Ins:** `rpm` (single, rev/min), `crank_fault` (uint8, 1 = the crank signal
  is lost), `ignition` (uint8, 1 = key on), `running` (uint8, 1 = engine in
  RUN).
- **Out:** `why` (uint8): 0 = no trip, 1 = overspeed, 2 = crank signal lost
  while running, 3 = ignition off.
- **How it works:**
    1. If `rpm` > 1650: `why` = 1.
    2. Otherwise, if running and the crank signal is lost: `why` = 2.
    3. Otherwise, if the ignition is off: `why` = 3.
    4. Otherwise: `why` = 0.
- **Build it:** style C, one MATLAB Function block:

```matlab
function why = decide(rpm, crank_fault, ignition, running)
%#codegen
if rpm > single(1650)
    why = uint8(1);
elseif running ~= 0 && crank_fault ~= 0
    why = uint8(2);
elseif ignition == 0
    why = uint8(3);
else
    why = uint8(0);
end
```

- **Numbers:** `OVERSPEED_RPM` 1650 (below the DSE controller's own 1680 and
  1710 rpm trips, so the ECU acts first).
- **Try it:** rpm 1700 → 1. rpm 1500, running 1, crank_fault 1 → 2. rpm 1500,
  everything fine but ignition 0 → 3. rpm 1500, ignition 1, no fault → 0.
  rpm 1700 with ignition 0 → 1 (overspeed is checked first).
- **This is the best first model to build.** Then look at what it became:
  `firmware/gen/ecu_safety/ecu_safety.c` has the same three `if`s, with
  `1650.0F`.

#### A2. `ecu_railset`: how much rail pressure for this much fuel?

<div markdown="1" style="break-inside: avoid">

![ecu_railset as saved](img/models/ecu_railset.png)

*`ecu_railset.slx` as saved: one 1-D Lookup Table between its input and its output.*

</div>


- **What it does:** looks up the rail pressure target from the fuel quantity.
  More fuel, higher pressure. `rail_set_bar` in `rail.c`. Plan day 9.
- **In:** `fuel_mg` (single, mg per injection). **Out:** `set_bar` (single,
  bar).
- **How it works:** a curve through 10 points, straight lines between them,
  flat beyond the ends.
- **Build it:** recipe A (section 4.2) with
    - x = `P.RAIL_Q` = 6.5, 8.5, 9.5, 10.5, 14.5, 16.5, 18.5, 20.5, 25.5, 26.5 mg
    - y = `P.RAIL_P` = 827, 838, 885, 994, 994, 1046, 1108, 1147, 1156, 1171 bar
- **Try it:** 15 mg → 1007 bar (between 14.5 mg / 994 bar and 16.5 mg /
  1046 bar). 5 mg → 827 bar (clipped). 30 mg → 1171 bar (clipped).

#### A3. `ecu_soi`: when should injection start?

<div markdown="1" style="break-inside: avoid">

![ecu_soi as saved](img/models/ecu_soi.png)

*`ecu_soi.slx` as saved: one 1-D Lookup Table between its input and its output.*

</div>


- **What it does:** looks up the start of injection, in crank degrees before
  top dead centre (BTDC), from the fuel quantity. `inject_soi_btdc` in
  `inject.c`. Plan day 10.
- **In:** `fuel_mg` (single). **Out:** `soi_deg` (single, ° BTDC).
- **Build it:** recipe A with
    - x = `P.SOI_Q` = 6.5, 8.5, 11.5, 14.5, 17.0, 18.5, 20.5, 26.5 mg
    - y = `P.SOI_D` = 11.5, 12.4, 13.5, 15.5, 15.9, 16.0, 14.6, 14.2 °
- **Try it:** 15 mg → 15.58°. 20 mg → 14.95°.

#### A4. `ecu_egrtgt`: how far should the EGR valve open?

<div markdown="1" style="break-inside: avoid">

![ecu_egrtgt as saved](img/models/ecu_egrtgt.png)

*`ecu_egrtgt.slx` as saved: one 1-D Lookup Table between its input and its output.*

</div>


- **What it does:** looks up the exhaust gas recirculation valve's target
  opening from the fuel quantity. Plan day 11.
- **In:** `fuel_mg`. **Out:** `target_pct` (single, % open).
- **Build it:** recipe A with x = `P.EGR_Q` = 0, 45 and y = `P.EGR_T` = 0, 0.
- **Note:** the table is all zeros: the EGR valve stays shut until someone
  calibrates it for emissions. The model exists so that calibration only needs
  new numbers.
- **Try it:** any fuel → 0 %.

#### A5. `ecu_injdur`: how long to open the injector?

<div markdown="1" style="break-inside: avoid">

![ecu_injdur as saved](img/models/ecu_injdur.png)

*`ecu_injdur.slx` as saved.*

</div>


- **What it does:** turns the fuel quantity and the rail pressure into the
  injector's energising time. Higher pressure pushes fuel faster, so the
  injector needs less time. `inject_dur_us` in `inject.c`. Plan day 10.
- **Ins:** `fuel_mg` (single), `rail_bar` (single). **Out:** `dur_us`
  (uint32, microseconds).
- **How it works:**

```
p   = max(rail_bar, 100)                  the formula needs some pressure
dur = 323 + fuel_mg / (0.00191 × √p)      dead time + the time for the fuel
dur_us = whole part of (dur + 0.5)        rounded to the nearest µs
dur_us = 0 if fuel_mg <= 0                no fuel, no pulse
```

- **Build it:** style B:
    1. In1 `fuel_mg`, In1 `rail_bar`, Out1 `dur_us` (uint32).
    2. MinMax (max, 2 inputs) of `rail_bar` and a Constant 100 (single).
    3. Sqrt → Gain 0.00191.
    4. Product with signs `*/`: input 1 `fuel_mg`, input 2 the Gain output.
     That is fuel ÷ (0.00191 × √p).
    5. Sum (`++`) with a Constant 323; Sum (`++`) with a Constant 0.5.
    6. Data Type Conversion to `uint32`, rounding **Zero** (cuts off the
     fraction, as C does).
    7. Relational Operator `>`: `fuel_mg` > Constant 0.
    8. Switch (criteria `u2 ~= 0`): input 1 the conversion, input 2 the
     comparison, input 3 a Constant 0 of type `uint32`. Into `dur_us`.
- **Numbers:** `INJ_DEAD_US` 323 µs (the time before fuel flows),
  `INJ_K` 0.00191 mg/µs per √bar, `INJ_RAIL_MIN` 100 bar. Measured on the
  old ECU.
- **Try it:** 20 mg at 1000 bar → 654 µs. 30 mg at 994 bar → 821 µs.
  10 mg at 50 bar → 847 µs (50 bar is raised to 100). 0 mg → 0.

### Group B: controllers with memory

Four models are control loops of the PID kind: `ecu_rail` and `ecu_gov` here,
`ecu_mucur` (D2) and `ecu_egrpos` (D4) further on. Each has a second picture
under its saved model: the same model drawn as a PID block diagram, with the
P, I and D paths, the models' own block names, and the gains from the C
headers in blue. The picture below shows how the four connect. What P, I and
D mean is in the learning plan, "Before Day 8: PID in plain words".

<div markdown="1" style="break-inside: avoid">

![How the four control loops connect](img/pid/cascade.png)

*How the four loops connect. Shaded: the four PID models; grey: tables and
other models; white: the engine and the circuits.*

</div>

#### B1. `ecu_rail`: hold the rail pressure on target

<div markdown="1" style="break-inside: avoid">

![ecu_rail as saved](img/models/ecu_rail.png)

*`ecu_rail.slx` as saved.*

</div>


<div markdown="1" style="break-inside: avoid">

![ecu_rail as a PID diagram](img/pid/rail.png)

*The same model as a PID diagram: block names from `mdl_ecu_rail.m`, gains
from `rail.h` (blue).*

</div>


- **What it does:** a PI controller. It compares the rail pressure with its
  target (from `ecu_railset`) and sets the metering valve command. `rail.c`.
  Plan day 9.
- **Ins:** `set_bar`, `rail_bar` (single, bar), `rst` (uint8, 1 = start
  again from zero). **Out:** `duty` (single, 0 to 1): the valve command;
  0 = no current, valve fully open; 1 = full current (1.8 A), valve shut.
- **Why the error is "rail − set":** our metering valve is normally open
  (`METER_NC` = 0). More current closes it and lets less fuel into the pump.
  So when the pressure is too high, the command must go **up**.
- **How it works, every 1 ms:**

```
err   = rail_bar − set_bar
integ = (rst ? 0 : integ_old) + err × 0.01 × 0.001,  kept between 0 and 1
duty  = integ + 0.002 × err,                          kept between 0 and 1
```

- **Build it:** style B:
    1. Sum `+-`: `rail_bar` minus `set_bar` → `err`.
    2. Unit Delay `integ_z` (initial 0): the old integral.
    3. Switch `integ_prev` (criteria `u2 ~= 0`): input 1 Constant 0, input 2
     `rst`, input 3 `integ_z`. On reset the integral starts from 0.
    4. `err` → Gain 0.01 (`RAIL_KI`) → Gain 0.001 (`DT`, one step in seconds).
    5. Sum `++` of `integ_prev` and that → Saturation 0..1 → back into
     `integ_z` (this is the feedback through the Unit Delay).
    6. `err` → Gain 0.002 (`RAIL_KP`).
    7. Sum `++` of the saturated integral and the P part → Saturation 0..1 →
     `duty`.
- **Numbers:** `RAIL_KP` 0.002 per bar, `RAIL_KI` 0.01 per bar-second, `DT`
  0.001 s. Both gains are calibration values to be tuned on the engine.
- **Try it:** first step `rst` = 1, then 0. `set_bar` 1000:
    - `rail_bar` 1050 (too high): `duty` starts at 0.1 and rises by 0.0005 each
    millisecond. It reaches 1 after about 1.8 s, because nothing in this test
    lowers the pressure.
    - `rail_bar` 950 (too low): `duty` stays 0 (the valve wide open).
- **Lesson:** this test has no pump in it, so the integral just keeps
  growing. In the full simulation (`model/test/sim_ecu25kva.m`) the pressure
  responds and the loop settles.

#### B2. `ecu_gov`: hold the engine at 1500 rpm

<div markdown="1" style="break-inside: avoid">

![ecu_gov as saved](img/models/ecu_gov.png)

*`ecu_gov.slx` as saved.*

</div>

<div markdown="1" style="break-inside: avoid">

![ecu_gov as a PID diagram](img/pid/gov.png)

*The same model as a PID diagram: block names from `mdl_ecu_gov.m`, gains
from `govern.h` (blue). The setpoint blocks are drawn as one grey box.*

</div>


- **What it does:** the speed governor: compares the speed with its target and
  sets the fuel. It also ramps the target up gently after start, gives a lower
  target when droop is on, and holds idle. `govern.c`. Plan day 8.
- **Ins:** `rpm` (single), `droop` (uint8, from the droop switch on pin 23),
  `rst` (uint8, 1 on entering RUN), `fuel0` (single, the fuel to start from:
  the 30 mg used while cranking), `rpm0` (single, the speed at that moment),
  `idle` (uint8, 1 = hold the warm-up idle). **Outs:** `fuel` (single, mg),
  `set` (single, the target rpm used).
- **How it works, every 1 ms:**
    1. **Ramp:** on reset the target starts from the speed reached,
     `min(rpm0, 1500)`. Each step it rises by 500 rpm/s × 0.001 s = 0.5 rpm,
     up to 1500 (or 1000 at idle).
    2. **Droop target:** with droop on, the target is
     `1500 × (1 − 0.04 × fuel_old / 34)`: at full load (34 mg) that is
     1440 rpm. It uses the **previous** step's fuel (a Unit Delay), because the
     fuel is what this model is working out: using this step's fuel would be
     an algebraic loop.
    3. `sp` = the smaller of the ramp and the droop target. `err = sp − rpm`.
    4. **Integral:** on reset start from `fuel0` (so the fuel does not jump:
     "bumpless"); then add `2.0 × 0.001 × err`; keep between 0 and 45 mg.
    5. `fuel = integral + 0.5 × err`, kept between 0 and 45 mg.
- **As a formula:** the controller is
  C(z) = 0.5 + 0.002·z/(z − 1): a gain of 0.5 mg per rpm plus 0.002 mg per
  rpm added up every millisecond.
- **Build it:** style B, about 40 blocks: Sum, Gain, MinMax, Switch,
  Saturation and three Unit Delays (`set_z` for the ramp, `fuel_z` for the
  droop, the integral). It is the largest block model. The governor guide
  ([governor-model-guide.md](governor-model-guide.md)) lists every block and
  explains each one; build it by script (section 4.6) and read along.
- **Numbers:** `GOV_RPM_SET` 1500, `GOV_KP` 0.5 mg/rpm, `GOV_KI`
  2.0 mg/(rpm·s), `GOV_RAMP_RPM_S` 500, `GOV_IDLE_RPM` 1000, `GOV_DROOP` 0.04
  (4 %), `FUEL_RATED_MG` 34 (assumed fuel at 20 kW), `FUEL_MAX_MG` 45
  (assumed).
- **Try it:** `rst` 1 on the first step, then 0, with `fuel0` 30 and
  `rpm0` 1490. `rpm` held at 1490, droop 0, idle 0. `set` climbs from 1490 to 1500 in
  20 ms; the fuel rises by about 5 mg as the error reaches 10 rpm, then keeps
  creeping up by 0.02 mg per ms until it hits 45 mg (again: no engine in the
  test).
- **To see it with an engine:** `model/explain_gov.m` runs the governor with
  the engine's speed equations and checks every number in the governor guide.

### Group C: Stateflow charts (states and timers)

All the timers below count steps. One step is 1 ms, so "2000" means 2 s.

#### C1. `ecu_wifg`: water in fuel, without false alarms

<div markdown="1" style="break-inside: avoid">

![ecu_wifg as saved](img/models/ecu_wifg.png)

*`ecu_wifg.slx` as saved: its ports wired to the Stateflow chart `WaterInFuel`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart WaterInFuel](img/models/ecu_wifg_chart.png)

*Inside the chart `WaterInFuel`: its states and transitions.*

</div>


- **What it does:** the water-in-fuel sensor (pin 21) can flicker. This chart
  only reports water after it has been seen for 2 s without a break, and only
  clears after 2 s dry. `wifg_step`. Plan day 5.
- **In:** `wif` (uint8, 1 = water seen). **Outs:** `raise` (1 = raise the
  warning), `drop` (1 = clear it).
- **States:** four. In DRYING and WETTING a counter `n` counts the steps; a
  change of `wif` restarts it.
- **Build it:** recipe D, one local `n` (uint16), these states and arrows:

| State | Label to type in the box |
|---|---|
| DRYING (start here) | `DRYING` / `entry: raise = uint8(0); drop = uint8(0);` / `during: n = n + 1;` |
| DRY | `DRY` / `entry: raise = uint8(0); drop = uint8(1);` |
| WETTING | `WETTING` / `entry: raise = uint8(0); drop = uint8(0);` / `during: n = n + 1;` |
| WET | `WET` / `entry: raise = uint8(1); drop = uint8(0);` |

(Each `/` is a new line in the box.)

| From | To | Arrow label | Order |
|---|---|---|---|
| DRYING | WETTING | `[wif ~= 0]{n = uint16(1);}` | 1 |
| DRYING | DRY | `[n + 1 >= uint16(2000)]` | 2 |
| DRY | WETTING | `[wif ~= 0]{n = uint16(1);}` | 1 |
| WETTING | DRYING | `[wif == 0]{n = uint16(1);}` | 1 |
| WETTING | WET | `[n + 1 >= uint16(2000)]` | 2 |
| WET | DRYING | `[wif == 0]{n = uint16(1);}` | 1 |
| (default) | DRYING | `{n = uint16(0); raise = uint8(0); drop = uint8(0);}` | |

- **Numbers:** `WIF_MS` 2000.
- **Try it:** a Step on `wif` from 0 to 1 at 1 s: `raise` becomes 1 at about
  3 s. A Pulse Generator that flickers faster than 2 s never raises it.
- **This is the best first chart to build.** It is small and has every
  Stateflow idea: states, entry and during, a counter, conditions, order.

#### C2. `ecu_deb`: one fault's debounce and healing

<div markdown="1" style="break-inside: avoid">

![ecu_deb as saved](img/models/ecu_deb.png)

*`ecu_deb.slx` as saved: its ports wired to the Stateflow chart `Debounce`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart Debounce](img/models/ecu_deb_chart.png)

*Inside the chart `Debounce`: its states and transitions.*

</div>


- **What it does:** a fault condition must last `deb_ms` before the fault
  becomes active, and be gone for `heal_ms` before it clears. One chart,
  used 18 times, once for each diagnosis. `deb_step`. Plan day 11.
- **Ins:** `cond` (uint8, the raw condition from `ecu_diag`), `deb_ms`,
  `heal_ms` (uint16). **Out:** `act` (uint8, 1 = fault active).
- **States:** CLEAR (`act` = 0) and ACTIVE (`act` = 1), with a counter `n`.
    - CLEAR → ACTIVE: `[cond ~= 0 && n + 1 >= deb_ms]`
    - ACTIVE → CLEAR: `[cond == 0 && n + 1 >= heal_ms]`
    - While in a state, `n` counts the steps the condition has been the "other"
    way, and goes back to 0 when it returns.
- **Numbers:** each diagnosis has its own times in `diag.c`, for example
  coolant stop 2000 / 0 ms, low battery 10000 / 0 ms, stop switch 2500 / 0 ms,
  coolant level 5000 / 1000 ms. A heal time of 0 clears at once.
- **Try it:** `deb_ms` 500, `heal_ms` 0; `cond` 1 from 1 s: `act` becomes 1
  at 1.5 s. `cond` back to 0: `act` is 0 on the next step.

#### C3. `ecu_underg`: underspeed warning

<div markdown="1" style="break-inside: avoid">

![ecu_underg as saved](img/models/ecu_underg.png)

*`ecu_underg.slx` as saved: its ports wired to the Stateflow chart `Underspeed`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart Underspeed](img/models/ecu_underg_chart.png)

*Inside the chart `Underspeed`: its states and transitions.*

</div>


- **What it does:** warns when the engine runs below 1350 rpm for 4 s, and
  clears when it is above 1400 rpm for 1 s. Only while `armed` (the engine
  running and settled). `underg_step`. Plan day 8.
- **Ins:** `rpm` (single), `armed` (uint8). **Outs:** `raise`, `drop`.
- **States:** DISARMED (`drop` = 1); ARMED, which holds MID, LOW_COUNT, LOW,
  HIGH_COUNT and HIGH. Below 1350 rpm the chart goes to LOW_COUNT and counts;
  after 4000 steps it is LOW (`raise` = 1). Above 1400 rpm it goes to
  HIGH_COUNT and counts; after 1000 steps it is HIGH (`drop` = 1). Between the
  two it is MID and changes nothing.
- **New idea: a state inside a state.** ARMED contains five states. The arrow
  ARMED → DISARMED (`[armed == 0]`) leaves from whichever inner state is
  active.
- **Numbers:** `UNDERSPEED_RPM` 1350, `UNDERSPEED_MS` 4000,
  `UNDERSPEED_CLEAR_RPM` 1400, `UNDERSPEED_CLEAR_MS` 1000.
- **Try it:** `armed` 1, `rpm` 1340: `raise` = 1 after 4 s. Then `rpm` 1410:
  `drop` = 1 after 1 s.

#### C4. `ecu_boostg`: the injector boost rail is too high: shut it off

<div markdown="1" style="break-inside: avoid">

![ecu_boostg as saved](img/models/ecu_boostg.png)

*`ecu_boostg.slx` as saved: its ports wired to the Stateflow chart `BoostGuard`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart BoostGuard](img/models/ecu_boostg_chart.png)

*Inside the chart `BoostGuard`: its states and transitions.*

</div>


- **What it does:** the injectors are opened from a boosted supply (about
  100 V). If it goes above 106 V for 20 ms, this chart turns the boost
  converter off and keeps it off. `boostg_step`. Plan day 10.
- **Ins:** `v_rail` (single, volts), `shut` (uint8, 1 = the firmware wants it
  off anyway). **Outs:** `dis` (1 = boost converter disabled), `trip`
  (1 for one step when it latches).
- **States:** one parent state Guard containing OK → HIGH → LATCHED.
    - OK → HIGH: `[v_rail > 106]`, start counting.
    - HIGH → OK: `[v_rail <= 106]`.
    - HIGH → LATCHED: after 20 steps; `trip` = 1.
    - LATCHED has **no way out**: it stays off until the ECU restarts.
    - Guard's `during:` sets `dis = shut || latched` on every step.
- **Numbers:** `BOOST_OV_V` 106, `BOOST_OV_MS` 20.
- **Try it:** `v_rail` 110 from 1 s: `dis` = 1 at about 1.02 s and stays 1
  even when `v_rail` returns to 100.

#### C5. `ecu_boostm`: boost rail warnings, high and low

<div markdown="1" style="break-inside: avoid">

![ecu_boostm as saved](img/models/ecu_boostm.png)

*`ecu_boostm.slx` as saved: its ports wired to the Stateflow chart `BoostWarnings`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart BoostWarnings](img/models/ecu_boostm_chart.png)

*Inside the chart `BoostWarnings`: its states and transitions.*

</div>


- **What it does:** two warnings. High: the boost rail above 104 V for 2 s.
  Low: while fuelling, the rail between 0 and 80 V for 0.5 s (the injectors
  may not open properly). `boostm_step`. Plan day 10.
- **Ins:** `v_rail` (single), `fuelling` (uint8). **Outs:** `hi_raise`,
  `hi_drop`, `lo_raise`, `lo_drop`.
- **New idea: parallel states.** The chart has two regions, HIGH and LOW, that
  run **at the same time** (drawn with dashed borders; set the chart's
  decomposition to **Parallel (AND)**). Each holds the same four states as
  `ecu_wifg`: CLEARING, CLEAR, SETTING, SET.
- **Numbers:** `BOOST_HIGH_V` 104, `BOOST_HIGH_MS` 2000, `BOOST_LOW_V` 80,
  `BOOST_LOW_MS` 500.
- **Try it:** `v_rail` 105: `hi_raise` = 1 after 2 s. `fuelling` 1, `v_rail`
  70: `lo_raise` = 1 after 0.5 s.

#### C6. `ecu_egrg`: EGR valve stall protection

<div markdown="1" style="break-inside: avoid">

![ecu_egrg as saved](img/models/ecu_egrg.png)

*`ecu_egrg.slx` as saved: its ports wired to the Stateflow chart `EgrStallGuard`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart EgrStallGuard](img/models/ecu_egrg_chart.png)

*Inside the chart `EgrStallGuard`: its states and transitions.*

</div>


- **What it does:** if the EGR motor draws more than 5 A for 1.5 s, it is
  stuck. The chart lets it rest for 5 s, tries again, and after the third
  stall locks it off. `egrg_step`. Plan day 11.
- **In:** `i_egr` (single, amps). **Outs:** `off` (1 = do not drive the EGR
  motor), `raise` (1 for one step at a stall).
- **States:** Guard containing NORMAL, COAST and LOCKED.
    - A counter `hot` rises while the current is above 5 A and falls when it is
    not.
    - NORMAL → COAST when `hot` reaches 1500; counts the stall.
    - COAST counts down 5000 steps, then back to NORMAL.
    - NORMAL → LOCKED instead, on the third stall. LOCKED has no way out.
- **Numbers:** `EGR_STALL_A` 5, `EGR_STALL_MS` 1500, `EGR_COOL_MS` 5000,
  `EGR_STALL_TRIES` 3.
- **Try it:** `i_egr` 6 A from 0 to 2 s, then 0: `off` = 1 at 1.5 s and 0
  again at 6.5 s. Three such stalls lock it off for good. If you hold 6 A
  the whole time, it stalls again the moment it leaves COAST: in the test the
  current never falls while the motor rests, but in the ECU it does.

#### C7. `ecu_relay`: the main relay and the after-run

<div markdown="1" style="break-inside: avoid">

![ecu_relay as saved](img/models/ecu_relay.png)

*`ecu_relay.slx` as saved: its ports wired to the Stateflow chart `MainRelay`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart MainRelay](img/models/ecu_relay_chart.png)

*Inside the chart `MainRelay`: its states and transitions.*

</div>


- **What it does:** keeps the ECU's main relay closed while the key is on.
  After the key goes off it keeps the relay closed a little longer (the
  "after-run") so the ECU can save its data, then lets go. `relay_step`.
  Plan day 11.
- **Ins:** `ignition`, `stopped` (engine stopped), `written` (data saved),
  all uint8. **Outs:** `relay` (1 = keep the relay closed), `afterrun`
  (1 = in after-run), `save` (1 for one step: save the data now).
- **States** (inside a parent state Relay):

```
OFF --ignition on--> HELD --ignition off, save = 1--> AFTER_RUN
                      ^                                   |
                      +------- ignition back on ----------+
AFTER_RUN --> OFF  when (stopped and written) or after 60 s
```

- **Numbers:** `AFTERRUN_MAX_MS` 60000 (never hold the relay more than 60 s
  after the key is off).
- **Try it:** `ignition` 1 then 0 at 2 s, `stopped` 1, `written` 0 →
  `relay` stays 1 until 62 s. With `written` 1 at 3 s, `relay` goes 0 at 3 s.

#### C8. `ecu_spdst`: which speed state are we in?

<div markdown="1" style="break-inside: avoid">

![ecu_spdst as saved](img/models/ecu_spdst.png)

*`ecu_spdst.slx` as saved: its ports wired to the Stateflow chart `SpeedStates`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart SpeedStates](img/models/ecu_spdst_chart.png)

*Inside the chart `SpeedStates`: its states and transitions.*

</div>


- **What it does:** sorts the engine speed into OFF, IDLE, OPERATING and
  STEADY. It tells the governor when to hold the warm-up idle. `spdst_step`.
  Plan day 8.
- **Ins:** `rpm`, `target` (single), `running` (uint8), `idle_ms` (uint32,
  how long to idle after start). **Outs:** `idle` (uint8, to the governor),
  `state` (uint8: 0 OFF, 1 IDLE, 2 OPERATING, 3 STEADY).
- **Before the chart:** two blocks, Sum (`rpm − target`) and Abs, give
  `e`, how far the speed is from the target.
- **States:**
    - OFF → IDLE when running and `idle_ms` > 0; OFF → OPERATING when running
    with no idle time.
    - IDLE (`idle` = 1) → OPERATING after `idle_ms`.
    - OPERATING → STEADY when the speed stays within ±15 rpm for 1 s.
    - STEADY → OPERATING when the speed is off by more than 30 rpm.
    - Any state → OFF when not running.
- **Numbers:** `SPD_BAND_RPM` 15, `SPD_STEADY_MS` 1000.
- **Try it:** `running` 1, `idle_ms` 0, `target` 1500, `rpm` 1505: `state` 2,
  then 3 after 1 s. `rpm` 1540: back to 2.

#### C9. `ecu_mode`: the engine's main state machine

<div markdown="1" style="break-inside: avoid">

![ecu_mode as saved](img/models/ecu_mode.png)

*`ecu_mode.slx` as saved: its ports wired to the Stateflow chart `EngineMode`.*

</div>

<div markdown="1" style="break-inside: avoid">

![inside the chart EngineMode](img/models/ecu_mode_chart.png)

*Inside the chart `EngineMode`: its states and transitions.*

</div>


- **What it does:** the engine's life: OFF, WAIT, CRANK, RUN, SHUTDOWN. The
  firmware sends commands; the chart only moves when the move is allowed.
  `mode_cmd` in `mode.c`. Plan day 5.
- **Ins:** `cmd` (uint8: 1 wake, 2 crank, 3 run, 4 shut down, 5 reset),
  `ignition`, `phased` (uint8, 1 = crank and cam agree on the engine's
  position), `rpm` (single). **Out:** `mode` (uint8: 0 OFF, 1 WAIT, 2 CRANK,
  3 RUN, 4 SHUTDOWN).
- **States:** a parent state Engine holds OFF, WAIT, CRANK and RUN; SHUTDOWN
  is outside it.
    - OFF → WAIT: `cmd == 1` and ignition on.
    - WAIT → CRANK: `cmd == 2`.
    - CRANK → RUN: `cmd == 3`, phased, and `rpm` ≥ 400.
    - Engine → SHUTDOWN: `cmd == 4`, from any of the four.
    - `cmd == 5` resets Engine to OFF (also from SHUTDOWN).
    - SHUTDOWN → Engine: `cmd == 1`, ignition on, and the ignition has been
    off with the engine stopped for at least 500 ms.
- **Numbers:** `RUN_RPM` 400, `IGN_OFF_MS` 500.
- **Try it:** `ignition` 1; `cmd` 1 → `mode` 1; `cmd` 2 → 2; `cmd` 3 with
  `phased` 0 → stays 2 (not allowed yet); with `phased` 1 and `rpm` 450 → 3.

### Group D: the metering valve and the EGR valve

These are MATLAB Function blocks; the ones with memory use the Unit Delay
pattern of section 4.1.

#### D1. `ecu_muclose`: what command shuts the valve?

<div markdown="1" style="break-inside: avoid">

![ecu_muclose as saved](img/models/ecu_muclose.png)

*`ecu_muclose.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** works out the PWM duty that drives the metering valve
  fully shut, for the coil resistance that has been learned and the battery
  voltage now. Used to stop the fuel. `mu_close_duty`. Plan day 9.
- **Ins:** `r` (single, learned coil ohms), `v_bat` (single, volts).
  **Out:** `duty` (single, 0 to 1).
- **How it works:**

```
rc   = r kept between 1.85 and 6.91 Ω
c    = 1 × rc / 3.75                       (the shut command, scaled by the coil)
vb   = v_bat if 6..18 V, otherwise 13.5 V   (do not trust a silly reading)
duty = c × 6.75 / vb, kept between 0 and 1
```

6.75 V is the voltage across a 3.75 Ω coil at its full 1.8 A.

- **Numbers:** `MU_R_LO` 1.85, `MU_R_HI` 6.91, `MU_R_NOM` 3.75,
  `MU_V_FULL` 6.75, `MU_V_NOM` 13.5, `MU_VBAT_MIN` 6, `MU_VBAT_MAX` 18.
- **Try it:** `r` 3.75, `v_bat` 13.5 → 0.5. `v_bat` 12 → 0.5625 (a lower
  battery needs a longer on-time). `v_bat` 0 → 0.5 (the reading is ignored).

#### D2. `ecu_mucur`: turn a current command into PWM

<div markdown="1" style="break-inside: avoid">

![ecu_mucur as saved](img/models/ecu_mucur.png)

*`ecu_mucur.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>

<div markdown="1" style="break-inside: avoid">

![ecu_mucur as a PID diagram](img/pid/mucur.png)

*The code inside the block, drawn as a PID diagram: the feedforward on top,
then P and I. `integ_z` is the Unit Delay outside the block. Gains from
`actuate.h` (blue).*

</div>


- **What it does:** the metering valve's inner current loop. `ecu_rail` asks
  for a current; this model sets the PWM duty on pin 88 so the coil carries
  that current. `mu_step` in `actuate.c`. Plan day 9.
- **Ins:** `cmd` (single, 0 to 1 of 1.8 A), `i_meas` (single, measured
  amps), `valid` (uint8, 1 = the measurement can be used), `v_bat`
  (single). **Out:** `duty` (single, 0 to 1).
- **How it works:**
    1. **Feedforward:** `ff = cmd × 6.75 / vb`, the duty that Ohm's law says
     will give the current (vb as in D1).
    2. If the measurement is not valid: `duty = ff` (kept 0..1), and the
     integral is reset.
    3. Otherwise: `err = cmd − i_meas / 1.8`; the integral adds
     `10 × err × 0.001`, kept within ±0.5;
     `duty = ff + integral + 0.1 × err`, kept 0..1.
- **Numbers:** `MU_KP` 0.1, `MU_KI` 10, `MU_INTEG_MAX` 0.5, `MU_I_FULL` 1.8 A.
- **Try it:** `cmd` 0.5, `valid` 0, `v_bat` 13.5 → 0.25.

#### D3. `ecu_musup`: can we trust the valve's current reading?

<div markdown="1" style="break-inside: avoid">

![ecu_musup as saved](img/models/ecu_musup.png)

*`ecu_musup.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** watches the metering valve's current measurement. If the
  reading is impossible, it stops using it and drives the valve on Ohm's law
  alone. It also learns the coil's real resistance, which changes with
  temperature. `mu_sup_step`. Plan day 9.
- **Ins:** `cmd`, `duty_prev`, `v_bat`, `i_mu` (single), `i_valid`,
  `act_open`, `act_over` (uint8: the open-circuit and over-current faults are
  active), `r_p` (single, the old learned resistance), `bad_p` (uint16, the
  old bad-reading counter). **Outs:** `cmd_out` (single), `meas` (uint8,
  1 = the reading is trusted), `r_n`, `bad_n` (the new values, fed back
  through Unit Delays).
- **How it works:**
    1. A reading is "odd" if the coil is driven yet carries almost no current,
     or carries more than 3 A. Odd readings count up `bad`.
    2. **Trusted** if valid, `bad` under 10 ms, and no open or over-current
     fault.
    3. **Learn** the coil: `r = duty × v_bat / i`, kept 1.85..6.91 Ω, smoothed
     with 0.001 per step (about 1 s), only when the battery is believable,
     `i` ≥ 0.9 A and 0.05 < duty < 0.95.
    4. **Not trusted:** `cmd_out = cmd × r / 3.75`, so the feedforward in
     `ecu_mucur` still gives about the right current on the learned coil.
- **Numbers:** `MU_DISTRUST_MS` 10, `MU_R_LEARN_A` 0.9, `MU_R_ALPHA` 0.001,
  `DG_MU_MAX_A` 3.

#### D4. `ecu_egrpos`: move the EGR valve to its target

<div markdown="1" style="break-inside: avoid">

![ecu_egrpos as saved](img/models/ecu_egrpos.png)

*`ecu_egrpos.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>

<div markdown="1" style="break-inside: avoid">

![ecu_egrpos as a PID diagram](img/pid/egrpos.png)

*The code inside the block, drawn as a PID diagram: P, I, and a D taken from
the measured position through a filter. The three `1/z` are the Unit Delays
outside the block. Gains from `actuate.h` (blue).*

</div>


- **What it does:** a PID controller for the EGR valve position. It drives
  the valve's motor through an H-bridge, so the duty can be positive (open)
  or negative (close). `egrp_step`. Plan day 11.
- **Ins:** `target`, `pos` (single, % open), `enable` (uint8). **Out:**
  `duty` (single, −0.95 to +0.95).
- **How it works:**
    1. If not enabled, or the target is 2 % or less: `duty` = 0 (coast; the
     valve's spring shuts it) and the memory is reset.
    2. Otherwise P + I + D:
        - P = 0.02 × error;
        - I adds 0.1 × error × 0.001 each step, and stops adding when the
       output is at its limit ("anti-windup");
        - D uses the change in the **measured position**, not the error, so a
       jump in the target does not kick the motor; it is smoothed by 0.1 per
       step.
    3. `duty` kept within ±0.95 (the bridge needs a short off time each cycle).
- **Memory:** three Unit Delays: `integ_z`, `prev_z` (the last position),
  `dfilt_z` (the smoothed derivative).
- **Numbers:** `EGR_KP` 0.02, `EGR_KI` 0.1, `EGR_KD` 0.0005, `EGR_D_ALPHA`
  0.1, `EGR_DUTY_MAX` 0.95, `EGR_CLOSED_PCT` 2.
- **Note:** with the EGR target table all zeros (A4), this controller always
  coasts today.

### Group E: the sensors

#### E1. `ecu_sensors`: volts into engine values

<div markdown="1" style="break-inside: avoid">

![ecu_sensors as saved](img/models/ecu_sensors.png)

*`ecu_sensors.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** turns five sensor voltages into engine values, checks
  each for a broken wire or short, and holds a safe value while one is
  faulty. `sensors.c`. Plan day 4.
- **Ins:** `v` (single, 5 values: coolant, oil, rail, boost, EGR position,
  the volts at the sensor pins), `v_5v` (single, the measured 5 V sensor
  supply), `gain`, `offset` (single, 6 values each: end-of-line trims; 1 and
  0 when untrimmed). **Outs:** `val` (single, 5 values in °C, kPa, bar,
  kPa, %), `fmi` (uint8, 5 values: 0 good, 3 voltage high, 4 voltage low).
- **How it works, for each channel:**
    1. **Correct for the 5 V supply:** sensors give a share of their supply. If
     the supply reads 4.9 V, every reading is scaled by 5 / 4.9. (A supply
     reading outside 4.5..5.5 V is ignored and 5 V assumed.)
     `vr = (v × gain + offset) × 5 / v5`.
    2. **Range check:** above 4.8 V is FMI 3 (voltage too high); below the
     channel's low limit (0.1 V for coolant, 0.2 V for the
     others) is FMI 4. It must last 100 ms to set and 100 ms to clear.
    3. **Convert:**
        - coolant is a thermistor (NTC): its resistance is worked out from the
       2.49 kΩ pull-up and the 260 kΩ divider beside it, then looked up in
       Bosch's table of resistance against temperature (straight lines between
       points on a log scale);
        - the others are straight lines from 0.5 V to 4.5 V: oil 0..1000 kPa,
       rail 0..1800 bar, boost 50..400 kPa, EGR 0..100 %.
    4. **Faulty:** the value is replaced by a safe default: coolant 90 °C, oil
     300 kPa, rail 1000 bar, boost 100 kPa, EGR 0 %.
- **Memory:** Unit Delays carry each channel's fault counter, FMI and last
  value.
- **Build it:** by script (section 4.6). Its MATLAB Function holds all the
  code; open the block to read it.
- **Try it:** `v_5v` 5, trims 1 and 0:
    - oil 2.5 V → 500 kPa; rail 2.5 V → 900 bar; boost 2.5 V → 225 kPa;
    - coolant 0.444 V → 90 °C; 2.49 V → 20 °C;
    - oil 4.9 V → after 100 ms `fmi` 3 and the value 300 kPa.

#### E2. `ecu_sensaux`: the charge-air temperature (pin 79)

<div markdown="1" style="break-inside: avoid">

![ecu_sensaux as saved](img/models/ecu_sensaux.png)

*`ecu_sensaux.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** the same as the coolant channel of E1, for the
  charge-air temperature sensor: the same thermistor table and front end, its
  own range check. `sens_aux_step_1ms`. Plan day 4.
- **Ins:** `v`, `v_5v` (single). **Outs:** `val` (single, °C), `fmi`
  (uint8).
- **Numbers:** `SENS_AUX_DEFAULT` 40 °C while faulty.
- **Check from the bench data:** the test bench's pin 79 values, 45 303 Ω
  and 89.28 Ω, read −40.0 °C and 129.9 °C in this table: the table's own
  points are 45 313 Ω at −40 °C and 89 Ω at 130 °C.

### Group F: the crank and cam

#### F1. `ecu_crankrd`: speed and angle from the decoder

<div markdown="1" style="break-inside: avoid">

![ecu_crankrd as saved](img/models/ecu_crankrd.png)

*`ecu_crankrd.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** reads the crank decoder's memory (F2) and gives the
  engine speed, the crank angle, the angle of the next tooth and the time per
  degree. Plan day 6.
- **Ins:** `a` (uint32, 8 values) and `b` (uint8, 33 values): the decoder's
  state, packed. **Outs:** `rpm`, `angle`, `next_angle`, `us_per_deg`
  (single).
- **How it works:**
    - `rpm` = (degrees of the last 6 teeth ÷ their total µs) × 10⁶ ÷ 6, once 6
    tooth times are known. Degrees per second ÷ 6 is revolutions per minute.
    - `angle` = revolution × 360 + tooth count × 6 (one tooth is 6°).
    - `next_angle` = `angle` + 6, or + 18 at the gap (two teeth are missing).
    - `us_per_deg` = 10⁶ / (rpm × 6).
- **Try it, in numbers:** at 1500 rpm one tooth (6°) takes 666.7 µs; six
  teeth are 36° in 4000 µs = 9000 °/s; 9000 ÷ 6 = 1500 rpm. `us_per_deg` =
  111.1.

#### F2. `ecu_crank`: the 60-2 crank decoder

<div markdown="1" style="break-inside: avoid">

![ecu_crank as saved](img/models/ecu_crank.png)

*`ecu_crank.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** the crank wheel has 60 tooth positions with 2 teeth
  missing (the "gap"). This model finds the gap, counts teeth, and learns the
  cam wheel's pattern so it knows which of the two crank turns it is in (a
  four-stroke cycle is two turns). `crank_edge`, `crank_cam`, `crank_poll`
  in `crank.c`. Plan day 6.
- **Runs on events, not every millisecond:** `ev` 0 = a crank tooth, 1 = a
  cam edge, 2 = a timeout check; `t_us` (uint32) is the time of the event.
- **Ins and outs:** the decoder's state comes in as `a_in` (uint32, 8) and
  `b_in` (uint8, 33) and goes out as `a`, `b`. The model has no memory of its
  own, so the C and the model share one state layout.
- **The rules, simply:**
    1. A tooth that comes in less than half the previous tooth's time is noise:
     ignored.
    2. A tooth more than 1.5 times the previous tooth's time is the gap.
    3. Two gaps exactly 58 teeth apart: in sync.
    4. A gap in the wrong place, a missing gap, or no tooth for 50 ms: sync
     lost.
    5. Cam: each turn, it notes how many cam edges came and at which teeth. Two
     turns that look different teach it the wheel; from then on it knows the
     phase.
- **Careful with C behaviour:** the code copies exactly how C handles
  `uint32` time that wraps around, division that cuts off the fraction, and
  `uint8` counters that roll over at 255. MATLAB would otherwise saturate and
  round.
- **Build it:** read it, rather than rebuild it. It is the largest MATLAB
  Function (about 170 lines of script). Open `model/ecu_crank.slx` and the
  `step` block.
- **Numbers:** `CRANK_TEETH` 60, `CRANK_WIN` 6, `CRANK_TIMEOUT_US` 50000,
  `CRANK_CAM_TOL` 2, `CRANK_CAM_MISS` 2.

### Group G: faults and messages

#### G1. `ecu_diag`: the 18 fault conditions

<div markdown="1" style="break-inside: avoid">

<img src="img/models/ecu_diag.png" alt="ecu_diag as saved" width="320">

*`ecu_diag.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>



- **What it does:** checks 18 raw fault conditions every millisecond. Each
  one then goes through its own `ecu_deb` (C2), which decides when it becomes
  an active fault. Plan day 11.
- **Ins:** 29 signals: engine state, speed, battery, EGR, metering valve,
  rail, oil, coolant, the stop switch. **Out:** `c` (uint8, 18 values, 1 =
  the condition is present).
- **The 18 conditions**, each with its J1939 code (SPN/FMI) and the time it
  must last:

| # | Condition | SPN/FMI | Lasts |
|---|---|---|---|
| 1 | EGR driven (> 20 %) yet ≤ 0.1 A: open circuit | 2791/5 | 0.2 s |
| 2 | EGR commanded shut (< 5 %) yet above 35 % open | 2791/0 | 1 s |
| 3 | EGR driven hard (≥ 90 %) yet below 35 % open | 2791/7 | 1 s |
| 4 | metering valve driven yet under 0.05 A: open circuit | 1347/5 | 0.5 s |
| 5 | metering valve above 3 A | 1347/6 | 0.5 s |
| 6 | rail more than 150 bar **and** 25 % off target, running | 157/7 | 2 s |
| 7 | speed above 1590 rpm, running | 190/16 | 4 s |
| 8 | engine "stopped" yet oil above 200 kPa | 190/8 | 4 s |
| 9 | before cranking, oil between 100 and 200 kPa | 100/2 | 0.5 s |
| 10 | battery above 15.0 V | 168/16 | 10 s |
| 11 | battery below 9.5 V, running | 168/18 | 10 s |
| 12 | coolant above 100 °C | 110/16 | 2 s |
| 13 | coolant above 104 °C | 110/0 | 2 s |
| 14 | coolant level low (pin 43) | 111/18 | 5 s |
| 15 | speed at or below 1310 rpm (once settled) | 190/1 | 4 s |
| 16 | battery above 15 V | 158/0 | 5 s |
| 17 | battery below 10 V, running | 158/1 | 5 s |
| 18 | stop switch, held until the ignition cycles | 970/31 | 2.5 s |

- **Hysteresis:** for conditions 10 to 13, once the fault is active the
  limit moves a little (15.0 → 14.5 V, 9.5 → 10.0 V, 100 → 98 °C,
  104 → 102 °C), so a value sitting on the limit does not flicker the fault
  on and off. The block gets this from `bat_high_act` and the other `_act`
  inputs.
- **Build it:** read it in `model/mdl_ecu_diag.m`: each condition is one line.

#### G2. `ecu_lamps`: which faults stop the engine?

<div markdown="1" style="break-inside: avoid">

![ecu_lamps as saved](img/models/ecu_lamps.png)

*`ecu_lamps.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** looks at the list of active faults and sets the DM1
  lamp bits: red stop and "engine protect" for serious faults, amber for the
  rest. The DSE controller stops the engine on Protect. `fault_lamps`.
  Plan day 11.
- **Ins:** `spn` (uint32, 16 values), `fmi` (uint8, 16), `n` (uint8, how many
  are active). **Out:** `lamps` (uint8: 0x10 red, 0x04 amber, 0x01 protect).
- **How it works:** a table of 18 "stop" codes: speed (190 FMI 0, 1, 8),
  crank position (any), boost rail FMI 0, coolant (0, 3, 4), oil (2, 3, 4),
  rail (3, 4, 7), metering valve (any), ECU supply (0, 1), stop switch (31).
  If any active fault matches: red + protect. Any other active fault: amber.

#### G3. `ecu_j1939`: the numbers sent to the DSE controller

<div markdown="1" style="break-inside: avoid">

![ecu_j1939 as saved](img/models/ecu_j1939.png)

*`ecu_j1939.slx` as saved: its ports wired to one MATLAB Function block. The logic is the code inside the block.*

</div>


- **What it does:** packs values into the 8-byte CAN messages the DSE reads.
  `j1939.c`. Plan day 12.
- **Ins:** `rpm`, `clt_c`, `oil_kpa`, `intake_c` (single), the matching `_ok`
  flags (uint8), `engine_s` (uint32, engine seconds), `clt_low` (uint8).
  **Outs:** `eec1`, `et1`, `eflp1`, `hours`, `ic1` (uint8, 8 bytes each).
- **How it works:** every byte starts at 255 ("not available"). Then:
    - EEC1 bytes 4 and 5: speed in steps of 0.125 rpm, low byte first;
    - ET1 byte 1: coolant + 40 (1 °C per step);
    - EFL/P1 byte 4: oil pressure ÷ 4 (4 kPa per step); byte 8: coolant level,
    0 if low, otherwise 250 (100 %);
    - IC1 byte 3: charge-air temperature + 40;
    - HOURS bytes 1 to 4: engine hours in steps of 0.05 h (180 s);
    - a faulty sensor sends 254, J1939's "error" value.
- **Try it:** 1500 rpm → 12000 steps → bytes 224 and 46. Coolant 90 °C
  → 130. Oil 300 kPa → 75. Engine 3600 s → 20 (1 hour).

---

## 7. How the models work together

One millisecond, as a chain of who feeds whom:

```
 sensor volts --> ecu_sensors, ecu_sensaux --> temperatures, pressures, faults
 crank/cam edges --> ecu_crank --> ecu_crankrd --> rpm, angle
                                                      |
 rpm --> ecu_safety (stop now?)   ecu_mode (OFF..RUN)  ecu_spdst (idle?)  ecu_underg
                                                      |
 rpm, droop, idle --> ecu_gov --> fuel (mg)
                                   |
        +--------------+-----------+--------------+
        v              v           v              v
   ecu_railset      ecu_soi     ecu_injdur     ecu_egrtgt
   (target bar)    (when)      (how long)     (EGR target)
        |                                         |
   ecu_rail (PI) --> ecu_musup --> ecu_mucur --> pin 88 PWM      ecu_egrpos --> EGR motor
                     (trust?)      (current)                     ecu_egrg (stall guard)
 ecu_muclose: the shut command when stopping

 boost rail volts --> ecu_boostg (latch off), ecu_boostm (warnings)
 water sensor --> ecu_wifg            key --> ecu_relay (main relay, after-run)
 everything --> ecu_diag --> 18 x ecu_deb --> active faults --> ecu_lamps --> DM1
 values --> ecu_j1939 --> CAN to the DSE
```

The top model `model/ecu25kva.slx` (built by `mdl_ecu25kva.m`) shows the
whole ECU in one place:

- **TRIGGERS:** the scheduler: start-up, the cylinder-event interrupt, and
  the 1 ms, 20 ms, 500 ms, 1 s and 10 s tasks, as the firmware runs them;
- **MODEL:** the component models above, inside those tasks (as Model
  blocks): the same models the chip's code is generated from;
- **PLANT:** for simulation only, the engine, generator and fuel rail, and
  the sensor voltages they produce;
- **SCENARIO:** ignition at 0.5 s, cranking, 20 kW of load at 8 s, the stop
  switch at 16 s;
- **PROJECT:** buttons to generate the code, build, flash and run the checks.

`model/test/sim_ecu25kva.m` runs it and checks the results.

---

## 8. A practice plan alongside the learning plan

| Plan day | Read these cards | Build these yourself |
|---|---|---|
| 4: sensors | E1, E2 | (read E1's code) |
| 5: switches and stop path | A1, C1, C9 | **`my_safety`** (A1), **`my_wifg`** (C1) |
| 6: crank and cam | F1, F2 | work out F1's numbers by hand |
| 8: governor | B2, C3, C8 | `my_gov` by script (4.6) |
| 9: rail and valve | A2, B1, D1, D2, D3 | **`my_railset`** (A2), **`my_rail`** (B1), `my_muclose` (D1) |
| 10: injection and boost rail | A3, A5, C4, C5 | **`my_injdur`** (A5) |
| 11: EGR, relays, faults | A4, D4, C6, C7, C2, G1, G2 | `my_deb` (C2) |
| 12: CAN | G3 | work out G3's bytes by hand |

The five in **bold** are the ones to build by hand: one of each style, plus
a controller. For each, compare with the project's model (section 5.2) until
the difference reads 0. That is the same proof the project uses, in small.

---

## 9. Common mistakes and what you will see

| Mistake | What happens | Fix |
|---|---|---|
| A Constant left as `double` | a data type error, or doubles in the C | set its Output data type to `single` or `uint8` |
| Feedback without a Unit Delay | "algebraic loop" error | put a Unit Delay in the loop |
| Wrong step size | the integrator is 1000 times too fast or slow | `mb.config(m)`: fixed step 0.001 |
| Switch criteria left as `u2 >= Threshold` | the reset never works | set Criteria to `u2 ~= 0` |
| Chart output set in only some states | it keeps an old value | set every output in each state's `entry:` |
| Two arrows from one state in the wrong order | the wrong one wins | check each arrow's execution order |
| `uint8` counter past 255 | MATLAB stops at 255; C rolls over to 0 | keep counters wide enough (`uint16`) |
| Saving a change into a project `.slx` | lost at the next `build_all`; the C no longer matches | practise only on `my_` copies |

---

## 10. Words used in this guide

| Word | Meaning |
|---|---|
| Block | one box in a Simulink diagram, doing one thing |
| Port | a block's input or output connection |
| Signal | the value on a wire, new every step |
| Step | one run of the model: 1 ms here |
| `single` | a 32-bit decimal number |
| `uint8`, `uint16`, `uint32` | whole numbers from 0 up to 255, 65 535, about 4.29 billion |
| Unit Delay | gives the value from one step ago: the model's memory |
| Saturation | keeps a value between two limits |
| PI, PID | a controller: Proportional (now), Integral (adds up the past), Derivative (how fast it changes) |
| Anti-windup | stop the integral growing while the output is at its limit |
| Feedforward | the output worked out from physics before any feedback correction |
| Lookup table | a curve given as points, read with straight lines between them |
| State, transition | a situation the chart is in; an arrow that moves it to another |
| entry, during | actions run on entering a state, and on each step while in it |
| Debounce | wait until a condition has lasted a while before believing it |
| Hysteresis | different limits for turning on and off, so it does not flicker |
| Embedded Coder | the MATLAB tool that writes C from a model |
| Back-to-back test | same inputs to two versions; outputs must match |
| SPN, FMI | J1939's fault number (what) and failure mode (how) |
