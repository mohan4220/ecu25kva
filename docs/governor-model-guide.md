# The Speed Governor Model, `ecu_gov`: How It Works and How It Was Built

**For:** anyone learning how the ECU holds the genset at 1500 rpm: what
the governor model is for, how a signal goes through it, how it was
built, the arithmetic with real numbers, how it is simulated, turned
into C for the STM32 and tested. It starts from the basics and goes on
to the details. The tuning of its gains on the engine has its own guide,
*PID Tuning* (`pid-tuning.md`); this one explains the model itself.

**Where everything here comes from.** The model is `model/ecu_gov.slx`.
It is built by the script `model/mdl_ecu_gov.m`, its constants are read
from `firmware/core/govern.h`, and its C is `firmware/gen/ecu_gov/`.
Every number in sections 7 and 8 is produced and checked by one script,
which also draws this guide's pictures:

```matlab
cd C:\Users\<you>\ecu25kva\model
explain_gov        % about a minute; pictures and numbers in model/test/gov/
```

It builds its test set-ups in a temporary folder, so nothing in `model/`
or `firmware/` changes. On 17 December 2026 its 32 checks all passed.

**What cannot be known from the model.** The gains (P 0.5, I 2.0) are
placeholders tuned on the simulated engine, not on the real one. The
fuel limit (45 mg), the rated fuel (34 mg) and the droop (4 %) are
marked *assumed* in `govern.h`. How the real engine answers (turbocharger
lag, the ripple of each firing) is not in any model. These are settled
at bring-up, not here.

---

## 1. Objective: what the model is for

A diesel genset must turn at **1500 rpm**, because the alternator's
frequency is tied to its speed: 1500 rpm gives 50 Hz. The load on the
alternator changes all the time (lights, motors, a pump starting), and
every change pulls the speed away from 1500.

The governor is the part of the ECU that brings it back. It has one job:

- **In:** the engine speed, measured from the crank sensor, every 1 ms.
- **Out:** how much fuel to inject, in **mg per injection**.

If the speed is low, it injects more fuel; if high, less. That is all a
governor does, but how much more and how fast decide whether the speed
recovers in a fraction of a second, swings back and forth, or overshoots
into the 1650 rpm overspeed trip.

**The problem it solves, in numbers.** Switching on the set's full
20 kW takes 141 N·m from the engine at 1500 rpm. With the engine and
alternator's inertia of 2.0 kg·m², that slows it by about **676 rpm every
second** (`pid-tuning.md` §4.1). Without a governor, the speed would be
68 rpm low after 0.1 s and keep falling until the engine stalled. With
the governor, the speed dips by 56 rpm and is back inside ±15 rpm in
0.39 s (§8.4).

## 2. Importance: why a real ECU needs it

