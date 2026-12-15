# Equations: the ECU in mathematical form

**For:** anyone who wants the arithmetic of this ECU in one place: the
engine it is simulated against, how the board turns pin voltages into
numbers, every controller and table, the diagnoses and their timing, the
CAN scaling, and the analysis of the control loops. Each equation is
written as the code computes it, and names the file it comes from.

**Where the equations come from.**

- The flashed code is generated from the models in `model/`. Each model
  is proven to compute exactly what its hand-written reference in
  `firmware/core/` computes (the back-to-back test, bit for bit). So the
  C in `firmware/core/` is quoted here as the reference.
- The chip layer, `firmware/stm32/`, gives the board's scaling (§2).
- The plant, which exists only in simulation, comes from
  `model/mdl_ecu25kva.m` and `firmware/sim/engine.py` (§1).
- The circuits themselves are proven by SPICE simulation (the 28 blocks
  in `sim/blocks/`, explained in the Circuit Reference), not by
  closed-form equations. §2 gives the equations by which the firmware
  reads those circuits.

Calibration tables are given as tables. Between their points a value is
linear, and beyond the ends it is held flat (§0).

---

## 0. Notation

| Symbol | Meaning |
|---|---|
| $`k`$ | the tick: the controller runs every $`\Delta t = 1\ \mathrm{ms} = 0.001\ \mathrm{s}`$ (SysTick) |
| $`x[k]`$, $`x[k-1]`$ | a value at this tick, and at the one before |
| $`n`$ | engine speed, rpm; $`\omega = 2\pi n/60`$ in rad/s |
| $`m`$ | fuel per injection, mg |
| $`p`$ | rail pressure, bar |
| $`V_b`$ | battery (keyswitch) voltage, V |
| $`[c]`$ | 1 if the condition $`c`$ holds, else 0 |
| $`\wedge,\ \vee,\ \neg`$ | and, or, not |

Three operators appear throughout:

```math
\operatorname{clamp}(x, a, b) = \min\left(\max(x, a),\ b\right)
```

```math
\operatorname{round}(x) = \lfloor x + 0.5 \rfloor \qquad (x \geq 0)
```

The table lookup, `table_lookup` in `firmware/core/table.h`, for points
$`(x_0, y_0), \ldots, (x_{N-1}, y_{N-1})`$ with the $`x_i`$ ascending:

```math
\begin{aligned}
\mathcal{L}(v) &= y_0 && v \leq x_0 \\
\mathcal{L}(v) &= y_{i-1} + (y_i - y_{i-1})\,\frac{v - x_{i-1}}{x_i - x_{i-1}} && x_{i-1} \leq v < x_i \\
\mathcal{L}(v) &= y_{N-1} && v \geq x_{N-1}
\end{aligned}
```

Every integrator is forward Euler:

```math
x[k+1] = x[k] + \Delta t\, \dot{x}[k]
```

---

## 1. The plant: engine, generator, rail and sensors (simulation only)

The whole model's plant is a mean-value model, `plant` in
`model/mdl_ecu25kva.m`. It averages over the strokes instead of modelling
each one, and it is stepped every 1 ms. Its constants are read from
`firmware/sim/engine.py`, so it runs the same engine as the Python
simulator. §1.8 gives what that simulator does differently. On the
genset the real engine replaces all of this section.

### 1.1 Speed: Newton's law for rotation

```math
J\,\frac{d\omega}{dt} = T_\mathrm{ind} + T_\mathrm{st} - T_f - T_\mathrm{load}
```

```math
\omega[k+1] = \operatorname{clamp}\left(\omega[k] + \Delta t\,\dot{\omega}[k],\ 0,\ 400\ \mathrm{rad/s}\right), \qquad n = \frac{60}{2\pi}\,\omega
```

where $`J = 2.0\ \mathrm{kg\,m^2}`$ is the engine and the alternator's
rotor together.

### 1.2 The torques

| Torque | Equation | Constants |
|---|---|---|
| Combustion | $`T_\mathrm{ind} = \dfrac{W\, \tilde{m}\, N_\mathrm{cyl}}{4\pi}`$ | $`W = 19.5\ \mathrm{J/mg}`$ (42.6 kJ/g × 0.46); $`N_\mathrm{cyl} = 3`$; $`4\pi`$: each cylinder fires once in two turns |
| Friction | $`T_f = 10 + 0.006\, n`$ | N·m |
| Generator | $`T_\mathrm{load} = \dfrac{1000\, P_\mathrm{load}\, \rho(n)}{\eta\, \max(\omega, 1)}`$, $`\rho(n) = \min\left(1, (n/1410)^2\right)`$ | $`P_\mathrm{load}`$ in kW; $`\eta = 0.9`$; the alternator's voltage regulator rolls the power off below 1410 rpm |
| Starter | $`T_\mathrm{st} = 100\,(1 - n/165)`$ while cranking and $`n < 165`$, else 0 | 100 N·m stall, 165 rpm at no torque |

The generator draws constant power, so its torque grows as the speed
falls. §14 shows what that does to the governor.

### 1.3 The fuel's delay

The fuel that burns, $`\tilde{m}`$, lags the command $`m`$ by about one
cycle:

```math
\tilde{m}[k] = a\,\tilde{m}[k-1] + (1 - a)\, m[k], \qquad a = e^{-\Delta t/\tau_f} = e^{-1/40}, \quad \tau_f = 40\ \mathrm{ms}
```

### 1.4 Rail pressure: fuel in minus fuel out

```math
\frac{dp}{dt} = B\,\left(Q_\mathrm{pump} - Q_\mathrm{leak} - Q_\mathrm{inj}\right), \qquad 0 \leq p \leq 1800\ \mathrm{bar}
```

```math
\begin{aligned}
Q_\mathrm{pump} &= \frac{4.0}{1500}\, n\, (1 - f) && \mathrm{cm^3/s;\ the\ valve\ is\ normally\ open} \\
Q_\mathrm{leak} &= 10^{-4}\, p && \mathrm{cm^3/s} \\
Q_\mathrm{inj} &= 0.0012\, \tilde{m}\, N_\mathrm{cyl}\, \frac{n}{120} && \mathrm{cm^3/s;\ 0.0012\ cm^3/mg}
\end{aligned}
```

$`B = 750\ \mathrm{bar/cm^3}`$ is the fuel's bulk modulus over the rail
and pump volume, and $`f`$ is the metering valve's closed fraction (§1.5).
The upper limit, 1800 bar, is the relief valve.

### 1.5 The metering valve's coil: an R–L circuit

```math
i[k] = i[k-1] + \left(\frac{d\, V_b}{R_c} - i[k-1]\right)\left(1 - e^{-\Delta t/\tau_c}\right), \qquad \tau_c = 3\ \mathrm{ms}
```

```math
f = \min\left(1,\ \frac{i[k]}{1.8\ \mathrm{A}}\right)
```

