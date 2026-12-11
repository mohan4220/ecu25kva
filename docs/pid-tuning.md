# PID Tuning: the ECU's control loops, with an example

**For:** anyone who will set or change the ECU's controller gains: what each
gain does, how the ones in the code were chosen, a worked example on the
speed governor, and the procedure for tuning them on the real engine at
bring-up. No control theory is assumed. Where a formula appears, the
numbers are worked out beside it.

**What you need for the example:** MATLAB R2026a with Simulink, and in the
command window:

```matlab
cd C:\Users\<you>\ecu25kva\model
addpath(pwd, fullfile(pwd,'lib'), fullfile(pwd,'test'))
tune_gov                  % five runs of the whole model, about eight minutes
tune_gov([], 'redraw')    % the pictures and numbers again from the last runs, seconds
```

It writes the two pictures in this guide and the numbers behind them to
`model/test/tune/`. It runs copies of the models in a temporary folder,
so nothing in `model/` or in the flashed code changes.

---

## 1. What a PID controller does

A controller compares what you want (the **setpoint**) with what you
have (the **measurement**). The difference is the **error**. A PID
controller turns the error into a command for an actuator, as the sum
of three parts:

| Part | Responds to | What it does on our engine | If it is too small | If it is too large |
|---|---|---|---|---|
| **P**, proportional | the error **now** | speed 10 rpm low → 5 mg more fuel at once (gain 0.5 mg/rpm) | slow, deep dips | the actuator over-reacts and the speed swings |
| **I**, integral | the error **added up over time** | as long as the speed stays low, keeps adding fuel, 2 mg per second for every rpm low | the speed settles **off** the setpoint | overshoot, then swinging that slowly dies away |
| **D**, derivative | how fast the measurement **is changing** | brakes a fast movement before the error builds up (EGR valve only) | (no D is normal) | the actuator chatters on noise |

Each gain has units, and they tell you what it means: the governor's P
gain of 0.5 **mg/rpm** is "0.5 mg more fuel per injection for each rpm
of error"; its I gain of 2.0 **mg/(rpm·s)** is "2 mg more each second
for each rpm of error, for as long as the error lasts".

Here is the whole governor, from `firmware/core/govern.c` (the flashed
code is generated from `model/ecu_gov.slx`, which does the same
arithmetic step for step):

```c
float err = set - rpm;                                         /* the error, rpm */
g->integ = clampf(g->integ + GOV_KI * err * dt_s, 0, FUEL_MAX_MG);  /* I part */
g->fuel  = clampf(g->integ + GOV_KP * err,        0, FUEL_MAX_MG);  /* + P part */
```

It runs every 1 ms (`dt_s` = 0.001). The I part is a running total:
each millisecond it adds `GOV_KI × error × 0.001`.

**Why the I part is needed:** at 20 kW the engine needs about 34 mg per
injection, against about 4 mg with no load. With P alone, the only way
to get 30 mg more fuel is 30 / 0.5 = 60 rpm more error: the speed would
fall 60 rpm between no load and full load. The I part keeps adding fuel
until the error is zero, so the speed comes back to exactly 1500.

**Three things around the gains matter as much as the gains:**
- **Limits.** Fuel is held between 0 and 45 mg, the valve current
  between closed and fully open. A real actuator has limits; the code
  says so explicitly.
- **Anti-windup.** While the output is at a limit, the I part stops
  growing. Without that it keeps adding up error the actuator cannot
  act on, and when the limit releases, the stored excess makes a large
  overshoot. In our code the integral is clamped to the output's range
  (governor, rail) or frozen while the output is pushed into a limit
  (valve current, EGR).
- **A bumpless start.** When the engine enters RUN, the governor's I
  part starts at the fuel it was already getting, and its setpoint
  ramps up at 500 rpm/s from the speed the engine has reached. Without
  that, RUN would begin with an error of several hundred rpm and slam
  the fuel to its limit.

---

## 2. The four loops in our ECU

