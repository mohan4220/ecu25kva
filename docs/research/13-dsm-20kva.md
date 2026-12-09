# 13. The 20 kVA set's DSM sheet: its fault diagnoses, and what this ECU took

**Source:** the owner's "DSM Sheet.pdf" (18 November 2026), the fault-diagnosis
table of the 20 kVA genset's controller. Its spreadsheet, `DSM Sheet.xlsx`,
adds a cause and a remedy for each row (9 December, at the end of this note). Each row gives a fault's code
(J1939 SPN and FMI), how it is detected, its debounce and healing times, and
what the lamp does.

**Status of every value here: from the 20 kVA set, not confirmed on the 25 kVA
engine.** What the firmware took is in `firmware/core/diag.h` and decisions
log §24. Each value there is marked as either "sheet" or "here" (chosen for
this set).

**Superseded in part, 23 Nov 2026 (decisions log §35):** where the 25 kVA
set's own DSE configuration has a figure, it replaces the sheet's. That
covers battery high and low (15.0 / 9.5 V, 10 s). And on the 25 kVA set the
DSE's coolant alarms never act (150 / 200 °C), so **"DSE" below is wrong for
coolant**: the ECU now raises 110/16 and 110/0 itself.

## The first thing: it is a different fuel system

The sheet's "Actuator" rows are for a fuel rack moved by an electronic
governor, with a position sensor on it: fuel rack position SPN 1210, rack
over-current, "governing actuator stuck" and "sweep stuck". This set is
common rail (Bosch MD1CS162), so none of those rows applies as written. They
map to the metering valve and the rail:

| 20 kVA (rack) | This set |
|---|---|
| Rack position short to battery or ground (1210/3, /4) | Rail pressure sensor high or low (157/3, /4). This already existed |
| Rack actuator over current (2551/6, above 4 A) | Metering valve over current, 1347/6 above 3.0 A. New. The loop holds at most 1.8 A, the closing current (decisions log 27) |
| Engine fuel rack position open (1210/8) | Metering valve open load, 1347/5. New |
| Governing actuator stuck (241/7) | Rail pressure not following its target, 157/7. New |

## Row by row

Mark: **Took** = in the firmware; **DSE** = the DSE4522's job here (this follows Bosch:
the MD1CS162 has no pin for it); **No** = not taken; **Have** = this
firmware already did it.

### EGR (an H-bridge with a position sensor; this set has the same)