Here $`d`$ is the PWM duty from the ECU and $`R_c`$ the coil's
resistance: 3.75 Ω nominal, measured 2.5–5 Ω on the set. The ECU reads
$`i[k-1]`$, the current already flowing, as a real ADC does.

### 1.6 What the sensors read

Each sensor's transfer function is applied to the plant's physical value:

```math
v = 0.5 + 4\,\frac{x - x_\mathrm{lo}}{x_\mathrm{hi} - x_\mathrm{lo}} \qquad \mathrm{V,\ for\ a\ linear\ 0.5{-}4.5\ V\ sensor}
```

| Sensor (pin) | Physical value | Span $`x_\mathrm{lo}`$–$`x_\mathrm{hi}`$ |
|---|---|---|
| Oil pressure (80) | $`p_\mathrm{oil} = 400\, n / 1500`$ kPa | 0–1000 kPa |
| Rail pressure (35) | $`p`$ from §1.4 | 0–1800 bar |
| Boost pressure (41) | $`p_\mathrm{boost} = 100 + 100\, P_\mathrm{load}/25`$ kPa | 50–400 kPa |
| EGR position (37) | the valve shut: $`v = 0.5`$ V | 0–100 % |
| Sensor supply | $`V_\mathrm{5V} = 5`$ V | |

The coolant (pin 33) and charge-air (pin 79) sensors are NTC
thermistors on the same front end. The NTC's resistance comes from
Bosch's table (§3.3), interpolated in $`\ln R`$. It is loaded by the
board's 100 k + 160 k divider and pulled up by 2.49 kΩ:

```math
R_\mathrm{NTC}(T) = \exp\left(\mathcal{L}_{\ln R}(T)\right), \qquad R = \left(\frac{1}{R_\mathrm{NTC}} + \frac{1}{R_L}\right)^{-1}, \qquad v = 5\,\frac{R}{R + R_\mathrm{pu}}
```

with $`R_L = 260\ \mathrm{k\Omega}`$ and $`R_\mathrm{pu} = 2490\ \Omega`$.
The coolant temperature is a scenario input; the charge air is
$`T_\mathrm{ca} = 30 + 0.6\, P_\mathrm{load}`$ °C.

### 1.7 Cylinder events

```math
\theta[k] = \theta[k-1] + 6\, n\, \Delta t \qquad \mathrm{degrees;\ 1\ rpm} = 6^\circ/\mathrm{s}
```

When $`\theta`$ reaches 240° (720° over 3 cylinders), 240° is taken off
and one cylinder event fires the injection interrupt.

### 1.8 The Python simulator's engine: what differs

`firmware/sim/engine.py` runs the same constants, but is resolved in
crank angle with a 20 µs step, so the real crank decoder and injection
timing can be tested against it:

| Item | Python simulator |
|---|---|
| Cycle angle | $`\theta \in [0, 720)`$; cylinder $`j`$'s phase $`\varphi_j = (\theta - 90 - 240\,j) \ \mathrm{mod}\ 720`$, $`j = 0, 1, 2`$ |
| Combustion | cylinder $`j`$ gives $`T_j = W\, m_j / \pi`$ while $`\varphi_j < 180^\circ`$ (its power stroke), where $`m_j`$ is the fuel it was given |
| Compression | a ripple $`T_c = 40 \sin\left(1.5\,((\theta - 90) \ \mathrm{mod}\ 240)\right)`$ N·m, the angle in degrees |
| Generator | $`\max(\omega, 50)`$ in place of $`\max(\omega, 1)`$; friction only while $`\omega > 0`$ |
| Injection | fuel flows at $`0.00191\sqrt{p}`$ mg/µs from 323 µs after the start until the end of the command |
| Coil | the same law, stepped every 20 µs: $`1 - e^{-20\ \mu\mathrm{s}/3\ \mathrm{ms}}`$ |
| Coolant | $`\dot{T} = \left(75 + 15\, P_\mathrm{load}/20 - T\right) / 60\ \mathrm{s}`$ |
| Charge air | $`T_\mathrm{ca} = 35 + P_\mathrm{load}`$ °C |
| Crank wheel | an edge every 6°, except the two missing teeth: none where $`(\theta \ \mathrm{mod}\ 360)/6 \geq 58`$ |
| Cam | one edge per cycle, at $`\theta = 660^\circ`$ |

The modulo here is the floating-point remainder, kept in $`[0, 720)`$.

### 1.9 Worked: the steady state at 1500 rpm

At 1500 rpm, $`\omega = 157.08`$ rad/s and $`T_f = 19`$ N·m. The fuel
that balances the torques is:

```math
m = \frac{4\pi\,(T_f + T_\mathrm{load})}{W\, N_\mathrm{cyl}}
```

| | No load | 20 kW |
|---|---|---|
| $`T_\mathrm{load}`$ | 0 | $`20\,000 / (0.9 \times 157.08) = 141.5`$ N·m |
| Fuel $`m`$ | $`4\pi \times 19 / 58.5 = 4.08`$ mg | $`4\pi \times 160.5 / 58.5 = 34.5`$ mg |
| Rail set point (§7) | 827 bar | 1171 bar |
| $`Q_\mathrm{inj}`$, $`Q_\mathrm{leak}`$ | 0.18, 0.08 cm³/s | 1.55, 0.12 cm³/s |
| Valve closed fraction: $`1 - f = (Q_\mathrm{inj} + Q_\mathrm{leak})/4`$ | $`f = 0.93`$ | $`f = 0.58`$ |
| Duty at 14.5 V: $`d = 1.8\, f\, R_c / V_b`$ | 0.43 | 0.27 |
| Injection time (§9) | 397 µs | 850 µs |

A higher rail target needs a more open valve, so the duty falls as the
load rises. The governor has to find these values itself.

---

## 2. The board: from pin to number

The chip layer (`firmware/stm32/adc.c`, `app_main.c`, `board.h`)
turns each ADC reading into the volts at the ECU's pin, which is what the
core works in.

### 2.1 The ADC

The ADC's reference is the 3.3 V analog supply, measured each scan
against the chip's internal reference. $`\mathrm{VREFINT\_CAL}`$ is that
reference's reading, stored by ST in the factory with the supply at
3.000 V:

```math
\begin{aligned}
V_\mathrm{DDA} &= 3.0\,\frac{\mathrm{VREFINT\_CAL}}{x_\mathrm{VREFINT}} && \mathrm{if}\ 3.1 < V_\mathrm{DDA} < 3.5\ \mathrm{V} \\
V_\mathrm{DDA} &= 3.30\ \mathrm{V} && \mathrm{otherwise}
\end{aligned}
```

Each channel is converted 16 times and averaged in hardware, to 12 bits:

```math
x = \frac{1}{16} \sum_{j=1}^{16} x_j, \qquad v_\mathrm{pin} = x\, \frac{V_\mathrm{DDA}}{4095}
```

### 2.2 Front ends: the ECU pin's voltage

```math
v = \frac{v_\mathrm{pin}}{G}
```