- **The power quality depends on it.** The set's governor class is
  ISO 8528-5 **G2** (KOEL's own figure): on a full-load step the speed
  may dip at most 10 %, must be back in the steady band within 5 s, and
  must stay within 1.5 % when steady.
- **It protects the engine.** A load rejection that the governor
  answers too slowly overshoots towards the **1650 rpm** trip, which
  stops the set.
- **Everything downstream uses its output.** The governor's fuel picks
  the rail pressure target (`ecu_railset`), becomes the injection time
  (`ecu_injdur`), and picks the EGR target (`ecu_egrtgt`). Its setpoint
  arms the underspeed checks and drives the speed states (`ecu_spdst`).
  A wrong fuel number is wrong everywhere.
- **It is the loop the DSE panel and the customer see.** Every other
  loop in the ECU serves this one.

## 3. Working principle: the signal flow, step by step

### 3.1 Where the governor sits

```
crank sensor (inductive, 60-2 wheel, pins 52/74)
   |  a pulse at every tooth
   v
ecu_crank ---> ecu_crankrd ---> speed n, rpm
                                     |
           +-------------------------+
           v
      +---------+   fuel m, mg per injection
      | ecu_gov |-------+-----> ecu_injdur  (injection time, us)
      +---------+       +-----> ecu_railset (rail target, bar) --> ecu_rail --> valve
        ^   ^   ^       +-----> ecu_egrtgt  (EGR target, %)
        |   |   |
        |   |   reset at RUN entry (ecu_mode): 30 mg, the speed reached
        |   idle (ecu_spdst)
        droop switch (pin 23)
```

The chip calls it every **1 ms**, from its SysTick interrupt, while the
engine is in **RUN** (`firmware/core/ecu.c`, line 1016). While cranking
the fuel is a fixed 30 mg instead (`FUEL_START_MG`, `inject.h`). On the
tick the engine enters RUN, the governor is **reset** with that 30 mg
and the speed the engine has reached, so it takes over without a jump
(line 411).

### 3.2 Inside the governor: five steps every millisecond

```
           +-------------------------+
 rpm0 ---->| 1. SETPOINT RAMP        |  n_set: from the RUN-entry speed
 rst  ---->|    +0.5 rpm every tick  |  up to 1500 (1000 while idling),
 idle ---->|                         |  500 rpm a second
           +------------+------------+
                        | n_set
                        v
           +-------------------------+       +-------------------------+
 rpm ----->| 3. ERROR                |<------| 2. TARGET               |<-- droop
           | e = min(n_set, n_tgt)   | n_tgt | 1500, or 1000 idling,   |<-- idle
           |       - n               |       | or 1500 (1 - 0.04 m/34) |<-- last tick's
           +------------+------------+       | with droop              |    fuel
                        | e (rpm)            +-------------------------+
             +----------+-----------+
             v                      v
 +-----------------------+   +-------------+
 | 4. I PART             |   | 5. P PART   |
 | I = I + 2.0 x e x dt  |   | 0.5 x e     |
 | clamped to 0..45 mg   |   |             |
 +-----------+-----------+   +------+------+
             |                      |
             +-------> (+) <--------+
                        |
                 clamp 0..45 mg
                        |
                        v
               fuel m, mg per injection
```

1. **Setpoint ramp.** The speed the governor aims for, `n_set`, does
   not jump to 1500 at RUN entry. It starts at the speed the engine has
   reached and rises by 0.5 rpm every tick, 500 rpm a second, up to
   1500 rpm (or 1000 rpm while the speed states ask for idle). Without
   it, RUN would begin with an error of about a thousand rpm and slam
   the fuel to its limit.
2. **Target.** Normally 1500 rpm. With the **droop switch** closed, the
   target falls as the fuel rises: 4 % lower at the rated 34 mg, so
   1440 rpm. (Droop lets two sets share a load; this genset runs
   *isochronous*, switch open, as the old ECU did.) While idling, 1000.
3. **Error.** `e = min(n_set, n_tgt) − n`: positive when the engine is
   too slow. The `min` lets the ramp hold the aim down until it reaches
   the target.
4. **I part (integral).** A running total: each tick it adds
   2.0 × e × 0.001 mg. It keeps adding fuel for as long as the speed is
   low, and is what brings the speed back to exactly 1500. It is
   **clamped** to 0–45 mg so it cannot store more than the fuel can use
   (anti-windup, §6.4).
5. **P part (proportional)** and output. 0.5 mg for every rpm of error,
   at once. Fuel = I part + P part, clamped to 0–45 mg.

## 4. Model development: how it was built

### 4.1 Built by a script, not by hand

`ecu_gov.slx` is never edited in Simulink. It is **built by**
`model/mdl_ecu_gov.m`, 89 lines, which adds every block and line. The
reasons:

- The constants come from the C header `govern.h` (through
  `model/ecu_params.m`), so a gain is written once, in one place.
- The model can be rebuilt identically at any time, and a change shows
  in the script's history line by line.
- An edit made only in Simulink would be lost at the next rebuild. Every
  edit goes into the script.

To rebuild it and its C:

```matlab
build_all({'ecu_gov'})    % runs mdl_ecu_gov(ecu_params()): a new ecu_gov.slx
gen_code({'ecu_gov'})     % its C into firmware/gen/ecu_gov/
```

### 4.2 Building it by hand, step by step

To learn it, build it yourself in an empty model. The order the script
uses:

**Step 1, the model's settings** (`model/lib/mb.m`, `config`). Open
*Model Settings*:

| Setting | Value | Why |
|---|---|---|
| Solver type, solver | Fixed-step, discrete (no continuous states) | the controller is a sampled program; there is nothing continuous in it |
| Fixed step | 0.001 s | the chip calls it every 1 ms |
| System target file | `ert.tlc` (Embedded Coder) | C for a microcontroller |
| Device type | ARM Compatible → ARM Cortex-M | the STM32G474's core: sizes of int, byte order |
| Default for underspecified data type | `single` | the Cortex-M4F's floating-point unit is single precision; `double` would be done in slow software |
| Code interface packaging | Reusable function | the state lives in a structure the caller owns, so the C can be called from anywhere |
| Default parameter behaviour | Inlined | gains become numbers in the C, not variables |
| Support non-finite numbers | off | no NaN or Inf handling code; the inputs are kept finite at the source |
| Language standard | C99 | as the rest of the firmware |

**Step 2, the inputs and outputs** (Sources › In1, Sinks › Out1), with
their data types set on the port:

| Port | Name | Type | Meaning |
|---|---|---|---|
| In 1 | `rpm` | single | measured engine speed |
| In 2 | `droop` | uint8 | droop switch, 1 = closed |
| In 3 | `rst` | uint8 | 1 on the tick of RUN entry |
| In 4 | `fuel0` | single | fuel to start from at reset (30 mg) |
| In 5 | `rpm0` | single | speed to start the ramp from at reset |
| In 6 | `idle` | uint8 | 1 while the speed states ask for idle |
| Out 1 | `fuel` | single | fuel per injection, mg |
| Out 2 | `set` | single | the ramped setpoint, rpm (others read it) |

**Step 3, the setpoint ramp.** A Unit Delay `set_z` holds last tick's
setpoint. A Switch `set_prev` passes either that, or, on the reset tick,
`min(rpm0, 1500)` (a MinMax `set_init`). A Sum `set_add` adds the
constant `RAMP_DT` = 500 × 0.001 = 0.5. A MinMax `set_min` caps it at
`top` (a Switch: 1000 if idle, else 1500); a MinMax `set_sat` keeps it
above 0. That result goes back into `set_z` and out as `set`.

**Step 4, the target.** A second Unit Delay `fuel_z` holds last tick's
fuel (a Switch `fuel_prev` puts `fuel0` in on the reset tick). Gain
`g_droop` (0.04), Product `div_rated` (÷ 34), Sum `one_minus` (1 − …),
Gain `g_set` (× 1500) give the drooped target. Switch `tgt` picks it if
`droop` is 1, else the constant 1500; Switch `tgt_idle` picks 1000 if
`idle` is 1.

**Step 5, the error.** MinMax `sp` = min(setpoint, target); Sum `err`
(+ −) subtracts `rpm`.

**Step 6, the I part.** Unit Delay `integ_z` holds the integral; Switch
`integ_prev` puts `fuel0` in on the reset tick. Gains `g_ki` (2.0) and
`g_dt` (0.001), Sum `integ_add`, Saturation `integ_sat` (0 to 45). The
result goes back into `integ_z`.

**Step 7, the P part and the output.** Gain `g_kp` (0.5) on the error,
Sum `pi_add` with the I part, Saturation `fuel_sat` (0 to 45), out to
`fuel` and back into `fuel_z`.

**Step 8, finish.** Set *Sample time constraint* to *Ensure sample time
independent* (the model takes the rate of whatever calls it; inside the
whole ECU model that is the 1 ms task) and save. Every Switch uses the
criterion `u2 ~= 0`, so the middle input (`rst`, `droop`, `idle`)
chooses.

The finished model, as the script builds it (drawn by `explain_gov`):

![The governor model, ecu_gov.slx](../model/test/gov/ecu_gov.png)

## 5. Block by block

| Block | Simulink block | Parameters | In → out | Why it is there |
|---|---|---|---|---|
| `rpm`, `droop`, `rst`, `fuel0`, `rpm0`, `idle` | Inport | types above | from the caller | the six things the governor needs to know |
| `SET`, `IDLE` | Constant | 1500, 1000 (single) | → rpm | rated and idle speeds, from `govern.h` |
| `set_init` | MinMax, min | 2 inputs | rpm0, 1500 → start of ramp | never start the ramp above 1500 |
| `set_z` | Unit Delay | initial 0 | setpoint → last tick's setpoint | the ramp needs memory |
| `set_prev` | Switch, u2 ~= 0 | | rst picks start or memory | the reset, applied on its own tick |
| `RAMP_DT` | Constant | 0.5 | → rpm per tick | 500 rpm/s × 1 ms |
| `set_add` | Sum ++ | | memory + 0.5 | the ramp's step |
| `top` | Switch | | idle picks 1000 or 1500 | where the ramp stops |
| `set_min`, `set_sat` | MinMax min, max | with `top`, with 0 | → setpoint | stop at the top, never below 0 |
| `fuel_z` | Unit Delay | initial 0 | fuel → last tick's fuel | the droop target uses last tick's fuel (§6.3) |
| `fuel_prev` | Switch | | rst picks `fuel0` or memory | at reset, the droop starts from the cranking fuel |
| `g_droop`, `RATED`, `div_rated`, `ONE`, `one_minus`, `g_set` | Gain, Constant, Product, Constant, Sum, Gain | 0.04, 34, ÷, 1, + −, 1500 | fuel → 1500 (1 − 0.04 m / 34) | the drooped target |
| `tgt` | Switch | | droop picks drooped or 1500 | the droop switch |
| `tgt_idle` | Switch | | idle picks 1000 or `tgt` | idle overrides |
| `sp` | MinMax, min | | setpoint, target → aim | the ramp holds the aim down until done |
| `err` | Sum + − | | aim − rpm → error | positive = too slow |
| `integ_z`, `integ_prev` | Unit Delay, Switch | initial 0 | → last integral, or `fuel0` at reset | memory of the I part; bumpless start |
| `g_ki`, `g_dt` | Gain | 2.0, 0.001 | error → mg added this tick | I gain × time step |
| `integ_add` | Sum ++ | | memory + addition | the running total |
| `integ_sat` | Saturation | 0 to 45 | → I part | anti-windup |
| `g_kp` | Gain | 0.5 | error → P part, mg | the proportional answer |
| `pi_add` | Sum ++ | | I + P | the controller's output |
| `fuel_sat` | Saturation | 0 to 45 | → fuel | the fuel's real limits |
| `fuel`, `set` | Outport | single | to the caller | |

Forty blocks in all: six inputs, two outputs and 32 that compute. There
is no Integrator block: an integrator
in a 1 ms program is exactly "add this tick's piece to last tick's
total", which a Unit Delay and a Sum show openly. The same holds for the
ramp.

## 6. The mathematics

### 6.1 Notation

$`k`$ is the tick, every $`\Delta t = 0.001`$ s. $`n`$ is the speed in rpm,
$`m`$ the fuel in mg per injection, $`I`$ the integral. $`x[k-1]`$ is a
value one tick earlier. $`\operatorname{clamp}(x, a, b)`$ keeps $`x`$
between $`a`$ and $`b`$.

### 6.2 The equations, as the model computes them

At RUN entry (the reset tick), with the cranking fuel and the speed
reached:

```math
I = m = 30\ \mathrm{mg}, \qquad n_\mathrm{set} = \min(n_\mathrm{entry},\ 1500)
```

Every tick:

```math
n_\mathrm{set}[k] = \operatorname{clamp}\left(n_\mathrm{set}[k-1] + 500\,\Delta t,\ 0,\ n_\mathrm{cap}\right), \qquad n_\mathrm{cap} = 1000\ \mathrm{idling,\ else}\ 1500
```

```math
\begin{aligned}
n_\mathrm{tgt} &= 1000 && \mathrm{idling} \\
n_\mathrm{tgt} &= 1500\,\left(1 - 0.04\, \frac{m[k-1]}{34}\right) && \mathrm{droop\ switch\ closed} \\
n_\mathrm{tgt} &= 1500 && \mathrm{otherwise}
\end{aligned}
```

```math
e[k] = \min\left(n_\mathrm{set}[k],\ n_\mathrm{tgt}\right) - n[k]
```

```math
\begin{aligned}
I[k] &= \operatorname{clamp}\left(I[k-1] + K_I\, e[k]\, \Delta t,\ 0,\ 45\right) && K_I = 2.0\ \mathrm{mg/(rpm\,s)} \\
m[k] &= \operatorname{clamp}\left(I[k] + K_P\, e[k],\ 0,\ 45\right) && K_P = 0.5\ \mathrm{mg/rpm}
\end{aligned}
```

### 6.3 Constants and gains

| Constant | Value | Unit | In `govern.h` | Meaning |
|---|---|---|---|---|
| `GOV_RPM_SET` | 1500 | rpm | fixed | 50 Hz |
| `GOV_KP` | 0.5 | mg/rpm | calibration | 0.5 mg more for each rpm too slow, at once |
| `GOV_KI` | 2.0 | mg/(rpm·s) | calibration | 2 mg more every second for each rpm too slow |
| `GOV_RAMP_RPM_S` | 500 | rpm/s | calibration | the setpoint ramp after RUN entry |
| `GOV_IDLE_RPM` | 1000 | rpm | calibration | warm-up idle (no idle time is set today: the DSE decides) |
| `GOV_DROOP` | 0.04 | | assumed | 4 % speed fall from no fuel to rated fuel |
| `FUEL_RATED_MG` | 34 | mg | assumed | the fuel at 20 kW |
| `FUEL_MAX_MG` | 45 | mg | assumed | the most fuel ever injected |
| Δt | 0.001 | s | `ecu_params.m` | the 1 ms tick |

The droop target uses the fuel of the **previous** tick, $`m[k-1]`$. The
target decides the error, the error decides the fuel; if the target used
this tick's fuel, the model would contain a loop with no delay in it (an
*algebraic loop*), which neither Simulink nor C can compute in one pass.
One tick of delay (1 ms) is nothing to an engine.