| Loop | Measures | Drives | Type | Gains (today) | Header | Model |
|---|---|---|---|---|---|---|
| Speed governor | engine speed, rpm (crank sensor) | fuel per injection, mg | PI | P 0.5 mg/rpm, I 2.0 mg/(rpm·s) | `govern.h` | `ecu_gov` |
| Rail pressure | rail pressure, bar (pin 35) | metering valve current command | PI | P 0.002 /bar, I 0.01 /(bar·s) | `rail.h` | `ecu_rail` |
| Metering valve current | coil current (shunt on pin 88's driver) | PWM duty on pin 88 | PI + feedforward | P 0.1, I 10 /s | `actuate.h` | `ecu_mucur` |
| EGR valve position | valve position, % (pin 37) | H-bridge duty, pins 59/81 | PID | P 0.02 /%, I 0.1 /(%·s), D 0.0005 s/% | `actuate.h` | `ecu_egrpos` |

All four run every 1 ms, in the SysTick interrupt. The EGR loop is built
and tested but idle: its target table is zero until the emissions
calibration exists, so the valve rests closed on its spring.

**How they connect.** The speed governor decides the fuel. The fuel
chooses a rail pressure from the old ECU's own table (827 bar at 6.5 mg
up to 1171 bar at 26.5 mg). The rail loop asks the valve for a current,
and the current loop makes the PWM that gives that current:

```
speed error ─► GOVERNOR (PI) ─► fuel, mg ─┬─► injection time (uses the MEASURED rail pressure)
                                          └─► rail setpoint table ─► RAIL (PI) ─► current command
                                                                        ─► CURRENT (PI + feedforward) ─► PWM, pin 88
```

The rail loop and the current loop form a **cascade**: an outer loop
whose output is the inner loop's setpoint. The rule for a cascade is
that **the inner loop must be several times faster than the outer**, so
the outer loop can treat it as "the current is whatever I ask for".
§5 works out how fast each one is.

The rail loop is not inside the speed loop. The injection time is
computed from the measured rail pressure, so a rail pressure a little
off its setpoint still delivers the fuel the governor asked for; the
two loops can be tuned one at a time.

**A sign to remember.** The metering valve is **normally open**: more
current closes it and gives **less** fuel and lower pressure. So the
rail loop's error is `rail − setpoint`, not `setpoint − rail` (see
`rail.c`). A loop with the wrong sign does not oscillate; it runs away
to a limit at once. If a loop ever does that on the bench, check the
sign first.

---

## 3. Where today's gains come from

They are **placeholders, tuned on the engine model**, not on the engine.
When the firmware was first written, two pairs of governor and rail
gains passed every scenario, and the gentler pair was kept, because a
real engine has delays the model lacks (decisions log, "Tuned gains").
The valve current gains were rescaled when the coil was measured
(3.75 Ω, 3 ms) and the valve's full current settled at 1.8 A
(decisions log 25, 27), so the loop kept its speed in amps.

The model is known to be optimistic. On a load step the old Bosch ECU's
own recording shows a dip of **9.8 %**, to 1352 rpm, right at the G2
limit (`refs/field-evidence-2026-10-14.md`). Our whole model, with
today's gains, dips **3.7 %**, to 1444 rpm. Most likely the real engine
cannot add torque as fast as the model's can. So the gains will be
re-tuned on the engine, with the procedure in §6.