| Input | Front end | $`G`$ |
|---|---|---|
| Coolant (33), rail (35), EGR position (37), charge air (79) | 100 k / 160 k divider | $`160/260 = 0.615`$ |
| Oil (80), boost (41) | INA592 difference stage | $`1/2`$ |
| Sensor supply 5 V | 10 k / 15 k | $`15/25 = 0.6`$ |
| Battery (04) | 120 k / 10 k | $`10/130 = 0.0769`$ |
| Sync (09) | 22 k / 10 k | $`10/32 = 0.3125`$ |
| Injector boost rail (100 V) | 2 × 499 k / 24.9 k | $`24.9/1022.9 = 0.0243`$ |

### 2.3 Currents: shunt and amplifier

Each current passes a shunt, amplified 20 times (INA181A1):

```math
i = v_\mathrm{pin}\, A, \qquad A = \frac{1}{20\, R_\mathrm{shunt}}
```

| Current | Shunt | $`A`$ |
|---|---|---|
| Metering valve coil | 50 mΩ | 1.0 A/V |
| EGR bridge | 20 mΩ | 2.5 A/V |
| Injector banks A, B | 5 mΩ | 10 A/V |

The metering coil's shunt carries current only while its switch is on.
So the ADC samples it once per PWM period, at the middle of the on-time:
the timer's compare 1 is set to half its compare 4 (§2.4).

### 2.4 PWM outputs

Both PWM timers count at $`170\ \mathrm{MHz}/3`$. At 1 kHz one period is
$`N = 56\,666`$ counts.

```math
\begin{aligned}
C_\mathrm{MU} &= \operatorname{round}\left(\operatorname{clamp}(d, 0, 1)\, N\right), && C_\mathrm{sample} = \lfloor C_\mathrm{MU}/2 \rfloor \\
e &= \operatorname{clamp}(d_\mathrm{EGR}, -0.95, 0.95), && C_\mathrm{EGR} = \operatorname{round}\left(\vert e \vert\, N\right)
\end{aligned}
```

The EGR bridge is sign–magnitude: leg A (pin 59) switches when
$`e > 0`$, leg B (pin 81) when $`e < 0`$. The bridge is enabled only
while $`C_\mathrm{EGR} \neq 0`$. With the stall guard holding it off,
$`e = 0`$.

### 2.5 The injector stage's thresholds

The injector stage compares the bank shunt's ADC reading with
thresholds in counts, recomputed when $`V_\mathrm{DDA}`$ changes
(`inj_logic.c`):

```math
c(I) = \min\left(4095,\ \operatorname{round}\left(\frac{I}{10\ \mathrm{A/V}\cdot V_\mathrm{DDA}}\, 4095\right)\right)
```

| Level | Current | Counts at 3.30 V |
|---|---|---|
| Peak (from the 100 V rail) | 18 A | 2234 |
| Hold, low and high (from the battery) | 9 A, 11 A | 1117, 1365 |
| Over-current: every switch off | 26 A | 3226 |

The boost rail's help in the hold phase is a budget per injection,
proportional to the rail's voltage at the injection's start:

```math
t_\mathrm{assist} = \operatorname{round}\left(60\ \mu\mathrm{s} \cdot \operatorname{clamp}\left(\frac{V_\mathrm{boost} - 90}{95 - 90},\ 0,\ 1\right)\right)
```

No single injection runs longer than 5000 µs. A start already more than
50 µs late is skipped, not shifted.

---

## 3. Sensors: voltage to physical value

`firmware/core/sensors.c`, model `ecu_sensors` (and `ecu_sensaux` for
the charge air).

### 3.1 Trim and ratiometric correction

Each channel $`i`$ has an end-of-line trim, a gain $`g_i \in [0.9, 1.1]`$
and an offset $`o_i \in [-0.1, 0.1]`$ V (1 and 0 untrimmed). The sensors
are ratiometric, so each reading is scaled by the measured 5 V supply:

```math
\begin{aligned}
V'_\mathrm{5V} &= g_5\, V_\mathrm{5V} + o_5, && V^*_\mathrm{5V} = V'_\mathrm{5V}\ \mathrm{if}\ 4.5 \leq V'_\mathrm{5V} \leq 5.5,\ \mathrm{else}\ 5 \\
v_r &= \left(g_i\, v_i + o_i\right) \frac{5}{V^*_\mathrm{5V}}
\end{aligned}
```

The charge-air channel has no trim: $`v_r = v \cdot 5 / V^*_\mathrm{5V}`$.

### 3.2 Linear sensors

```math
x = x_\mathrm{lo} + \frac{v_r - 0.5}{4}\,\left(x_\mathrm{hi} - x_\mathrm{lo}\right)
```

| Sensor | $`x_\mathrm{lo}`$–$`x_\mathrm{hi}`$ | Low limit $`v_\mathrm{lo}`$ | Default while faulted | SPN |
|---|---|---|---|---|
| Oil pressure | 0–1000 kPa | 0.2 V | 300 kPa | 100 |
| Rail pressure | 0–1800 bar | 0.2 V | 1000 bar | 157 |
| Boost pressure | 50–400 kPa | 0.2 V | 100 kPa | 102 |
| EGR position | 0–100 % | 0.2 V | 0 % | 27 |
| Coolant (NTC, §3.3) | | 0.1 V | 90 °C | 110 |
| Charge air (NTC, §3.3) | | 0.1 V | 40 °C | 105 |

### 3.3 The NTC sensors

First the board's divider is taken off: the pull-up's
$`R_\mathrm{pu} = 2490\ \Omega`$, then the $`R_L = 260\ \mathrm{k\Omega}`$
across the NTC:

```math
R = R_\mathrm{pu}\, \frac{v_r}{5 - v_r}, \qquad R_\mathrm{NTC} = \frac{R\, R_L}{R_L - R} \quad (R < R_L;\ \mathrm{otherwise}\ 10^9\ \Omega)
```

Then the temperature, from Bosch's 2.5 kΩ NTC table, interpolated in
$`\ln R`$ between the two points $`R_{j+1} < R_\mathrm{NTC} \leq R_j`$:

```math
T = T_j + (T_{j+1} - T_j)\, \frac{\ln\left(R_j / R_\mathrm{NTC}\right)}{\ln\left(R_j / R_{j+1}\right)}
```

Beyond the table it reads −40 °C or 150 °C. A NaN reads −40 °C.

| T (°C) | −40 | −30 | −20 | −10 | 0 | 10 | 20 | 30 | 40 | 50 |
|---|---|---|---|---|---|---|---|---|---|---|
| R (Ω) | 45313 | 26114 | 15462 | 9397 | 5896 | 3792 | 2500 | 1707 | 1175 | 834 |
| **T (°C)** | **60** | **70** | **80** | **90** | **100** | **110** | **120** | **130** | **140** | **150** |
| R (Ω) | 596 | 436 | 323 | 243 | 187 | 144 | 113 | 89 | 71 | 57 |