### 6.4 The controller as a transfer function

In continuous time a PI controller is

```math
C(s) = \frac{M(s)}{E(s)} = K_P + \frac{K_I}{s}
```

The model makes the integral by adding one rectangle per tick (forward
Euler, $`I[k] = I[k-1] + K_I\,\Delta t\, e[k]`$). In the z-domain, where
$`z^{-1}`$ means "one tick earlier", that is

```math
C(z) = K_P + K_I\,\Delta t\,\frac{z}{z - 1} = 0.5 + 0.002\,\frac{z}{z - 1}
```

The tick is 1 ms; the engine's fastest response that matters is about a
second (§6.5). A tick a thousand times shorter than the loop is why the
rectangles make no visible difference against a true integral.

**Anti-windup.** While the fuel is at a limit, the engine is getting
all it can; more integral cannot help. Unchecked, the integral would
keep growing, and after the speed recovers it would take time to
"unwind", holding the fuel high while the speed overshoots. Clamping the
integral to the fuel's own range, 0–45 mg, bounds that store. Section 7.3
shows the difference with numbers.

### 6.5 What the governor does to the engine (the closed loop)

From the engine model's constants (`pid-tuning.md` §4.1): each mg more
fuel speeds the engine up by $`K = 22.2`$ rpm/s, and 20 kW slows it by
676 rpm/s. Treated as a flywheel with the PI controller on it, the speed
after a load step behaves like a mass on a spring with a damper:

```math
\omega_n = \sqrt{K\,K_I} = \sqrt{22.2 \times 2.0} = 6.67\ \mathrm{rad/s}, \qquad \zeta = \frac{K\,K_P}{2\,\omega_n} = \frac{22.2 \times 0.5}{13.3} = 0.83
```

$`\omega_n`$, set by the I gain, is how fast the speed recovers (about
1 Hz); $`\zeta`$, set mostly by the P gain, is how calm (0.7 to 1: little
or no overshoot). The fuel's 40 ms delay and the generator's constant
power take damping away: with both, $`\zeta`$ is 0.70, and the smallest P
that does not hunt is about delay × I + 0.02 mg/rpm. All of this is
worked out, and tried on the whole model, in `pid-tuning.md` §4.

## 7. A numerical example, checked against the model

Each number below is worked out by hand, then `explain_gov` gives the
model the same inputs and compares. It also checks, at every tick, that
the model computes exactly what `govern.c`'s arithmetic computes in
single precision. All agreed (17 December 2026).

### 7.1 The start: RUN entry at 450 rpm with 30 mg

The engine has just entered RUN at 450 rpm, cranking on 30 mg.

| Step | By hand | The model |
|---|---|---|
| reset | $`I = m = 30`$, $`n_\mathrm{set} = \min(450, 1500) = 450`$ | |
| first tick: setpoint | 450 + 0.5 = **450.5** rpm | 450.5 |
| first tick: error | 450.5 − 450 = 0.5 rpm | |
| first tick: I part | 30 + 2.0 × 0.5 × 0.001 = 30.001 mg | |
| first tick: fuel | 30.001 + 0.5 × 0.5 = **30.251** mg | 30.251 |
| setpoint after 1 s | 450 + 0.5 × 1001 = **950.5** rpm | 950.5 |
| setpoint reaches 1500 | after (1500 − 450) / 0.5 = 2100 ticks: **2.099 s** | 2.099 s |

