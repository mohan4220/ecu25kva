# The STM32G474 in Simulink: a model of the chip that generates its program

**For:** anyone bringing up the prototype board, or learning how a
Simulink model becomes a program on our microcontroller. It describes
`model/mcu/mcu_g474.slx`, a model of the prototype's chip, the
STM32G474VET6: its pins, clock, ADCs and timer as Simulink blocks.
From that model Embedded Coder and ST's STM32CubeMX generate a complete
program, with `main()`, clock set-up, pin set-up and drivers included,
that is flashed straight onto the board. Most of the guide is in
section 6: **the points to note**.

**What you need:** MATLAB R2026a with Simulink, Embedded Coder and the
STM32 Microcontroller Blockset (all installed here). To generate code you
also need ST's tools, installed once (section 4).

```matlab
cd C:\Users\<you>\ecu25kva\model\mcu
mdl_mcu_g474        % rebuilds mcu_g474.slx from the script (seconds)
test_mcu_g474       % 35 checks, then the code generation (about 5 minutes)
open_system('mcu_g474')
```

---

## 1. What it is, and how it differs from the ECU models

The ECU's own software is already Simulink: 27 models whose generated C
is the ECU's logic (`docs/simulink-input-guide.md`). Those models
generate **logic only**, for a generic Cortex-M. The chip's drivers,
the clock, the pins, the ADC scans, the crank capture and the injector
stage, are hand-written C in `firmware/stm32/`, and they call the
generated logic.

This model does the opposite. It holds the **chip itself**: each
peripheral is a block, and the generated program owns the whole chip.