### 3.4 A sensor's fault

Each tick, each reading is classified as high, low or good:

```math
\begin{aligned}
q &= 3 && \neg(v_r \leq 4.8\ \mathrm{V})\qquad \mathrm{high,\ and\ NaN} \\
q &= 4 && v_r < v_\mathrm{lo}\qquad \mathrm{low} \\
q &= 0 && \mathrm{otherwise}
\end{aligned}
```

The latched code $`F`$ changes only after the classification has
disagreed with it, fault against no fault, for 100 ms without a break:

```math
\begin{aligned}
b[k] &= b[k-1] + 1, && \mathrm{if}\ [q \neq 0] \neq [F \neq 0];\quad \mathrm{at}\ b = 100:\ F \leftarrow q,\ b \leftarrow 0 \\
b[k] &= 0,\ \ F \leftarrow q\ \mathrm{if}\ q \neq 0, && \mathrm{otherwise}
\end{aligned}
```

The value the rest of the ECU uses:

```math
\begin{aligned}
x &= x_\mathrm{default} && F \neq 0 \\
x &= \mathrm{the\ conversion\ of}\ v_r && F = 0 \wedge q = 0 \\
x &= x[k-1] && F = 0 \wedge q \neq 0\qquad \mathrm{held\ while\ the\ fault\ is\ being\ timed}
\end{aligned}
```

---

## 4. Crank and cam: speed and angle

`firmware/core/crank.c`, model `ecu_crank`. The crank wheel has 60 − 2
teeth: an edge every 6°, and a gap of 18° where two teeth are missing.
Times are in µs.

The period between edges $`j-1`$ and $`j`$:

```math
P_j = t_j - t_{j-1}
```

- **Pause.** If $`P_j > 50\,000`$ µs, the decoder loses sync and starts
  afresh.
- **Glitch.** An edge is noise and dropped if it comes too soon:
  $`P_j < P_\mathrm{tooth}/2`$, where
  $`P_\mathrm{tooth} = P_{j-1}/3`$ after the gap and $`P_{j-1}`$
  otherwise.
- **The gap.** An edge closes the gap when
  $`P_j > 1.5\,P_{j-1}`$. That period spans
  $`\delta_j = 18^\circ`$; every other spans $`\delta_j = 6^\circ`$.
- **Sync.** The decoder is in sync when the gap comes after exactly 57
  more edges. A gap anywhere else, or a 58th edge without one, loses it.

Speed, over the last six periods (0 until six have been seen):

```math
n = \frac{\sum_{i=1}^{6} \delta_i}{\sum_{i=1}^{6} P_i} \cdot \frac{10^6}{6} \qquad \mathrm{rpm}
```

The cycle angle at the latest edge, and at the next. $`c`$ is the edge
count since the gap (0–57), and $`r \in \{0, 1\}`$ the revolution, from
the cam:

```math
\begin{aligned}
\theta &= 360\, r + 6\, c \\
\theta_\mathrm{next} &= \theta + 18 && c = 57\qquad \mathrm{the\ gap\ comes\ next} \\
\theta_\mathrm{next} &= \theta + 6 && \mathrm{otherwise}
\end{aligned}
```

```math
u = \frac{10^6}{6\, n} \qquad \mu\mathrm{s\ per\ degree}
```

While in sync, no edge for 50 000 µs is a lost sync (636), checked every
tick.

**The cam.** The cam's edges in each revolution are counted, with the
crank count at the first and the last edge. Two signatures match if
they have the same count and their first and last edges are each within
2 teeth: $`\vert a - b \vert \leq 2`$. The marker revolution ($`r = 0`$)
is the one with more cam edges; with the same number, the one whose
first edge comes earlier, then the one whose last edge does. The phase
is taken once two consecutive whole revolutions differ. A revolution
that matches neither signature stops injection until one matches again.
The learned signatures are forgotten at a second such miss before two
clean revolutions in a row, or at the first if they were never
confirmed.

---

## 5. Engine state and speed state

`firmware/core/mode.c`, models `ecu_mode`, `ecu_spdst`, `ecu_relay`.

### 5.1 The engine's state

| From | To | When |
|---|---|---|
| OFF | WAIT | the ignition is on |
| WAIT | CRANK | the first crank edge |
| CRANK | RUN | phased (§4) and $`n \geq 400`$ rpm, checked at each edge |
| any | SHUTDOWN | a trip (§11.5) |
| SHUTDOWN | OFF | the ignition low for $`\geq 500`$ ms with $`n = 0`$, then on again |

The fuel commanded in each state:

```math
\begin{aligned}
m &= m_\mathrm{gov} && \mathrm{RUN} \\
m &= 30\ \mathrm{mg} && \mathrm{CRANK} \\
m &= 0 && \mathrm{otherwise}
\end{aligned}
```

The engine counts as **stopped** after no crank edge for 1000 ms.

### 5.2 Speed states: what the governor aims for

With $`e_n = \vert n - n_\mathrm{tgt} \vert`$ ($`n_\mathrm{tgt}`$ from §6):

| From | To | When |
|---|---|---|
| OFF | IDLE, or OPERATING | RUN; IDLE only if an idle time is set (none today) |
| IDLE | OPERATING | the idle time has run |
| OPERATING | STEADY | $`e_n \leq 15`$ rpm for 1000 ms without a break |
| STEADY | OPERATING | $`e_n > 30`$ rpm |
| any | OFF | not RUN |

### 5.3 The main relay

The relay is on while the ignition is on. After the ignition goes off it
stays on (after-run) until the engine is stopped and the data are saved,
or for at most 60 s.

---

## 6. The speed governor: speed to fuel

`firmware/core/govern.c`, model `ecu_gov`. A PI controller with a ramped
set point, an optional droop, and limits.

**At RUN entry** (bumpless): $`I = m = 30`$ mg, the fuel it was cranking
on, and $`n_\mathrm{set} = \min(n, 1500)`$, the speed the engine has
reached.

**Every tick:**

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

- With droop, the target falls 4 % between no fuel and the rated
  34 mg: 1500 rpm to 1440 rpm.
- The integral is clamped to the fuel's own range (0–45 mg), which is
  the anti-windup.
- The underspeed checks are armed once the ramp has finished:
  $`\mathrm{RUN} \wedge n_\mathrm{set} \geq n_\mathrm{tgt}(m) - 1`$.

---

## 7. Rail pressure: fuel to valve current

`firmware/core/rail.c`, models `ecu_railset`, `ecu_rail`.

The set point comes from the old Bosch ECU at 1500 rpm:

```math
p_\mathrm{set} = \mathcal{L}_\mathrm{rail}(m_r), \qquad m_r = m_\mathrm{gov}\ \mathrm{in\ RUN,\ else}\ 30\ \mathrm{mg}
```