**Without the ramp** (the setpoint at 1500 from the start): the error is
1500 − 450 = 1050 rpm, the P part alone 0.5 × 1050 = 525 mg, and the fuel
goes straight to its **45 mg** limit. The model gives 45. That is the
slam the ramp prevents.

### 7.2 A 10 rpm dip at full load

Steady at 20 kW: 34 mg at 1500 rpm. Now the speed measures **1490 rpm**
(10 rpm low) for one second, then **1510 rpm** (10 rpm high) for one
second. The speed here is given to the model as an input, to see the
controller alone; §8.4 closes the loop with the engine.

| Moment | By hand | The model |
|---|---|---|
| first tick | error 10; I = 34 + 2.0 × 10 × 0.001 = 34.02; fuel = 34.02 + 0.5 × 10 = **39.02** mg | 39.02 |
| fuel reaches 45 mg | 34 + 0.02 k + 5 = 45 at k = 300: **0.299 s** | 0.299 s |
| I part reaches its clamp | 34 + 0.02 k = 45 at k = 550: **0.549 s** | 0.549 s |
| at 1.000 s, speed 10 rpm high | I = 45 − 0.02 = 44.98; fuel = 44.98 − 5 = **39.98** mg | 39.98 |

The P part answers at once: +5 mg the moment the speed is 10 rpm low,
−5 mg the moment it is 10 rpm high. The I part adds 0.02 mg per tick,
20 mg a second, for as long as the error lasts.

### 7.3 What the clamp on the I part does

Without the clamp, the I part would have kept adding 20 mg a second and
reached 34 + 20 = **54 mg** at 1 s, though the fuel could use only 45.
When the speed goes 10 rpm high, the fuel would be
53.98 − 5 = 48.98, still clamped to 45 mg: the engine keeps getting full
fuel with its speed already too high, until the I part has fallen below
50 mg, **0.2 s later** (1.200 s). With the clamp the fuel falls to
39.98 mg on the first tick.

![The governor alone: the P part, the I part, and the clamp](../model/test/gov/gov_windup.png)

### 7.4 Droop and idle

| Case | By hand | The model |
|---|---|---|
| droop on, 34 mg | target 1500 × (1 − 0.04 × 34/34) = **1440** rpm; the engine held at 1440: error 0, fuel stays 34 mg | 34.00 |
| droop on, 17 mg | target 1500 × (1 − 0.02) = **1470** rpm; held at 1470, fuel stays 17 mg | 17.00 |
| idle from 700 rpm | the setpoint stops at 1000 after (1000 − 700) / 0.5 = 600 ticks: **0.599 s** | 0.599 s |
| idle ends at 1 s | the ramp goes on: 1500 after 1000 more ticks, **1.999 s** | 1.999 s |

## 8. Simulation

### 8.1 Solver and sample time

- **Fixed-step, discrete solver, 1 ms.** The governor is a program run
  every 1 ms; it has no continuous states, so a variable-step or
  continuous solver adds nothing and would not match the chip.
- **The model has no rate of its own** (sample time independent). It
  runs at the rate of whatever calls it: the 1 ms task in the whole
  model, the SysTick interrupt on the chip.
- **But its time step is built in.** `RAMP_DT` (0.5 rpm) and `g_dt`
  (0.001 s) assume 1 ms. Called every 10 ms, the ramp would be 50 rpm/s
  and the I gain ten times weaker. The C wrapper ignores the `dt_s` it
  is given for that reason (`model_glue.c`): the model is only ever
  called at 1 ms.

### 8.2 Initial conditions

All three Unit Delays start at 0. They are never used at 0: the reset
input `rst` overwrites them on the first tick of RUN with the cranking
fuel and the speed reached. A reset input rather than initial
conditions lets the same model restart cleanly every time the engine
starts, without reloading anything.

### 8.3 Settings that matter

Single precision throughout (the chip's FPU), parameters inlined, no
non-finite support. The project turns off the "parameter precision
loss" notice on purpose: 0.04 held as the nearest single-precision
number is exactly what the C's `0.04f` holds.

### 8.4 Expected waveforms: the governor with the engine

`explain_gov` closes the loop: the governor driving the speed equations
of the whole model's engine (the fuel's 40 ms lag, the torques, the
2.0 kg·m² rotating mass; `docs/equations.md` §1), with nothing else: no
crank sensor, rail or injection. Each run starts steady with no load,
20 kW comes on at 1 s and goes off at 4 s.