| | ECU models (`model/*.slx`) | Board model (`model/mcu/mcu_g474.slx`) |
|---|---|---|
| Hardware setting | generic ARM Cortex-M | STM32G4xx Based (the blockset's G4 target) |
| Generates | the logic: one C function per part | a whole program: `main()`, clock, pins, drivers, scheduler |
| Chip set-up | hand-written, `firmware/stm32/` | from the CubeMX project `ecu25kva_g474.ioc` |
| Timing | called by our interrupts: 1 ms, each crank tooth, each cam edge | SysTick every 1 ms, Simulink's own scheduler |
| Flashed as | the ECU firmware (`app_model`) | a bring-up program, instead of the ECU firmware |
| Proven by | back-to-back against the hand-written C, 19 scenarios, 51 whole-model checks | `test_mcu_g474.m` (section 5), then the board |

The two are not mixed. Flashing this program replaces the ECU firmware
on the chip; flashing the ECU firmware again (`ecu25kva.slx`, **Flash**)
puts it back. Use it to see the board's pins, ADCs and PWM work before
the ECU firmware runs, and to learn how the chip is driven from Simulink.

---

## 2. What the program does

```
 every 10 ms    ADC1 IN8 (PC2) ──┐                    ┌──▶ PB7   LED, 1 Hz blink
                ADC2 IN1 (PA0) ──┤                    ├──▶ PC11  WDI kick, toggled every 5 ms
                ADC3 IN1 (PB1) ──┼──▶  logic  ────────┼──▶ PD5   main relay = ignition
                PC10 ignition ───┤   (ours)           ├──▶ PD14  BOOST_DIS, held high
                PD10 stop     ───┘                    └──▶ PE1   TIM20 CH4, metering valve PWM

     readings kept as named globals: v_clt, v_bat, v_5v, ignition, stop_sw
     one value to change while it runs: mu_duty_pct (0 %)
```

| Pin | Block | What it carries | Scaling (`firmware/stm32/board.h`) |
|---|---|---|---|
| PC2 | ADC1, regular, 1 conversion | coolant temperature sensor | `v_clt` = counts × 3.3/4095 × 26/16 (G_RATIO) |
| PA0 | ADC2, regular, 1 conversion | battery, 120k/10k divider | `v_bat` = counts × 3.3/4095 × 13 (G_VBAT) |
| PB1 | ADC3, regular, 1 conversion | sensor 5 V supply | `v_5v` = counts × 3.3/4095 × 25/15 (G_5V_MON) |
| PC10 | Digital Port Read | ignition, through an NPN buffer | pad low = ignition **on** (inverted) |
| PD10 | Digital Port Read | stop switch | pad high = contact closed |
| PB7 | Digital Port Write | LED | 500 ms on, 500 ms off: the program is running |
| PC11 | Digital Port Write | TPS3850 watchdog input | toggled every 5 ms: a falling edge every 10 ms |
| PD5 | Digital Port Write | main relay | on while the ignition is on |
| PD14 | Digital Port Write | BOOST_DIS | high: the 100 V boost converter stays off |
| PE1 | PWM Output, TIM20 CH4 | metering valve | 1 kHz, duty `mu_duty_pct`, limited to 0–100 % |

Every other output on the board (the seven injector gates, the EGR
bridge, the buzzer relay) is set low by the CubeMX project when the chip
starts, and nothing in the model touches it.

The files, all in `model/mcu/`:

| File | What it is |
|---|---|
| `mdl_mcu_g474.m` | builds `mcu_g474.slx`. Edit this, not the `.slx`: the next run rebuilds the model |
| `ecu25kva_g474/ecu25kva_g474.ioc` | the STM32CubeMX project: the chip, its clock, every pin's job and level |
| `test_mcu_g474.m` | the checks of section 5 |
| `mcu_g474.slx` | the model |
| `mcu_g474.png`, `mcu_g474_logic.png` | the pictures in section 3, redrawn by `mdl_mcu_g474.m` |

---

## 3. Inside the model

Open `mcu_g474.slx`. The top level is the chip: the blocks marked STM32
are its peripherals, each set to a pin and a module (double-click one to
see the module, channel and sample time). In the middle is **logic**, an
atomic subsystem: the only part that is ours.

![The top level: the chip's peripherals around the logic](../model/mcu/mcu_g474.png)

Open **logic**:

![Inside logic](../model/mcu/mcu_g474_logic.png)

- Each ADC count goes through a **Data Type Conversion** to `single` and
  one **Gain** that does both steps: × 3.3/4095 gives the volts at the
  chip's pin, and ÷ the board's divider gain the volts at the ECU's
  connector (for the battery, 3.3/4095 × 130/10).
- **NOT** turns the ignition pad into "ignition on" (the buffer inverts).
- Two **Pulse Generators**, counted in 1 ms samples, make the LED blink
  (period 1000, width 500) and the watchdog kick (period 10, width 5).
- **Constant** `true` holds BOOST_DIS high.
- **Constant** `mu_duty_pct` through a **Saturation** 0..100 sets the
  metering valve's duty.

The model runs at two rates: 1 ms (the pulse generators) and 10 ms (the
ADCs, the inputs, the relay and the PWM duty).

---

## 4. Generating, building and flashing

### Once: install ST's tools

The blockset generates the chip set-up with STM32CubeMX and compiles with
ST's GCC. Neither is installed on this PC yet, so generation stops at its
first step. The test shows it:

```
NOT RUN  board model code generation: the STM32 tools are not installed here.
         MATLAB said: GNU Tools for STM32, CMSIS, CMSIS-DSP tool is not installed or
         registered to use with MATLAB and Simulink. Install ... by running command
         "stm32setup" in MATLAB command window.
```

1. In MATLAB run `stm32setup`. It downloads and registers **GNU Tools for
   STM32 13.2.1**, **CMSIS** and **CMSIS-DSP** (you accept Arm's licence).
2. It then asks for **STM32CubeMX 6.12.0**, the version this blockset
   (R2026a) requires. Download it from st.com (free; ST asks you to sign
   in), install it and give `stm32setup` its folder. STM32CubeIDE 2.3.0 is
   already installed here, but version 2 no longer contains CubeMX.
3. For **Build, Deploy & Start** it also needs **STM32CubeProgrammer**
   (st.com, free) to flash over the ST-LINK.

### Once: open the CubeMX project and save it

`ecu25kva_g474.ioc` was written by hand from ST's own example projects
and `board.h`, not saved by CubeMX, so CubeMX has not checked it yet.
Open it once in STM32CubeMX 6.12.0 and check:

- **Pinout:** the pins of section 2, with their labels; the ten injector
  and EGR outputs low; PD14 high (GPIO output level High).
- **Clock Configuration:** HSE 8 MHz → PLL source HSE → /M 2 → ×N 85 → /R 2
  → SYSCLK 170 MHz.
- **ADC1, ADC2, ADC3:** one regular conversion each (IN8, IN1, IN1),
  sampling 640.5 cycles, clock synchronous /4.
- **TIM20:** channel 4 PWM Generation, prescaler 2, period 56665.
- **SYS:** Timebase source TIM6; dead-battery signals disabled.
- **Project Manager:** Do not generate the main(); Advanced Settings: every
  driver **LL**, every init function generated as a call, none static.

Save. CubeMX may tidy the file (it sorts the lines and adds defaults);
commit that version. Then run the test again: it re-reads the `.ioc` and
checks the pins, their levels, the clock, TIM20 and the project settings.

### Every time

1. Open `mcu_g474.slx`. The **Hardware** tab shows the board: STM32G4xx
   Based.
2. **Build, Deploy & Start**: Simulink generates the C, CubeMX generates
   the chip set-up next to the `.ioc` (`ecu25kva_g474/Core`, `Drivers`;
   kept out of git), GCC compiles, and STM32CubeProgrammer flashes over
   the ST-LINK (SWD, PA13/PA14). The LED blinks once a second.
3. To generate without flashing: **Generate Code** (or set
   `GenCodeOnly` on). The test does that.

### Watching it run

The readings are named globals in the generated C (`v_bat`, `v_clt`,
`v_5v`, `ignition`, `stop_sw`). In STM32CubeIDE start a debug session on
the generated `.elf` and add them to **Live Expressions**: they update
while the program runs. Writing `mu_duty_pct` there changes the
metering valve's duty at once.

---

## 5. How the model is checked

`test_mcu_g474.m` checks what can be checked on this PC; results of
17 December 2026:

| Checked | Result |
|---|---|
| the model rebuilds from the script and compiles on STM32G4xx Based | pass |
| the `.ioc` is the STM32G474VET6, LQFP100; no `main()`; HAL time base TIM6; LL drivers, every init a call | pass |
| clock 8 MHz / 2 × 85 / 2 = 170 MHz; TIM20 170 MHz / 3 / 56666 = 1000.012 Hz, as `board.h` | pass |
| each of the 10 chip blocks against the `.ioc`: outputs, inputs, ADC module, channel and pin, TIM20 CH4 on PE1 (shown to fail when PB7 is made an input in the `.ioc`) | pass |
| 14 outputs start low, only BOOST_DIS high; the 7 injector gates and the EGR bridge among them | pass |
| the logic in a plain harness: 2048 counts → 21.4552 V battery, 1000 → 1.3095 V coolant, 3723 → 5.0004 V | pass |
| LED 1 Hz; WDI a falling edge every 10 ms (120 in 1.2 s); relay follows the ignition; stop switch; BOOST_DIS high | pass |
| duty 0 % by default, 25 → 25 %, 150 → 100 %, −5 → 0 % | pass |
| the logic's C has no `double` in it; `mu_duty_pct` is a named global | pass |
| the board model's own code: `mcu_g474.c` and the CubeMX project | **not run**: needs `stm32setup` and CubeMX |

The last line is the one that remains. After the installs, run the test
again: it then generates the whole program and checks that it is there.
After that, the board is the test: the LED blinks at 1 Hz, the WDI pin
shows a 100 Hz square wave on the scope (5 ms each way) and the board
does not reset, `v_bat` reads the bench supply, `v_5v` about 5.0 V.

---

## 6. The points to note

**1. The `.ioc` configures the chip; the blocks only use it.** A
Digital Port Write block on a pin that the `.ioc` does not set up as an
output writes to nothing; an ADC block reads the channels the `.ioc`
puts in its sequence, nothing else. The pin, channel and timer in each
block must match the `.ioc`, and the test checks every one. Add a pin in
CubeMX first, then the block.

**2. The blockset's rules for the CubeMX project.** It refuses to build
unless:

- *Do not generate the main()* is set: Simulink writes `main()`.
- The HAL time base is not SysTick. **SysTick runs Simulink's scheduler**
  (every 1 ms here). We use **TIM6**, not TIM2 as ST's NUCLEO example
  does, because on our board TIM2 captures the crank and cam (PD4, PD7).
- SysTick runs at the CPU clock (no /8).
- Every peripheral's init is generated as a function call, none
  `static`. We also use the **LL** drivers throughout, as the blockset's
  own examples do.

**3. The clock comes from the 8 MHz crystal.** 8 MHz / 2 × 85 / 2 =
170 MHz, as the ECU firmware. The generated start-up waits for the
crystal; if it does not start, the program stops there and the LED never
blinks. (The ECU firmware instead falls back to the internal 16 MHz
oscillator and blinks fast, `clock.c`.) No blink: check Y301 first.

**4. The scheduler and the step time.** The base rate is 1 ms: a SysTick
interrupt runs one step of the model. Single-tasking: each step must
finish within 1 ms, or it overruns. The 10 ms rate runs inside every
tenth step. The three ADC reads are the slowest part: each waits for
its conversion, 640.5 + 12.5 cycles at 42.5 MHz = 15.4 µs, so 46 µs every
10 ms. A hang stops the watchdog kicks, and the board resets (point 7).

**5. One channel per ADC, read by polling.** When the ADC block polls,
it returns only the **last** conversion of a sequence, so a sequence of
several channels needs DMA, set up in CubeMX. Here each reading has an
ADC of its own: coolant on ADC1, battery on ADC2, 5 V on ADC3. The ECU
firmware instead scans 12 channels on ADC2 and 3 on ADC3 by DMA, with 16×
oversampling, and keeps ADC1 for the injector shunts; it is not
affected. Sampling is the longest, 640.5 cycles: the battery divider
(120k/10k) is a 9.2 kΩ source.

**6. Volts are at VDDA = 3.30 V.** The model converts counts with the
nominal 3.30 V. The ECU firmware measures VDDA every time from the
chip's internal reference (VREFINT and its factory calibration, `adc.c`).
The readings here are as accurate as the 3V3_A regulator.

**7. The watchdog is a window.** The TPS3850 resets the chip if the
WDI kicks stop, **and also if they come too fast**. It is strapped for a
5–20 ms kick period. The model toggles WDI every 5 ms: a falling edge
every 10 ms, mid-window, as the ECU firmware (`ecu.c`, WDG_TOGGLE_MS 5).
Toggling every 1 ms (a falling edge every 2 ms) would reset the board as
surely as not kicking at all. A board that resets every fraction of a
second: look at WDI first.

**8. Safe at power-up, before the model runs.** CubeMX's pin set-up runs
before the first step. It drives every injector gate, the EGR bridge
and the buzzer relay low, and BOOST_DIS high, so the 100 V boost converter
never starts in this program. The ECU firmware does the same in
`pins_safe()`, except that it starts BOOST_DIS low as well and lets the
core switch the boost off on a fault. The
`.ioc` also disables the USB-C dead-battery pull-downs that come up at
reset on PB4 and PB6; PB6 is CAN2's transmit pin.

**9. Single precision only.** The Cortex-M4F's FPU does single precision
in hardware; a `double` runs in software, many times slower. The model's
default type is `single`, the scaling constants are held as `single`,
and the test checks that the logic's C has no `double`. Fused
multiply-add is off (`Runtime.FFPContraction off`), so the chip rounds as
the ECU's tests do. The float ABI is hard (the FPU's registers).

**10. Named globals and the one tunable.** The readings have no pin, so
the model gives them names that survive into the C (storage class
*ExportedGlobal*) to watch from the debugger. `mu_duty_pct` is a
`Simulink.Parameter` in the model workspace, also *ExportedGlobal*: the
generated code reads it every 10 ms, so a write from the debugger takes
effect at once. The Saturation behind it holds any value to 0–100 %.

**11. The metering valve is normally open.** 0 % duty is no current and
an open valve; more duty closes it. With the engine stopped and no pump
turning, changing the duty only moves the valve. The ECU drives it from
the rail controller; here nothing does.

**12. The main relay follows the ignition only.** The ECU firmware also
holds the relay after the ignition goes off, until it has saved its data
(after-run, `ecu_relay`). This program drops it at once.

**13. Microsecond work stays hand-written.** A model stepped every 1 ms
cannot time an injection to the microsecond. The crank capture (TIM2),
the injection timing (TIM5) and the injector current control (ADC1
watchdogs, priority 0) stay hand-written C in `firmware/stm32/`, as
decided for the ECU (`docs/simulink-input-guide.md`). The blockset's
*Hardware Interrupt* block can run a subsystem from an interrupt, but
the injector stage is proven against its own tests, not a model.

**14. Edit the script, keep the `.ioc` in step.** `mcu_g474.slx` is
rebuilt by `mdl_mcu_g474.m`; a change made only in Simulink is lost at
the next rebuild. A change in CubeMX goes in the `.ioc`, which is in git;
CubeMX's generated `Core/` and `Drivers/` are rebuilt at each build and
are not.

**15. The licence.** The MATLAB here is an academic licence, and the
generated code says so. For learning and bench work only; regenerate
under a commercial licence before any commercial use.

---

## 7. Adding to it

- **More ADC channels:** add them to the sequence in CubeMX with DMA
  (circular), then set the block's *Number of conversions*. Or give each
  its own ADC while there are ADCs free (ADC4 and ADC5 are on other pins).
- **A CAN status frame:** enable FDCAN1 (PD0 RX, PD1 TX) in CubeMX at
  250 kbit/s as the ECU firmware (`can.c`): prescaler 17 (10 MHz time
  quanta), 40 quanta per bit, segment 1 = 34, segment 2 = 5, sample point
  87.5 %, SJW 3. Then an *FDCAN Write* block, classic CAN, extended
  identifier, sends the readings every 100 ms to the PCAN.
- **A sensor or switch input:** its pin in CubeMX as an input or ADC
  channel, a block, and the scaling from `board.h` in **logic**, with a
  check in `test_mcu_g474.m`.