| Fuel (mg) | 6.5 | 8.5 | 9.5 | 10.5 | 14.5 | 16.5 | 18.5 | 20.5 | 25.5 | 26.5 |
|---|---|---|---|---|---|---|---|---|---|---|
| Rail (bar) | 827 | 838 | 885 | 994 | 994 | 1046 | 1108 | 1147 | 1156 | 1171 |

The valve is normally open, so more current means **less** fuel and
pressure. The error is therefore pressure minus set point. The command
$`c`$ is the valve current as a fraction of full: 1 is 1.8 A, valve
closed.

```math
\begin{aligned}
e_p[k] &= p[k] - p_\mathrm{set}[k] \\
I_p[k] &= \operatorname{clamp}\left(I_p[k-1] + K_I\, e_p[k]\, \Delta t,\ 0,\ 1\right) && K_I = 0.01\ \mathrm{/(bar\,s)} \\
c[k] &= \operatorname{clamp}\left(I_p[k] + K_P\, e_p[k],\ 0,\ 1\right) && K_P = 0.002\ \mathrm{/bar}
\end{aligned}
```

Outside CRANK and RUN, $`c = 1`$ (closed). With the rail sensor
faulted, $`c = 1 - 0.3 = 0.7`$: a fixed 30 % opening.

---

## 8. The metering valve: current command to PWM duty

`firmware/core/actuate.c`, models `ecu_musup`, `ecu_mucur`,
`ecu_muclose`. The units of the command are full current,
$`I_\mathrm{full} = 1.8`$ A. $`R_\mathrm{nom} = 3.75\ \Omega`$, so the
coil needs $`V_\mathrm{full} = 1.8 \times 3.75 = 6.75`$ V for a command of 1.

The battery voltage used in the duty, $`V^*_b`$, is $`V_b`$ if
$`6 \leq V_b \leq 18`$ V, and otherwise 13.5 V.

### 8.1 Supervision: is the current reading believed?

$`d^-`$ is the duty of the tick before, and $`i`$ the measured current:

```math
\mathrm{odd} = \mathrm{valid} \wedge \left( \left(\frac{d^-\, V_b}{6.91} > 0.25 \wedge i < 0.05\right) \vee i > 3.0 \right)
```

```math
\begin{aligned}
b[k] &= b[k-1] + 1\ \ \mathrm{if\ odd,\ else}\ 0 \\
\mathrm{meas} &= \mathrm{valid} \wedge b < 10 \wedge \neg\, \mathrm{active}(1347/5) \wedge \neg\, \mathrm{active}(1347/6)
\end{aligned}
```

The 6.91 Ω is the coil at +125 °C. If even that coil would carry over
0.25 A at this duty and none flows, the circuit is open.

**Learning the coil's resistance.** This runs while the reading is
believed, $`6 \leq V_b \leq 18`$, $`i \geq 0.9`$ A and
$`0.05 < d^- < 0.95`$. The time constant is 1 s, and the learned value
starts at 3.75 Ω:

```math
R_m = \operatorname{clamp}\left(\frac{d^-\, V_b}{i},\ 1.85,\ 6.91\right), \qquad R[k] = R[k-1] + 0.001\,\left(R_m - R[k-1]\right)
```

**The command passed on:**

```math
\begin{aligned}
c' &= c && \mathrm{meas} \\
c' &= c\, \frac{\operatorname{clamp}(R, 1.85, 6.91)}{3.75} && \mathrm{otherwise,\ the\ feedforward\ alone\ on\ the\ learned\ coil}
\end{aligned}
```

### 8.2 The current loop: PI plus feedforward

```math
d_\mathrm{ff} = c'\, \frac{6.75}{V^*_b}
```

Without a believed reading: $`I_m = 0`$ and
$`d = \operatorname{clamp}(d_\mathrm{ff}, 0, 1)`$. With one:

```math
\begin{aligned}
e_i &= c' - \frac{i}{1.8} \\
u &= d_\mathrm{ff} + I_m[k-1] + K_P\, e_i && K_P = 0.1 \\
I_m[k] &= \operatorname{clamp}\left(I_m[k-1] + K_I\, e_i\, \Delta t,\ -0.5,\ 0.5\right) && K_I = 10\ \mathrm{/s}
\end{aligned}
```

The integral is held instead when that would push further into a limit,
$`(u \geq 1 \wedge e_i > 0) \vee (u \leq 0 \wedge e_i < 0)`$. Then:

```math
d = \operatorname{clamp}\left(d_\mathrm{ff} + I_m[k] + K_P\, e_i,\ 0,\ 1\right)
```

**Closing at once** (at a trip, and at reset):

```math
d_\mathrm{close} = \operatorname{clamp}\left(\frac{\operatorname{clamp}(R, 1.85, 6.91)}{3.75}\cdot \frac{6.75}{V^*_b},\ 0,\ 1\right)
```

---

## 9. Injection: fuel to angle and time

`firmware/core/inject.c`, models `ecu_soi`, `ecu_injdur`. The
scheduling runs at each crank edge, in the crank interrupt, once
phased.

### 9.1 When

The start of injection, degrees before top dead centre, from the old
ECU at 1500 rpm:

```math
\varphi_\mathrm{SOI} = \mathcal{L}_\mathrm{SOI}(m)
```

| Fuel (mg) | 6.5 | 8.5 | 11.5 | 14.5 | 17 | 18.5 | 20.5 | 26.5 |
|---|---|---|---|---|---|---|---|---|
| SOI (° BTDC) | 11.5 | 12.4 | 13.5 | 15.5 | 15.9 | 16.0 | 14.6 | 14.2 |

Cylinder $`j`$'s firing top dead centre is at $`90 + 240\,j`$ degrees of
the cycle ($`j = 0, 1, 2`$), so its start angle is:

```math
\alpha_j = \left(90 + 240\, j - \varphi_\mathrm{SOI} + 720\right) \ \mathrm{mod}\ 720
```

Each cylinder is scheduled at the edge whose interval holds its start
angle less a 1° lead, so the timer is never loaded too late:

```math
\theta \leq \alpha_j - 1 < \theta_\mathrm{next} \qquad (\mathrm{with}\ 720^\circ\ \mathrm{added\ where\ it\ wraps})
```

The start time is then:

```math
t_\mathrm{start} = t_\mathrm{edge} + \operatorname{round}\left(\left((\alpha_j - \theta) \ \mathrm{mod}\ 720\right) u\right)
```

At 1500 rpm, $`u = 111.1`$ µs per degree. The injections come
$`240 / (6 \times 1500)\ \mathrm{s} = 26.7`$ ms apart.

### 9.2 How long

The injector's flow rises with the square root of the rail pressure.
Both constants were measured on the old ECU:

```math
t_\mathrm{inj} = \operatorname{round}\left(323\ \mu\mathrm{s} + \frac{m}{0.00191 \sqrt{\max(p, 100)}}\right), \qquad t_\mathrm{inj} = 0\ \mathrm{if}\ m \leq 0
```

Here $`p`$ is the **measured** rail pressure. A rail off its set point
still delivers the fuel the governor asked for.