![The governor with the engine's speed equations](../model/test/gov/gov_loop.png)

| | Isochronous (droop switch open) | With droop (switch closed) |
|---|---|---|
| no load | 1500.0 rpm, 4.081 mg (friction alone: 19 N·m ÷ 4.655 N·m per mg) | 1492.8 rpm, 4.07 mg |
| lowest speed after 20 kW on | **1444.3 rpm** (3.7 % below 1500), 0.149 s after | 1397.3 rpm, 0.288 s after |
| back inside 1500 ± 15 rpm | **0.385 s** after the step | (settles lower, by design) |
| under 20 kW | 1500.0 rpm, 34.47 mg | **1437.0 rpm**, 35.73 mg |
| highest after 20 kW off | **1554.2 rpm**, back inside ±15 rpm 0.621 s after | 1531.5 rpm |

What to read in the picture:

- **Isochronous:** the speed falls, and the fuel rises at once (the P
  part) and keeps rising (the I part) until it reaches its 45 mg limit,
  where it stays for a little over a tenth of a second. The speed comes back to exactly 1500:
  the I part has found the 34.47 mg the load needs, as the hand
  calculation says ((19 + 141.5) N·m ÷ 4.655 N·m per mg = 34.47 mg).
  When the load comes off, the fuel drops to 0 at once and the speed
  rises 54 rpm, far from the 1650 rpm trip.
- **With droop:** the speed settles 3.7 % (of 1500) below its no-load
  speed, the measure the droop scenario checks (4 ± 1 %), and 4.2 %
  below 1500. It is a little more than the 4 % of the formula because at
  the lower speed the same 20 kW needs more torque, so more fuel
  (35.73 mg, not 34), and the target follows the fuel.
- **Droop dips deeper** (1397 rpm, against 1444). As the fuel rises, the
  drooped target falls with it: at 40 mg it is
  1500 × (1 − 0.04 × 40/34) = 1429 rpm. The governor aims lower, so the
  error that drives the fuel is smaller. The price of sharing a load is
  a softer answer to it.
- **The whole model agrees to the rpm.** With the same governor and the
  whole ECU in the loop (the speed measured from the simulated crank
  wheel, the rail, the injection), the 20 kW step dips to 1444 rpm,
  0.15 s after the step, is back in 0.38 s, and the rejection peaks at
  1554 rpm (`pid-tuning.md` §4.2). So in simulation the response is
  the governor's, the fuel's lag and the rotating mass; the rest of the
  ECU adds almost nothing. On the engine that will not be so (§11.4).

## 9. Practical application

**On this genset.** The governor runs on the ECU, fed by the crank
sensor. The droop switch is ECU pin 23 (`I_S_DROOP`, a contact to
ground; on the prototype, PE5). The DSE4522 starts and stops the set and
shows the speed it reads from our J1939 frames; it does not govern.
At bring-up the gains are tuned on the load bank, inside out (valve
current, rail, then this governor), by the procedure in
`pid-tuning.md` §6, until the steps of 5, 10 and 20 kW meet G2 with
margin and no rejection comes within 50 rpm of the trip.

**In other engine and vehicle ECUs.** The same structure, PI on speed
with a ramped setpoint, a clamped integral, a reset when the controller
takes over, and limits on the output, is the common shape of speed
governors: a genset's all-speed governor, a vehicle's idle-speed
control (hold idle as the air conditioning or the alternator load
switches in), or a power take-off held at a set speed. What changes is
where the setpoint comes from (a pedal, a switch, a CAN message) and
what the output drives (fuel quantity, a throttle, an ignition angle).

## 10. Code generation: from the model to the STM32

**Yes, and it is done.** The flashed program, `app_model`, contains the
governor's C generated from this model by Embedded Coder:
`firmware/gen/ecu_gov/ecu_gov.c`. Its step function, cut to the
arithmetic (Simulink's comments removed):

```c
void ecu_gov_step(RT_MODEL_ecu_gov_T *const ecu_gov_M, real32_T ecu_gov_U_rpm,
                  uint8_T ecu_gov_U_droop, uint8_T ecu_gov_U_rst, real32_T ecu_gov_U_fuel0,
                  real32_T ecu_gov_U_rpm0, uint8_T ecu_gov_U_idle,
                  real32_T *ecu_gov_Y_fuel, real32_T *ecu_gov_Y_set)
{
  if (ecu_gov_U_rst != 0) *ecu_gov_Y_set = fminf(ecu_gov_U_rpm0, 1500.0F);
  if (ecu_gov_U_idle != 0) { tmp = 1000; rtb_pi_add = 1000.0F; }
  else {
    tmp = 1500;
    if (ecu_gov_U_droop != 0) {
      if (ecu_gov_U_rst != 0) *ecu_gov_Y_fuel = ecu_gov_U_fuel0;
      rtb_pi_add = (1.0F - 0.04F * *ecu_gov_Y_fuel / 34.0F) * 1500.0F;
    } else rtb_pi_add = 1500.0F;
  }
  *ecu_gov_Y_set = fmaxf(fminf(*ecu_gov_Y_set + 0.5F, (real32_T)tmp), 0.0F);
  rtb_pi_add = fminf(*ecu_gov_Y_set, rtb_pi_add) - ecu_gov_U_rpm;          /* the error */
  if (ecu_gov_U_rst != 0) ecu_gov_DW->integ_z_DSTATE = ecu_gov_U_fuel0;
  ecu_gov_DW->integ_z_DSTATE += 2.0F * rtb_pi_add * 0.001F;                /* I part */
  if (ecu_gov_DW->integ_z_DSTATE > 45.0F) ecu_gov_DW->integ_z_DSTATE = 45.0F;
  else if (ecu_gov_DW->integ_z_DSTATE < 0.0F) ecu_gov_DW->integ_z_DSTATE = 0.0F;
  *ecu_gov_Y_fuel = 0.5F * rtb_pi_add + ecu_gov_DW->integ_z_DSTATE;          /* + P part */
  if (*ecu_gov_Y_fuel > 45.0F) *ecu_gov_Y_fuel = 45.0F;
  else if (*ecu_gov_Y_fuel < 0.0F) *ecu_gov_Y_fuel = 0.0F;
}
```

Things to notice:

- Every constant is a single-precision literal (`1500.0F`, `0.04F`):
  no `double` anywhere, so the Cortex-M4F's FPU does all of it.
  `explain_gov` checks that.
- The Unit Delays `set_z` and `fuel_z` have disappeared: the coder
  noticed that the outputs `set` and `fuel` already hold last tick's
  values, and keeps the memory there. Only the integral is in the state
  structure (`integ_z_DSTATE`). So the caller must keep the outputs
  between calls; the wrapper does.
- **The caller owns the state.** Reusable-function packaging means no
  global variables: `RT_MODEL_ecu_gov_T` and `DW_ecu_gov_T` live in the
  `gov_t` structure of `firmware/core/govern.h`.

**How it reaches the chip.** `firmware/core/model_glue.c` keeps the
hand-written C's interface: `gov_reset()` sets the `rst` input for the
next tick, and `gov_step()` calls `ecu_gov_step()`. `ecu.c` calls
`gov_step()` every 1 ms in RUN, from the SysTick interrupt. The build
links these with the hand-written core and the STM32 chip layer into
`app_model_signed.hex`, flashed with the ST-LINK (`model/README.md`,
"Flashing it").

**What is not yet known.** The image is compiled, linked and checked on
the PC; it has not yet run on a board, so the governor's execution time
on the STM32G474 has not been measured. At 170 MHz, about twenty
floating-point operations are far below the 1 ms budget, but that is to
be measured at bring-up, not assumed.

## 11. Testing and validation

### 11.1 The tests, from the model to the engine

| Level | Test | What it shows | Result |
|---|---|---|---|
| model vs hand | `explain_gov` | each number in §7 by hand = the model; the model = `govern.c`'s arithmetic at every tick | 32 checks pass |
| model vs hand-written C | `model/test/run_b2b.sh` | the generated C against `govern.c`, 2,000,000 ticks of a random speed walk with resets, droop and idle switched on and off | largest difference **0** (17 Dec 2026) |
| model vs flashed C | `gen_code({}, 'check')`; `explain_gov` for this model | the C in `firmware/gen` is what the saved model generates | identical, stamp lines aside |
| unit tests | `firmware/sim/test_core.c`: `test_gov`, `test_gov_ramp`, the idle test | fuel limits both ways, droop at 34 mg = 1440 rpm, bumpless start, ramp 500 rpm/s, idle then rated | pass (`./verify.sh`) |
| engine scenarios | `firmware/sim/run_sil.py` 1–5 on the generated code | start under 1600 rpm; 20 kW step: lowest above 1350, back to 1500 ± 15 in 5 s, no underspeed warning; rejection under 1650; droop 4 ± 1 %; runaway trips | pass (`./verify.sh`) |
| whole model | `model/test/sim_ecu25kva.m` | the governor in the whole ECU and engine: start overshoot 1540 rpm, the 20 kW dip to 1444 and back | 51 of 51 checks |
| bench and engine | load bank steps, `pid-tuning.md` §6 | the real answer | **not yet done** |

### 11.2 Finding faults: symptoms and causes

| What you see | Most likely | How to check |
|---|---|---|
| The fuel jumps to 45 mg at RUN entry | the reset did not happen, or `rpm0` was 1500 | log `set` at RUN entry: it must equal the entry speed |
| The speed runs away to a limit at once | the error's sign: `rpm − set` instead of `set − rpm` | a 10 rpm dip must give +5 mg on the first tick (§7.2) |
| The ramp takes ten times too long, the response is sluggish | the model called every 10 ms instead of 1 ms | count calls per second; `RAMP_DT` and `g_dt` assume 1 ms |
| A long overshoot after the fuel was at its limit | windup: the integral not clamped | §7.3: after a limit the fuel must fall on the first tick |
| Settles off 1500 under load | droop switch closed, or the I gain 0 | read pin 23; with droop the fall is about 4 % by design |
| Slow hunting, about once a second | too much I for the engine's delays | `pid-tuning.md` §4.3, §6.5 |
| The governor's C much slower than expected | a `double` crept in (software floating point) | search the generated C for `double` or `real_T`; `explain_gov` does |
| Simulate is right, the board is not | the code not regenerated after a change | `gen_code({}, 'check')` (`./verify.sh --matlab`) |

### 11.3 Common mistakes when building or changing it

- **Editing the `.slx` in Simulink.** The next `build_all` erases the
  edit. Change `mdl_ecu_gov.m`, or the value in `govern.h`.
- **Changing a gain in the model but not in `govern.h`.** The gains are
  read from the header; the header is the single source.
- **Using this tick's fuel in the droop target.** An algebraic loop
  (§6.3).
- **Mixing units.** Speed in rpm (not rad/s), fuel in mg per injection
  (not per cycle or per second), gains in mg/rpm and mg/(rpm·s).
- **Choosing gains from the model alone.** On the model more gain always
  looks better; it has no turbocharger lag and no firing ripple
  (`pid-tuning.md` §4.5).

### 11.4 Simulation against hardware

| | In simulation | On the engine |
|---|---|---|
| Speed signal | a smooth number (exact in §8.4; from the simulated crank wheel in the whole model) | measured from tooth times, with the ripple of each firing |
| Fuel | arrives after a smooth 40 ms lag | injected once per cylinder event (every 26.7 ms at 1500 rpm), and limited by air until the turbocharger spins up |
| Load | a perfect 20 kW step | real loads, with their own starting currents |
| The 20 kW dip | 3.7 % on the whole model | 9.8 % with the old Bosch ECU (`refs/field-evidence-2026-10-14.md`): the real engine answers more slowly |
| Timing | every call exactly 1 ms apart | interrupts can delay a call by microseconds; harmless at this loop's speed |
| What it proves | the arithmetic, the logic, the code | the gains |

---

## A. Technical summary

`ecu_gov` is the engine-speed governor of the 25 kVA genset ECU: a
discrete PI controller, run every 1 ms, from measured speed (rpm) to
fuel per injection (mg). The setpoint ramps at 500 rpm/s from the
RUN-entry speed to 1500 rpm (1000 while idling); an optional 4 % droop
lowers the target with fuel. P 0.5 mg/rpm, I 2.0 mg/(rpm·s); integral
and output clamped to 0–45 mg (anti-windup); bumpless reset at RUN
entry. Single precision, generated by Embedded Coder as a reusable C
function, proven identical to the hand-written reference over 2,000,000
random ticks, and flashed in the STM32G474 image. Gains are
placeholders until tuned on the engine.

## B. Five engineering questions

1. **Why PI and not PID?** The engine with its alternator is mostly a
   rotating mass: P and I are enough to hold it. A D part reacts to the
   rate of change of the measured speed, and that measurement carries
   the ripple of every firing; D would pass it straight to the fuel.
   The only loop with a D part is the EGR valve, a spring-loaded motor
   that needs braking.
2. **Why clamp the integral to 0–45 mg rather than freeze it at a
   limit?** It is simple, has no special case, and bounds the stored
   excess to what the fuel can use. §7.3 shows the effect: without it,
   0.2 s of full fuel after the speed has already recovered.
3. **Why does the droop target use last tick's fuel?** Using this tick's
   would make an algebraic loop (target → error → fuel → target). One
   millisecond of delay is irrelevant to the engine.
4. **What limits how small P can be?** Every delay in the loop costs
   damping in proportion to the I gain. The smallest P that does not
   hunt is about delay × I + 0.02 mg/rpm: 0.1 with the model's 40 ms
   (`pid-tuning.md` §4.3).
5. **The model dips 3.7 % on 20 kW; the old ECU's recording 9.8 %.
   What does that mean?** The real engine answers more slowly than the
   model (turbocharger lag, smoke limit). The model proves the code and
   teaches the directions; the gains must be set on the engine.

## C. Five interview questions

1. **What do the P, I and D terms do?** P acts on the error now; I adds
   up the error over time and removes the steady-state error; D acts on
   how fast the measurement changes and brakes fast movements. Here,
   10 rpm low gives +5 mg at once (P) and +20 mg per second (I).
2. **What is integrator windup, and how do you prevent it?** While the
   output is at a limit, the integral keeps growing with error the
   actuator cannot act on; when the limit releases, the excess causes
   overshoot. Prevent it by clamping or freezing the integral at the
   limits (here: clamped to the output's range).
3. **What is bumpless transfer?** Starting a controller so its output
   continues from what the actuator already had: here the integral
   starts at the cranking fuel (30 mg) and the setpoint at the speed
   reached, so the first output is 30.25 mg, not 45.
4. **How do you discretise a PI controller, and what does the sample
   time do?** Replace the integral by a running sum,
   $`I[k] = I[k-1] + K_I\,\Delta t\, e[k]`$, so
   $`C(z) = K_P + K_I \Delta t\, z/(z-1)`$. The sample time must be much
   shorter than the loop's response (1 ms against about 1 s here), and
   the code must be called at the sample time it was designed for.
5. **How do you prove generated code matches the model?**
   Back-to-back: run the generated C and a reference on the same inputs
   (random, edge cases, resets) and compare every output; regenerate
   from the saved model and compare with the committed code; then run
   scenarios on the generated code, and finally test on hardware.

## D. For a project presentation

> The speed governor keeps our 25 kVA genset at 1500 rpm, 50 Hz. Every
> millisecond it compares the measured engine speed with its setpoint
> and sets the fuel per injection with a PI controller: the P part
> answers a speed error at once, the I part removes it completely. A
> ramped setpoint and a reset at engine start make the hand-over from
> cranking smooth, and a clamp on the integral prevents overshoot after
> the fuel has been at its limit. We designed it in Simulink, generated
> its C with Embedded Coder for the STM32G474, and proved the generated
> code identical to our reference over two million test steps. In
> simulation a full 20 kW load step dips the speed by under 4 % and it
> recovers in under half a second, well inside the ISO 8528-5 G2 class;
> the final gains will be set on the engine at bring-up.