| Code | Description | Detection (sheet) | Debounce / heal (sheet) | Here |
|---|---|---|---|---|
| 2791/0 | Valve jammed open | PWM < 5 %, position > 35 %, position voltage < 4470 mV, EGR operating | 20 / 20 loops | **Took** as 2791/0: duty below 5 %, position above 35 %, 1 s / 200 ms |
| 2791/1 | Position sensor source high | position voltage > 4470 mV | 10 / 10 loops | **Have**: SPN 27 FMI 3 above 4.8 V. FMI 1 is not J1939's "voltage high" |
| 2791/2 | Position sensor source low | position voltage < 200 mV | 35 / 35 loops | **Have**: SPN 27 FMI 4 below 0.2 V |
| 2791/5 | Open load | PWM > 20 % and current ≤ 0.1 A | 20 / 13 loops | **Took**: \|duty\| > 20 % and filtered current ≤ 0.1 A, 200 / 130 ms |
| 2791/6 | Over current | current > 6 A | 10 / 10 loops | **Have**: the stall guard, above 5 A for 1.5 s, then coast and retry (sized on this bridge) |
| 2791/14 | Under voltage | battery < 10 V | 3 / 3 | **Took** as a condition: EGR is diagnosed only from 10 to 15 V, with no separate code |
| 2791/17 | Short circuit | current > 6 A | 10 / 10 | **No**: the same condition as FMI 6, so the two can never be told apart |
| 2791/22 | Current limited | current > 6 A | 10 / 10 | **No**: FMI 22 is not a J1939 FMI (0–21 and 31) |
| 2791/31 | Jammed closed | PWM > 95 %, position < 35 % | 20 / 20 loops | **Took** as 2791/7 (J1939's "mechanical system not responding"), duty ≥ 90 % (this bridge tops out at 95 %), 1 s / 200 ms |
| 2802/3, /4 | EGR battery high / low | battery > 15 V / < 10 V | 3 / 3 | **Took** as the 10–15 V window above. Battery faults are 168/16 and /18 |

### Oil pressure (LOP), coolant (ECT), fuel level (FL)

| Code | Description | Sheet | Here |
|---|---|---|---|
| 100/1 | Oil pressure low (shutdown, red) | below 200 (or the switch open), 2 s | **DSE**: we send oil pressure (EFL/P1); the DSE shuts down |
| 601/18 | Low oil pressure warning | below 250, 2 s | **DSE** |
| 100/3, /4, 244/8 | Oil sensor voltage high / low / open | above 4600 mV / below 200 mV | **Have**: SPN 100 FMI 3 / 4 |
| 248/13 | Oil pressure before cranking | above 100, 0.5 s | **Took** as 100/2: above 100 kPa with the engine stopped, 2 s. Above 200 kPa with no crank teeth it is 190/8 instead (see Speed) |
| 110/0, 602/16 | Coolant over temperature 104 °C / warning 100 °C | 2 s | **DSE**: we send coolant temperature (ET1) |
| 110/3, /4, 246/8 | Coolant sensor resistance high / low / open | high: 3 k–20 kΩ, open: above 20 kΩ, low: below 10 Ω | **Have**: SPN 110 FMI 3 / 4. **The sheet's "Res_high" band is doubtful:** 3–20 kΩ is a normal cold reading for an NTC |
| 96/0, /1, /4, 247/8, 603/18 | Fuel level | resistance bands | **DSE** (no fuel level pin on the MD1CS162). **"High fuel level" (700–2800 Ω) is doubtful the same way** |

### Speed

| Code | Description | Sheet | Here |
|---|---|---|---|
| 190/0 | Overspeed (shutdown) | above 1650 rpm, 4 s | **Have**: 1650 rpm trips at once, below the DSE's 1680 / 1710 |
| 190/1 | Underspeed (shutdown) | at or below 1300 rpm, 4 s | **Have** as a warning: 190/18 below 1350 rpm. The DSE decides on frequency |
| 608/16 | High speed warning | above 1590 rpm | **Took** as 190/16, 2 s / 1 s, amber |
| 608/18 | Low speed warning | below 1425 rpm | **No**: the underspeed warning covers it, and droop alone takes the set to 1440 |
| 190/8 | Speed sensor erratic | frequency ≤ 100, OR (frequency 0 and oil > 200) | **Took** the second half only: oil above 200 kPa and no crank tooth for 1 s, 2 s. **The first half fires at standstill** |
| 608/13 | Pre-crank speed | frequency > 50 before cranking | **No**: the state machine already tracks teeth before CRANK |

### Battery, alternator, crank, stop, maintenance

| Code | Description | Sheet | Here |
|---|---|---|---|
| 604/16 | High battery warning | above 14.8 V, 5 s | **Took** as 168/16. This set charges at 14.5–14.6 V (field evidence 14 Oct), so the margin is 0.2 V. Check it on the bench |
| 605/18 | Low battery warning | below 11.9 V, 5 s | **Took** as 168/18, **running only**: cranking pulls any battery below 10 V |
| 158/0, /1 | ECU voltage high / low (shutdown) | above 15 V / below 10 V, 5 s | **No**: a battery is no reason to stop a genset; the DSE has its own battery alarms. **The sheet doesn't limit the low one to running** |
| 167/1, 606/18 | Charging alternator | below 12 V (6 s, shutdown) / 12.7 V | **DSE** (it has the charge-fail input). Our 168/18 covers charging lost while running |
| 252/13 | Crank attempts finished | | **DSE** |
| 970/31 | Emergency stop | pressed 2.5 s | **Have**: pin 25 latches SHUTDOWN at once, and the hardware kill doesn't wait |
| 1000/8, /9, /11 | Oil, air and fuel filter | running hours ≥ 45000 | **DSE**. **The fuel filter row has no variable, and 45,000 hours is not a filter interval** (probably minutes) |

## Mistakes and doubts in the sheet (not copied)

1. **Speed sensor erratic fires at standstill.** "Frequency ≤ 100" is true whenever
   the engine is stopped or cranking.
2. **Low ECU voltage (< 10 V, shutdown) and charging alternator (< 12 V, shutdown)
   are not limited to running.** Both would trip during cranking.
3. **The high and low battery warnings use the shutdown enables**
   (`shut_highBatt_V_enable`, `shut_lowBatt_V_enable`), not warning enables.
   It looks like a copy-paste error.
4. **2791/6, /17 and /22 have one condition** (current > 6 A), so they can't be told
   apart.
5. **Non-standard codes:** FMI 22 does not exist in J1939. Position voltage
   high/low should be FMI 3/4, not 1/2. SPNs 244–252, 601–608, 2802 and 2551
   look like the maker's own; the DSE4522 shows its text from the standard
   table. Check each against J1939-71 before use.
6. **Coolant "Res_high" (3–20 kΩ) and "High fuel level" (700–2800 Ω)** look
   like normal readings. Either they depend on an undocumented "state" value
   or they are mis-transcribed.
7. **Fuel filter:** the condition has no variable, and 45,000 is not hours.
8. **EGR STG healing uses the debounce calibration** (`CAL_Deb_STG`), not a
   healing one.
9. **The debounce counts have no loop time.** They are read here as a 10 ms
   loop.
10. **Cause and remedy, in the spreadsheet only (below):** 2791/6 (over
    current) carries a supply-voltage-high text, and 2791/22 (current
    limited) an open-wiring one.

## Lamps

The sheet's rule (amber: keeps running; red: shuts down) is this
firmware's too. Every red fault here also lights Protect, the lamp the DSE
stops the engine on.
- **Red + Protect: every row the sheet stops the engine on, as this ECU
  detects it** (decisions log §59, §60, the owner: "we have to follow the
  sheet"). These are:
  - overspeed and underspeed (190/0, 190/1), and the speed sensor (190/8);
  - coolant too hot and its sensor (110/0, /3, /4);
  - oil before cranking and its sensor (100/2, /3, /4);
  - the rail sensor and the rail off target (157/3, /4, /7), and the
    metering valve (1347/5, /6): the sheet's fuel rack;
  - ECU voltage (158/0, /1);
  - the stop switch held (970/31).

  Also this ECU's own: the crank position lost (636) and the boost rail
  (520192/0).
- **Amber:** the rest: the EGR rows and the warnings, as the sheet has
  them, and this ECU's own (coolant level, water in fuel and others).
- **The stop switch (pin 25)** stops the engine at once and latches until
  an ignition cycle (decisions log §18). Held 2.5 s, it is also 970/31.

## What the spreadsheet adds (9 December 2026)

The owner sent the sheet again: "Hope this helps for understanding Our
Design". The PDF is the 18 November file. Its source, `DSM Sheet.xlsx`, has
the same 51 rows, conditions and delays, plus two columns the PDF does not
print: **Cause** and **Remedy**. Two columns the PDF does print, on pages
with no row labels, are now matched to their rows: **Emission Related?**
and **Fault Action**.

### Emission related: the 11 EGR rows, and nothing else

Every EGR row is "Yes": 2791/0, 1, 2, 5, 6, 14, 17, 22 and 31, and
2802/3 and 4. Each is amber ("Amber Lamp Glows. Engine continues to run").
Every other row is "No".
- **Ours:** the EGR faults are amber, as the sheet says. Our DM1 never
  lights the MIL, the lamp J1939-73 §5.7.1 keeps for emission-related
  codes.
- **Whether Bosch lights it is not known:** no DM1 from the old ECU has
  been recorded. The 25 kVA set's DSE treats Malfunction as a warning, as
  it treats Amber, so either way the engine runs.
- **To check:** with the old ECU running, unplug the EGR valve and record
  DM1's lamp byte (the MIL is bits 8-7). If Bosch lights the MIL, ours
  should do the same for our six EGR codes: 27/3, 27/4 and 2791/0, /5, /6
  and /7.

### Fault action: the sheet's against ours

| The sheet's rows | Sheet | Ours | Why |
|---|---|---|---|
| Oil sensor (100/3, /4, 244/8), coolant sensor (110/3, /4, 246/8) | red | **red + Protect since §59** (100/3, /4, 110/3, /4), after the sheet's 2 s | Was amber (§53, Bosch's usual reaction). The owner: "Your sheet stops the engine; ours only warns" |
| The rack (1210/3, /4, /8, 241/7, 2551/6), as our rail and metering valve (157/3, /4, /7, 1347/5, /6) | red | **red + Protect since §60**; the rail sensor after the sheet's 0.5 s | Was amber (§24). 157/7 keeps its 2 s: the sheet's 0.5 s belongs to its actuator-stuck test, and on this rail deviation stored false faults in 3 of 19 scenarios |
| Oil before cranking (248/13, ours 100/2), speed sensor erratic (190/8) | red | **red + Protect since §60**, after the sheet's 0.5 s and 4 s | 100/2 now only before cranking, as the sheet's pre-crank |
| Underspeed (190/1) | red | **red + Protect since §60**, at or below 1310 rpm (the 25 kVA DSE's own stop), 4 s | The warning (190/18) stays beside it |
| ECU voltage (158/0, /1) | red | **red + Protect since §60**, 15 / 10 V, 5 s | 158/1 running only (doubt 2 above) |
| Turning before cranking (608/13) | red | not taken | Needs the start request, which only the DSE has: it cranks |
| Emergency stop (970/31) | red | **red + Protect since §60**, held 2.5 s, until the ignition cycles | The stop itself is at once (§18) |

The rest agree: the EGR rows and the warnings amber; overspeed and coolant
too hot stops. The rows the DSE keeps are its own, as it is this set's
controller: low oil, fuel level, charging, crank attempts and filters.
Overspeed trips at once, sooner than the sheet's 4 s.

### Cause and remedy

These are service texts for a technician, one per row. For 2791/31:
"EGR valve position at near zero position. Inspect the EGR valve for
sticking, carbon buildup or mechanical damage." The firmware and our tool
do not use them. In the EGR block, two do not fit their rows (doubt 10
above).