**What "good" means here** is the set's governor class, ISO 8528-5
**G2** (KOEL's own figure, `refs/field-evidence-2026-10-13.md`), plus
one limit of our own:

| On a 20 kW load step (the set's rated load) | Limit |
|---|---|
| Speed dip when the load is switched on | ≤ 10 % (1350 rpm) |
| Speed rise when the load is switched off | ≤ 12 % by G2, but **below our 1650 rpm overspeed trip**, which is tighter |
| Back inside the steady band | ≤ 5 s |
| Steady speed band | ≤ 1.5 % |

The overspeed trip wins over G2's 12 %: a load rejection that touches
1650 rpm stops the set.

---

## 4. A worked example: the speed governor

### 4.1 By hand: the engine as a flywheel

From the engine model's constants (`firmware/sim/engine.py`):

- Each mg of fuel per injection gives 19.5 J of work per injection.
  Three cylinders inject once per two turns, so it adds
  19.5 × 3 / 4π = **4.66 N·m** of torque.
- The engine and alternator rotor have an inertia of J = **2.0 kg·m²**.
  One more N·m speeds them up by 1/2.0 rad/s², which is 4.77 rpm/s.
- So each mg more fuel speeds the engine up by
  K = 4.66 × 4.77 = **22.2 rpm/s**.
- 20 kW at 1500 rpm (157 rad/s), with a 90 % efficient alternator, is
  20 000 / 0.9 / 157 = **141 N·m** of load torque. That slows the engine
  by D = 141 × 4.77 = **676 rpm/s**, until the governor adds fuel.

Put the governor's two parts on this flywheel and the speed after a load
step behaves like a mass on a spring with a damper. Two numbers
describe it:

| Quantity | Formula | Today's gains (P 0.5, I 2.0) | What it tells you |
|---|---|---|---|
| natural frequency ωn | √(K × I) | √(22.2 × 2.0) = **6.67 rad/s** (about 1 Hz) | how fast the speed recovers; set by the **I** gain |
| damping ratio ζ | K × P / (2 ωn) | 22.2 × 0.5 / 13.3 = **0.83** | whether it swings; set mostly by the **P** gain |

How to read ζ: below about 0.5 the speed swings back and forth before it
settles; 0.7 to 1 is a quick recovery with little or no overshoot; well
above 1 the recovery has a long, slow tail. Today's 0.83 sits in the
good range.

So, as a first rule: **the I gain sets how fast, the P gain sets how
calm**. Doubling the I gain makes ωn 1.4 times faster but lowers ζ by
the same factor; to keep the same calm, raise the P gain by 1.4 too.

The hand calculation predicts a dip to **1458 rpm**. It leaves out the
fuel's delay, the generator's own behaviour and the fuel limit, so the
whole model, next, dips a little further (§4.3 adds the first two back).

### 4.2 On the whole model: five pairs of gains

`tune_gov` runs the whole ECU model, the same one the guide
`simulink-input-guide.md` traces, five times. Each run has a different
pair of governor gains, and all go through the same events: a start,
20 kW switched on at 8 s, and off again at 14 s. Grey in each panel is
today's gains; blue is the change.

![The governor's gains tried on the whole model](../model/test/tune/tune_gov_cases.png)

| Gains | ζ by hand | Lowest speed after 20 kW on | Back inside ±15 rpm | Speed error under load | Highest speed after 20 kW off | Start: highest speed |
|---|---|---|---|---|---|---|
| today: P 0.5, I 2.0 | 0.83 | 1444 (−3.7 %) | 0.38 s | 0 | 1554 | 1540 |
| P 0.1 (a fifth) | 0.17 | 1393 (−7.1 %) | never: it hunts ±35 rpm | swinging | 1570 | 1567 |
| I 0 (P alone) | no swing | 1488, from 1552 | settles at 1491, not 1500 | −9 rpm (and +52 at no load) | 1554 | 1554 |
| I 10 (five times) | 0.37 | 1456 (−2.9 %) | 0.28 s, then rings for about 2 s | 0 | 1545 | 1532 |
| P 2.0 (four times) | 3.33 | 1474 (−1.7 %) | 0.16 s, then creeps the last 10 rpm over about 2 s | 0 | 1528 | 1520 |

What each run shows:

- **Today's gains** (grey in every panel). The speed dips 56 rpm, to
  1444, 0.15 s after the load comes on. It is back inside ±15 rpm at
  0.38 s and overshoots 1500 by about 1 rpm. Dropping the load lifts it
  to 1554, and it is back in 0.62 s. Well inside G2.
- **P a fifth (0.1).** The dip is twice as deep, to 1393, and the speed
  never settles while the load is on: it hunts ±35 rpm, a little more
  than once a second (1.1 Hz), for the whole 6 s. With the load off it
  slowly calms. The hand calculation said ζ = 0.17, swinging but dying
  out; §4.3 shows why it does not die.
- **I zero (P alone).** No swing, but no return to 1500 either. The I
  part stays at the 30 mg the start left in it. At no load the speed sits
  at 1552, where the P part, 0.5 × (1500 − 1552) = −26 mg, takes the fuel
  down to the 4 mg the unloaded engine needs. At 20 kW it sits at 1491.
  The 61 rpm between them is §1's sum: 30 mg more fuel needs 60 rpm more
  error. **P alone is a droop governor.**
- **I five times (10).** The dip is smaller (1456) and the speed is back
  sooner (0.28 s), but it swings past 1500 and rings at about 2.5 Hz for
  about 2 s. Faster but less calm, as §4.1 said, and the delay makes it
  worse (§4.3).
- **P four times (2.0).** On this model it looks best on every count: a
  26 rpm dip, 1528 on rejection, 1520 at the start. Two details in the
  dip are warnings. The speed creeps the last 10 rpm back over about 2 s:
  the I part is now slow against the P (it closes the last of the error
  at about I ÷ P = 1 per second). And a small fast wiggle follows the
  dip: the first sign of the swing a high P makes through the delay
  (§4.3), which on the real engine will set the limit.

### 4.3 Why P 0.1 hunts: what the flywheel leaves out

The flywheel calculation leaves out two things, and each takes damping
away. Damping is the "K × P" in §4.1's formula for ζ: today
22.2 × 0.5 = 11.1 per second.

1. **The fuel arrives late.** In the engine model the fuel delivered
   lags the command by 40 ms (on the engine: one injection every
   26.7 ms at 1500 rpm, then the combustion). A delay costs damping in
   proportion to the I gain: about delay × K × I = 0.040 × 22.2 × 2.0 =
   **1.8** per second.
2. **The generator pulls harder as the speed falls.** It draws constant
   power, so its torque (power ÷ speed) rises as the speed drops. That
   costs 22.2 kW ÷ (2.0 × 157²) = **0.45** per second at 20 kW, and
   nothing at no load. (Friction gives back 0.03.)

Today: 11.1 − 1.8 − 0.45 + 0.03 = 8.9, so ζ = 8.9 ÷ 13.3 = **0.67**
instead of 0.83. With P at 0.1: 2.2 − 1.8 − 0.45 + 0.03 ≈ **0**. Nothing
is left, and the speed hunts for ever under load, exactly as the model
shows; with the load off the 0.45 comes back and it slowly calms.

`tune_gov` also solves the fuller equation exactly, with both effects in
it, and prints the least-damped swing:

| Gains | ζ by hand | ζ with the delay and the generator | its swing | On the whole model |
|---|---|---|---|---|
| today: P 0.5, I 2.0 | 0.83 | 0.70 | 1.3 Hz | settles, 1 rpm overshoot |
| P 0.1 | 0.17 | **0.00** | 1.1 Hz | hunts under load, at 1.1 Hz |
| I 0 | no swing | 0.75 | 1.7 Hz | no swing, settles off 1500 |
| I 10 | 0.37 | **0.04** | 2.5 Hz | rings at 2.5 Hz |
| P 2.0 | 3.33 | **0.36** | 4.9 Hz | a fast wiggle, then the slow creep |

Two things follow, and both matter on the engine:

- **Every delay is paid for in damping, and the I gain sets the price.**
  The smallest P that does not hunt is about **delay × I + 0.02**
  mg/rpm. With the model's 40 ms that is 0.1, as the model shows. It
  is the rule to remember at the bench: checked against the exact
  equation it holds to within 10 % for delays up to 0.2 s.
- **A high P does not escape it.** Through the same delay, a high P
  makes its own fast swing: 4.9 Hz at P 2.0, damped only to 0.36.

The real engine has more delay than the model. It is turbocharged, and
the extra fuel cannot all burn until the turbocharger has spun up; the
model has no turbocharger and no smoke limit. Its speed also ripples
with every firing, which the model's smooth flywheel does not, and a
high P passes that ripple straight to the fuel. If the engine's
effective delay were 0.1 s, today's gains would have ζ 0.23; at 0.2 s,
0.02, at the edge of hunting. The old ECU's 9.8 % dip, against the
model's 3.7 %, is one sign that the real engine answers more slowly.

### 4.4 What the P part and the I part each do

The second picture takes today's run apart at the load step. Top: the
speed. Bottom: the fuel the governor asks for, split into its P part
(0.5 × the error) and its I part (the running total).

![P and I parts during the 20 kW step](../model/test/tune/tune_gov_terms.png)

At 8 s the speed starts to fall and the **P part** (blue) answers at
once: 0.5 mg for every rpm of error, 28 mg at the lowest point, when the
speed is 56 rpm low. With the I part, the fuel reaches its 45 mg limit at
8.17 s and stays there until 8.30 s. For those 0.13 s the engine gets all
the fuel it may, and the gains make no difference: part of the dip is
the limit's, not the governor's.

The **I part** (orange) climbs for as long as the speed is low, from the
4.1 mg the unloaded engine needed to the 34.5 mg the 20 kW load needs.
As the speed comes back, the error and with it the P part fall to zero
(under 0.5 mg from 8.52 s), and the I part alone carries the load.

That is the division of labour: **P acts at once on the error, I slowly
removes it, and in the end I alone holds the load.**

### 4.5 What the example teaches

1. **I sets how fast the speed recovers; P sets how calm it is.** Raise
   one without the other and you trade one for the other.
2. **Without I there is no return to the setpoint.** P alone is droop:
   61 rpm between no load and 20 kW with today's P. The ECU's droop
   switch makes droop on purpose, through the setpoint, and keeps the I
   part.
3. **Delays cost damping, and the I gain sets the price.** The smallest
   safe P is about delay × I + 0.02 mg/rpm. A slow hunt (about once a
   second) on the engine means: lower I, or raise P.
4. **On the model, more gain always looks better. Do not choose the
   gains from it.** The model has no turbocharger lag and no firing
   ripple, and it dips 3.7 % where the old ECU dips 9.8 %. It teaches
   the shapes and the directions; the engine decides the numbers.
   Today's gains are a safe start: on the model they are 5 times above
   the hunting edge, and the bench moves them from there in steps of
   ×1.5.

---

## 5. The other loops, by hand

The same flywheel arithmetic works for the rail. From the engine
model: with the valve fully open the pump delivers 4 cm³/s at 1500 rpm,
and each cm³ raises the rail by 750 bar. So one unit of valve command
(fully closed) changes the pressure at 4 × 750 = **3000 bar/s**.

| Loop | "K" of the plant | ωn = √(K × I) | ζ = K × P / (2 ωn) | Settles in about |
|---|---|---|---|---|
| Rail pressure (P 0.002, I 0.01) | 3000 bar/s per unit | √(3000 × 0.01) = **5.5 rad/s** | 3000 × 0.002 / 11 = **0.55** | 1.3 s |
| Valve current (P 0.1, I 10), on top of its feedforward | about 2.1 units of current per unit of duty at 14.5 V | the I part corrects what the feedforward misses in about 1 / (10 × 2.1) = **50 ms** | | 0.2 s |

The current loop is about seven times faster than the rail loop around
it, which is what a cascade needs. Most of its work is done by the
**feedforward**: from the battery voltage and the coil's resistance it
computes the duty that should give the wanted current, before any error
exists. The PI part only corrects what the feedforward got wrong: a
coil anywhere from 1.85 Ω cold to 6.9 Ω hot against the 3.75 Ω assumed,
or a battery reading off by a little. Where the current is not measured
(or its reading is not trusted), the loop is the feedforward alone,
scaled to the coil's learned resistance (`actuate.h`).

A rail ζ of 0.55 is on the swinging side of good. On the whole model the
rail settles to its setpoint anyway (1171 bar on a 1170 setpoint at
13 s), but the rail loop is the first candidate for a little more P on
the engine.

**The EGR loop's D part.** It is the only loop with one: a motorised
valve with a spring can overshoot and bounce, and D brakes it. Two
details make D safe: it is taken **on the measurement**, not on the
error, so a step in the target does not kick the motor; and it is
**filtered** (`EGR_D_ALPHA`, about 10 ms), so the position sensor's
noise does not become chatter. It will be tuned when the EGR has a
target to follow.

---

## 6. Tuning on the real engine

### 6.1 Before you start

- **Keep every protection in place.** The overspeed trip (1650 rpm),
  the stop switch and the DSE's own shutdowns stay as they are. A
  tuning run is where a wrong gain first meets a real engine.
- **Start from today's gains.** They are stable on the model; the real
  engine will need them gentler, not wilder.
- **Change one gain at a time, by a factor**, not a step: ×1.5 or ÷1.5,
  then ×2 or ÷2 once you know which way to go. Write every change and
  its result in the decisions log.
- **Use the load bank** for steps of 25 %, 50 % and finally 100 % of
  20 kW, on and off.

### 6.2 Changing a gain

Each gain is one `#define` in its header. The model reads it from there
(`ecu_params.m`), so a change is:

1. Edit the value in the header, for example `GOV_KP` in
   `firmware/core/govern.h`.
2. In MATLAB, regenerate that one model: `gen_code({'ecu_gov'})`
   (under a minute; each model takes 6–62 s).
3. Run `./verify.sh` (about 10 min): the model against the hand-written
   code, the 19 engine scenarios on both builds. A gain that fails a
   scenario on the model will not do better on the engine.
4. Build and flash with the Simulink model's **Build firmware** and
   **Flash** buttons, as in `SOP.md`.

For quick trials at the bench, steps 1, 2 and 4 are enough; run step 3
before the gains are kept and committed.

### 6.3 What to record

| Loop | Signal | How |
|---|---|---|
| Governor | engine speed | the J1939 bus: our EEC1 every 20 ms carries the speed to 0.125 rpm. Record it with the PCAN adapter already used for the traces |
| Rail | rail pressure | not on CAN. An oscilloscope on the rail sensor's signal, pin 35 against its ground, pin 08 (0.5–4.5 V over the range, assumed until the sensor's sheet is found), or the variables read live over the ST-LINK |
| Valve current | coil current | a current probe on the pin 88 wire, or the variables over the ST-LINK |

### 6.4 The order: inside out

1. **Valve current.** Engine running at no load. The current should
   follow its command within about 50 ms with no ringing, and stay the
   same when the battery moves between 13 and 14.5 V. If it rings, lower
   `MU_KI`; if it lags, raise it.
2. **Rail pressure.** Switch the load on and off; the rail setpoint
   jumps between about 830 and 1170 bar. The pressure should follow
   within 5 % of its setpoint (scenario 10's limit) inside about a
   second, with at most one small overshoot. If it swings, raise
   `RAIL_KP` (more calm); if it is slow but calm, raise `RAIL_KI` and
   `RAIL_KP` together.
3. **Speed governor**, the one that decides G2. Steps of 5, 10 and
   20 kW, on and off. Measure the lowest speed after each step on, the
   highest after each step off, and the time to come back inside
   ±15 rpm. Use the table below.
4. **EGR position**, when the emissions calibration gives it a target.

### 6.5 What you see, and which gain to change

| What you see | Most likely | Change |
|---|---|---|
| Deep dip, slow calm recovery, no overshoot | not enough gain overall | raise P and I together (×1.5 each) |
| Recovery overshoots and swings a few times | too much I for the P | lower I, or raise P |
| The speed hunts slowly (about one swing a second), worse under load | too much I for the engine's delay | lower I, or raise P: the smallest safe P is about delay × I + 0.02 (§4.3) |
| The speed or fuel chatters quickly (several swings a second) | too much P for the engine's delays | lower P |
| Settles off 1500 rpm under load | the I part is not working: at a limit, or the droop switch closed | check the fuel limit and the droop input |
| The rejection peak comes near 1650 rpm | the governor cuts fuel too slowly | raise P (it acts from the first millisecond of the rise). If the fuel already drops to 0 at once, no gain can do more: the peak is the engine's own |
| A big overshoot after a long time at a limit (the start) | windup | the setpoint ramp, `GOV_RAMP_RPM_S`, not the gains |

### 6.6 When it is done

- Every step meets the G2 table in §3 with margin, and no rejection
  comes within 50 rpm of the 1650 rpm trip (our own margin, the same as
  the whole model's check that a start stays under 1600 rpm).
- `./verify.sh --matlab` passes with the new gains, so the flashed code
  is exactly what the models generate and the scenarios still pass.
- The new values, the steps that proved them, and the recordings go in
  the decisions log; the `calibration` marks in the headers become
  `measured on the engine`.

---

## 7. Exercises

1. In `tune_gov.m`, add a case with P 1.0 and I 4.0 (both doubled).
   Before running it, work out ζ by hand. Does the model agree?
2. Find the smallest P gain, with I left at 2.0, for which the speed
   does not overshoot 1500 rpm on the way back after the 20 kW step.
3. Work out by hand the I gain that would give the rail loop the same
   ωn as the governor (6.67 rad/s), and the P gain that then keeps
   ζ at 0.8.