---

## 10. EGR: the position loop

`firmware/core/actuate.c`, models `ecu_egrtgt`, `ecu_egrpos`. The target
table is zero until an emissions calibration exists, so today the valve
rests closed on its spring.

```math
x^* = \mathcal{L}_\mathrm{EGR}(m) = 0\ \%
```

The derivative acts on the measurement, filtered:

```math
\dot{x}[k] = \frac{x[k] - x[k-1]}{\Delta t}, \qquad D[k] = D[k-1] + 0.1\,\left(\dot{x}[k] - D[k-1]\right)
```

The loop runs when it is enabled (RUN, the stall guard not holding it
off, the position sensor good) and $`x^* > 2\ \%`$. Otherwise
$`I = D = 0`$ and $`d = 0`$: the bridge coasts and the spring closes the
valve. When it runs:

```math
\begin{aligned}
e &= x^* - x \\
u &= K_P\, e + I[k-1] - K_D\, D[k] \\
I[k] &= \operatorname{clamp}\left(I[k-1] + K_I\, e\, \Delta t,\ -0.95,\ 0.95\right) && \mathrm{held\ if}\ (u \geq 0.95 \wedge e > 0) \vee (u \leq -0.95 \wedge e < 0) \\
d &= \operatorname{clamp}\left(K_P\, e + I[k] - K_D\, D[k],\ -0.95,\ 0.95\right)
\end{aligned}
```

The gains are $`K_P = 0.02`$ /%, $`K_I = 0.1`$ /(%·s) and
$`K_D = 0.0005`$ s/%. The filter's 0.1 per tick is a time constant of
$`-\Delta t / \ln(1 - 0.1) = 9.5`$ ms. Duty is capped at 0.95 because
the bridge's bootstrap needs a low phase.

The EGR current is filtered over the PWM for the diagnoses, with a time
constant of $`-\Delta t / \ln 0.95 = 19.5`$ ms:

```math
i_f[k] = i_f[k-1] + 0.05\,\left(i[k] - i_f[k-1]\right)
```

---

## 11. Diagnosis

`firmware/core/diag.c`, `mode.c`, `safety.c`, `ecu.c`; models
`ecu_diag`, `ecu_deb`, `ecu_lamps`, `ecu_safety` and the guards.

### 11.1 Debounce and heal

Every diagnosis has a condition $`c`$ each tick, a counter $`n`$ (ms)
and a state $`A`$ (0 healthy, 1 active), stepped by `deb_step`:

```math
\begin{aligned}
A = 0:\quad & A \leftarrow 1,\ n \leftarrow 0 && \mathrm{if}\ c \wedge n + 1 \geq T_d;\quad \mathrm{else}\ n \leftarrow (n + 1)\,[c] \\
A = 1:\quad & A \leftarrow 0,\ n \leftarrow 0 && \mathrm{if}\ \neg c \wedge n + 1 \geq T_h;\quad \mathrm{else}\ n \leftarrow (n + 1)\,[\neg c]
\end{aligned}
```

A fault sets on the $`T_d`$-th tick of an unbroken run of $`c`$, and
heals on the $`T_h`$-th tick of an unbroken run of $`\neg c`$. With
$`T_h = 0`$ it heals on the first tick without the condition.

### 11.2 The conditions

Shorthand:

- $`\mathrm{Run}`$: the state is RUN.
- $`\mathrm{Ign}`$: any state but OFF.
- $`\mathrm{Stop}`$: no crank edge for 1000 ms.
- $`\mathrm{Bat}`$: the battery is measured, $`V_b \geq 1`$ V.
- $`E`$: the EGR may be judged,
  $`\mathrm{Run} \wedge \neg \mathrm{off}_\mathrm{EGR} \wedge (\neg \mathrm{Bat} \vee 10 \leq V_b \leq 15)`$.
- "ok": a sensor has no fault code.

Where a threshold has two values, the second applies once the fault is
active, so that a reading on the line does not chatter.

| SPN/FMI | Fault | Condition | $`T_d`$ / $`T_h`$ (ms) |
|---|---|---|---|
| 2791/5 | EGR open circuit | $`E \wedge \vert d_\mathrm{EGR} \vert > 0.20 \wedge i_f \leq 0.10`$ A | 200 / 130 |
| 2791/0 | EGR stuck open | $`E \wedge \mathrm{ok}_x \wedge \vert d_\mathrm{EGR} \vert < 0.05 \wedge x > 35`$ % | 1000 / 200 |
| 2791/7 | EGR stuck shut | $`E \wedge \mathrm{ok}_x \wedge d_\mathrm{EGR} \geq 0.90 \wedge x < 35`$ % | 1000 / 200 |
| 1347/5 | Metering valve open circuit | $`\mathrm{valid} \wedge d\, V_b / 6.91 > 0.25 \wedge i < 0.05`$ A | 500 / 0 |
| 1347/6 | Metering valve over-current | $`\mathrm{valid} \wedge i > 3.0`$ A | 500 / 0 |
| 157/7 | Rail not following | $`\mathrm{Run} \wedge \mathrm{ok}_p \wedge \Delta > 150 \wedge \Delta > 0.25\, p_\mathrm{set}`$, $`\Delta = \vert p_\mathrm{set} - p \vert`$ | 2000 / 0 |
| 190/16 | Speed high (warning) | $`\mathrm{Run} \wedge n > 1590`$ | 4000 / 0 |
| 190/8 | Speed signal lost | $`\mathrm{Ign} \wedge \mathrm{Stop} \wedge \mathrm{ok}_\mathrm{oil} \wedge p_\mathrm{oil} > 200`$ kPa | 4000 / 0 |
| 100/2 | Oil pressure before cranking | $`\mathrm{WAIT} \wedge \mathrm{Stop} \wedge \mathrm{ok}_\mathrm{oil} \wedge 100 < p_\mathrm{oil} \leq 200`$ kPa | 500 / 0 |
| 168/16 | Battery high | $`\mathrm{Ign} \wedge \mathrm{Bat} \wedge V_b > 15.0`$ (14.5) V | 10 000 / 0 |
| 168/18 | Battery low | $`\mathrm{Run} \wedge \mathrm{Bat} \wedge V_b < 9.5`$ (10.0) V | 10 000 / 0 |
| 110/16 | Coolant hot | $`\mathrm{Ign} \wedge \mathrm{ok}_T \wedge T > 100`$ (98) °C | 2000 / 0 |
| 110/0 | Coolant too hot | $`\mathrm{Ign} \wedge \mathrm{ok}_T \wedge T > 104`$ (102) °C | 2000 / 0 |
| 111/18 | Coolant level low | $`\mathrm{Ign} \wedge`$ pin 43 open | 5000 / 1000 |
| 190/1 | Underspeed (stop) | armed (§6) $`\wedge\ n \leq 1310`$ | 4000 / 0 |
| 158/0 | ECU voltage high | $`\mathrm{Ign} \wedge \mathrm{Bat} \wedge V_b > 15`$ V | 5000 / 0 |
| 158/1 | ECU voltage low | $`\mathrm{Run} \wedge \mathrm{Bat} \wedge V_b < 10`$ V | 5000 / 0 |
| 970/31 | Stop switch held | $`\mathrm{Ign} \wedge (\mathrm{switch} \vee A)`$: held until the ignition goes off | 2500 / 0 |

### 11.3 Sensor faults that stop the set

A sensor's code from §3.4 is reported at once, except for the three
sensors whose faults stop the set. For those, the code passes one more
debounce (§11.1) of $`T_d`$, with $`T_h = 0`$:

| Sensor | $`T_d`$ | Reported after |
|---|---|---|
| Coolant 110/3, /4; oil 100/3, /4 | 1900 ms | 100 + 1900 = 2000 ms |
| Rail 157/3, /4 | 400 ms | 100 + 400 = 500 ms |
| Boost, EGR position, charge air | none | 100 ms |

### 11.4 The guards

Each guard is a timer on a condition:

| Guard | Raises | Clears |
|---|---|---|
| Boost rail over-voltage (520192/0) | $`V_\mathrm{boost} > 106`$ V for 20 ms: boost off and a trip, latched | the next ignition cycle |
| Boost rail high (520192/16) | $`V_\mathrm{boost} > 104`$ V for 2 s | not, for 2 s |
| Boost rail low (520192/18) | fuelling $`\wedge\ 0 < V_\mathrm{boost} < 80`$ V for 0.5 s | not, for 0.5 s |
| Water in fuel (97/31) | the switch on for 2 s | off for 2 s |
| Underspeed warning (190/18) | armed $`\wedge\ n < 1350`$ for 4 s | $`n > 1400`$ for 1 s, or not armed |

**The EGR stall guard** counts up and down:

```math
\begin{aligned}
h[k] &= \min(h[k-1] + 1,\ 1500) && i_\mathrm{EGR} > 5\ \mathrm{A} \\
h[k] &= \max(h[k-1] - 1,\ 0) && \mathrm{otherwise}
\end{aligned}
```

At $`h = 1500`$ the stall is counted: $`h \leftarrow 0`$, the bridge
cools for 5000 ms, and 2791/6 is raised. The bridge is off while it
cools, and for good after the third stall:

```math
\mathrm{off}_\mathrm{EGR} = [\mathrm{stalls} \geq 3] \vee [\mathrm{cooling} > 0]
```

### 11.5 Trips: SHUTDOWN at once

Checked every tick and at each crank edge:

| Trip | Condition |
|---|---|
| Overspeed (190/0) | $`n > 1650`$ rpm, below the DSE4522's 1680 / 1710 |
| Sync lost (636/2) | RUN and the crank decoder reports a fault |
| Ignition off | the ignition input is low |
| Stop switch | pin 25 closed (970/31 too if held 2.5 s, §11.2) |
| Boost over-voltage | §11.4 |

At a trip every pending injection is cancelled, the metering valve gets
$`d_\mathrm{close}`$ (§8.2), and the EGR duty goes to 0.

### 11.6 The lamps

Up to 16 active faults are kept; DM1 sends them all. Let $`\mathcal{S}`$
be the faults that stop the set:

> 190/0, 190/1, 190/8; 636/any; 520192/0; 110/0, /3, /4; 100/2, /3, /4;
> 157/3, /4, /7; 1347/any; 158/0, /1; 970/31.

The lamp byte is a bitwise OR over the active faults $`f`$:

```math
\begin{aligned}
\ell(f) &= \mathrm{RED} \vee \mathrm{PROTECT} = \mathtt{0x10} \vee \mathtt{0x01} = \mathtt{0x11} && f \in \mathcal{S} \\
\ell(f) &= \mathrm{AMBER} = \mathtt{0x04} && f \notin \mathcal{S} \\
L &= \bigvee_{f\ \mathrm{active}} \ell(f)
\end{aligned}
```

The DSE4522 shuts the set down on PROTECT (0x01). AMBER is a warning:
the engine keeps running.

---

## 12. Communication: J1939 and UDS scaling

`firmware/core/j1939.c`, `dtc_code.c`, model `ecu_j1939`. Bytes are
numbered from 1, as J1939 numbers them. Multi-byte values go least
significant byte first.

The 29-bit identifier, with priority $`P`$ and our source address
$`\mathrm{SA} = 0`$:

```math
\mathrm{ID} = 2^{26} P + 2^{8}\, \mathrm{PGN} + \mathrm{SA}
```

One byte of a physical value, rounded and kept inside the valid range;
0xFE (error) is sent when its sensor is faulted:

```math
\beta(x) = \operatorname{clamp}\left(\operatorname{round}(x),\ 0,\ 250\right)
```

| Message (PGN, priority) | Bytes | Value |
|---|---|---|
| EEC1 (61444, 3) | 4–5 | $`\operatorname{round}\left(\operatorname{clamp}(n, 0, 8031)/0.125\right)`$: 0.125 rpm/bit |
| ET1 (65262, 6) | 1 | $`\beta(T_\mathrm{coolant} + 40)`$: 1 °C/bit, −40 °C offset |
| EFLP1 (65263, 6) | 4 | $`\beta(p_\mathrm{oil}/4)`$: 4 kPa/bit |
| EFLP1 | 8 | coolant level: 0 when low, else 250 (0.4 %/bit: 0 % or 100 %) |
| IC1 (65270, 6) | 3 | $`\beta(T_\mathrm{ca} + 40)`$ |
| HOURS (65253, 6) | 1–4 | $`\lfloor s_\mathrm{engine}/180 \rfloor`$: 0.05 h/bit |

**DM1** (65226) carries the lamp byte (§11.6), then four bytes for each
fault. With $`\mathrm{OC}`$ the occurrence count:

```math
\begin{aligned}
b_1 &= \mathrm{SPN} \ \mathrm{mod}\ 256 \\
b_2 &= \lfloor \mathrm{SPN}/2^{8} \rfloor \ \mathrm{mod}\ 256 \\
b_3 &= 32\, \left(\lfloor \mathrm{SPN}/2^{16} \rfloor \ \mathrm{mod}\ 8\right) + \mathrm{FMI} \\
b_4 &= \mathrm{OC} \ \mathrm{mod}\ 128
\end{aligned}
```

**UDS**, KOEL's service tester on the second CAN (service 0x19), reads
a three-byte code:

```math
\mathrm{DTC} = 256\, C + F
```

Here $`C`$ is the 16-bit SAE J2012 code (P0118 is 0x0118) and $`F`$ the
J1939 FMI. Four codes seen from the old Bosch ECU keep Bosch's own
$`F`$. A fault not in the table reads $`\mathrm{0x1FFF00} + \mathrm{FMI}`$
(P1FFF). For example, coolant sensor high, 110/3, is P0118 and reads
0x011803.

---

## 13. Records

`firmware/core/log.c`.

- **Counters.** Every second, the ECU's seconds count up; the engine's
  only in RUN.
- **Load bands.** Engine seconds are also counted by the load fraction
  $`\lambda = m / 34`$, in five bands: below 0.25, 0.25–0.5, 0.5–0.75,
  0.75–1, and over 1.
- **Freeze frame.** Each stored fault keeps the conditions when it
  happened, one byte each with $`q(x) = \operatorname{clamp}(\operatorname{round}(x), 0, 255)`$:
  load $`q(100\,\lambda)`$ %, fuel $`q(m/0.25)`$, coolant $`q(T + 40)`$,
  oil $`q(p_\mathrm{oil}/4)`$ and battery $`q(V_b/0.2)`$. In DM4 the
  speed is sent as $`8\,n`$ (0.125 rpm/bit) and the rail in bar.
- **Trip recorder.** Every 20 ms it samples $`\operatorname{round}(n)`$,
  $`\operatorname{round}(m/0.25)`$, the state and
  $`\operatorname{round}(p)`$.

---

## 14. The loops, analysed

This section linearises the plant (§1) around a steady state at
1500 rpm, to see how fast and how calm each loop is. It is the analysis
behind the worked example in the PID tuning guide (`pid-tuning.md`,
§4–5), and `model/tune_gov.m` checks it against the whole model.

### 14.1 The speed loop

Around 1500 rpm, small changes $`\delta n`$ and $`\delta\tilde{m}`$
obey:

```math
\frac{d\,\delta n}{dt} = K\, \delta\tilde{m} + a\, \delta n - D
```

| Term | Formula | Value |
|---|---|---|
| Fuel's gain $`K`$ | $`\dfrac{60}{2\pi} \cdot \dfrac{W N_\mathrm{cyl}}{4\pi J}`$ | 22.23 rpm/s per mg |
| A 20 kW step $`D`$ | $`\dfrac{60}{2\pi} \cdot \dfrac{T_\mathrm{load}}{J}`$ | 675.5 rpm/s |
| Generator's slope $`a_L`$ | $`\dfrac{P_\mathrm{load}}{\eta\, J\, \omega_0^2}`$ | 0.450 /s at 20 kW, 0 at no load |
| Friction's slope $`a_f`$ | $`\dfrac{0.006}{J} \cdot \dfrac{60}{2\pi}`$ | 0.029 /s |
| Net $`a = a_L - a_f`$ | | 0.421 /s at 20 kW |

$`a`$ is positive under load because a slower engine meets a larger
load torque. It takes damping away, as shown below.

The fuel's delay and the governor (§1.3, §6):

```math
\delta\tilde{m} = \frac{\delta m}{\tau_f s + 1}, \qquad \delta m = -\left(K_P + \frac{K_I}{s}\right) \delta n
```

Together they give the loop's characteristic equation:

```math
s\,(s - a)(\tau_f s + 1) + K\,(K_P\, s + K_I) = 0
```

```math
\tau_f\, s^3 + (1 - a\tau_f)\, s^2 + (K K_P - a)\, s + K K_I = 0
```

**The flywheel alone** ($`\tau_f = 0`$, $`a = 0`$) is a second-order
loop:

```math
s^2 + K K_P\, s + K K_I = 0, \qquad \omega_n = \sqrt{K K_I}, \qquad \zeta = \frac{K K_P}{2\, \omega_n}
```

Today ($`K_P = 0.5`$, $`K_I = 2.0`$): $`\omega_n = 6.67`$ rad/s and
$`\zeta = 0.83`$.

**With the delay and the generator.** To first order in $`\tau_f`$, the
damping term loses $`\tau_f K K_I`$ and $`a`$:

```math
2\, \zeta\, \omega_n \approx K K_P - \tau_f\, K K_I - a
```

Today: $`11.11 - 1.78 - 0.42 = 8.91`$, so $`\zeta \approx 0.67`$. The
exact roots, solved by `tune_gov`, give 0.70 at 1.3 Hz.

**The hunting edge.** The damping is gone when the right-hand side
reaches zero. So the smallest P that does not hunt is:

```math
K_{P,\min} \approx \tau_f\, K_I + \frac{a}{K} = 0.04 \times 2.0 + \frac{0.421}{22.23} \approx 0.10\ \mathrm{mg/rpm}
```

At $`K_P = 0.1`$ the whole model hunts at 1.1 Hz under load, as this
predicts. The bench rule "delay × I + 0.02" is this equation.

**P alone is droop.** Without I, a steady fuel change $`\Delta m`$ needs
a steady speed error $`\Delta m / K_P`$: $`30/0.5 = 60`$ rpm between no
load and 20 kW.

### 14.2 The rail loop

At 1500 rpm, one unit of valve command takes the pump's whole flow:

```math
K_r = B \cdot \frac{4.0}{1500} \cdot n = 750 \times 4.0 = 3000\ \mathrm{bar/s\ per\ unit}
```

The leak's own slope, $`B \times 10^{-4} = 0.075`$ /s, is small beside
it. As in §14.1:

```math
\omega_n = \sqrt{K_r K_I} = \sqrt{3000 \times 0.01} = 5.5\ \mathrm{rad/s}, \qquad \zeta = \frac{K_r K_P}{2\, \omega_n} = 0.55, \qquad t_s \approx \frac{4}{\zeta\, \omega_n} = 1.3\ \mathrm{s}
```

### 14.3 The current loop

One unit of duty drives $`V_b/(R_c\, I_\mathrm{full})`$ units of current:
$`14.5/(3.75 \times 1.8) = 2.15`$ at 14.5 V. The feedforward does most of
the work. The I part corrects what it misses in about:

```math
t_i \approx \frac{1}{K_I \cdot 2.15} = \frac{1}{10 \times 2.15} = 47\ \mathrm{ms}
```

That is many times faster than the rail loop around it, as a cascade
needs.

### 14.4 What "good" means: ISO 8528-5 class G2

On the rated load step (20 kW), with $`n_r = 1500`$ rpm:

```math
\begin{aligned}
\frac{n_r - n_\mathrm{min}}{n_r} &\leq 10\ \% && \mathrm{the\ dip\ on\ load,\ so\ at\ least\ 1350\ rpm} \\
n_\mathrm{max} &< 1650\ \mathrm{rpm} && \mathrm{the\ rise\ on\ rejection,\ our\ trip\ (tighter\ than\ G2's\ 12\ \%)} \\
t_\mathrm{rec} &\leq 5\ \mathrm{s} && \mathrm{back\ inside\ the\ steady\ band} \\
\mathrm{band} &\leq 1.5\ \% && \mathrm{the\ steady\ speed\ band}
\end{aligned}
```

The whole model with today's gains dips to 1444 rpm (3.7 %); the old
Bosch ECU's recording dips to 1352 rpm (9.8 %). The engine, not the
model, decides the gains (`pid-tuning.md` §6).
