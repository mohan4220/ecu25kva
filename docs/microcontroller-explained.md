# The Microcontroller, Explained Simply, and How to Change It Yourself

This guide goes with the learning plan ([learning-plan.md](learning-plan.md))
and the Simulink guide ([simulink-models-explained.md](simulink-models-explained.md)).
It explains the microcontroller part of the ECU in plain words: the chip, what
each of its parts does for the engine, and the code that sets it up. Then it
gives step-by-step recipes for the changes you are most likely to need, with
the checks that prove each change is safe.

The deep version, with every pin and every register, is the MCU design guide
([mcu-design-guide.md](mcu-design-guide.md)). Start here; go there when you
need the detail.

**Where things stand.** The chip firmware (`firmware/stm32`) has been
compiled, linked and checked on the PC. It has **not yet run on a board**:
bring-up (`prototype/docs/bring-up.md`) is where it meets the hardware.
STM32CubeProgrammer, needed to flash a board, is not installed yet.

Every name and number here comes from the project's files: mainly
`firmware/stm32/board.h`, `app_main.c`, `clock.c`, `adc.c`, `can.c`,
`timebase.c`, `gpio.c` and `prototype/stm32_pins.py`. Nothing in the project
was changed to write this guide.

---

## 1. What a microcontroller is, in one minute

A microcontroller is a small computer on one chip. It has:

| Part | What it is | Ours (STM32G474VET6) |
|---|---|---|
| **CPU** | does the sums, one instruction after another | Arm Cortex-M4F at 170 MHz, with hardware for decimal (`single`) maths |
| **Flash** | memory that keeps the program with the power off | 512 KiB |
| **RAM** | working memory, lost at power off | 128 KiB |
| **Peripherals** | small machines beside the CPU that do one job each, without the CPU watching: count time, make PWM, measure voltages, talk CAN | timers, ADCs, FDCAN, USB, DMA, watchdog support |
| **Pins** | the legs; each can be an input, an output, or belong to a peripheral | 100 pins (LQFP100 package) |

![The prototype board, top side](img/mcu/board_top.png)

*The prototype board (KiCad 3D render of `prototype/prototype.kicad_pcb`). The chip is U301, right of centre, with its 8 MHz crystal Y301, the debug connector J301 (for the ST-LINK) and the USB-C socket J302.*

The CPU **configures** the peripherals at start-up (writes numbers into their
**registers**), then mostly lets them work and reads or writes a few values
each millisecond.

Why this chip (memo 05, `docs/research/05-mcu-selection.md`): enough timers
for crank capture, injection and PWM; fast ADCs; two CAN controllers; and
STMicroelectronics' free tools. It is the **prototype's** chip. The
**production** board uses an NXP S32K148 (automotive-qualified, 125 °C), which
has a schematic but no firmware yet.

---

## 2. The three layers: the most important idea

The firmware is split so that each kind of change has one home:

```
 +--------------------------------------------------------------+
 |  CORE: the engine logic  (firmware/core, or the code generated |
 |  from the 27 Simulink models).  Decides: fuel, timing, faults. |
 |  Never touches a pin or a register.                            |
 +------------------------------+-------------------------------+
                                | one struct: ecu_io  (firmware/core/ecu.h)
                                | inputs: volts, switches, times
                                | outputs: duty, injections, relay, CAN
 +------------------------------+-------------------------------+
 |  CHIP LAYER  (firmware/stm32).  Turns pins and registers into   |
 |  ecu_io values and back.  Never decides anything about the      |
 |  engine.                                                         |
 +------------------------------+-------------------------------+
                                |
 +------------------------------+-------------------------------+
 |  THE BOARD  (prototype schematic and PCB): dividers, buffers,   |
 |  drivers, transceivers between the chip's pins and the engine.  |
 +--------------------------------------------------------------+
```

**The boundary is one C struct, `ecu_io`**, in `firmware/core/ecu.h`. For
example:

- the chip layer writes `io.v_clt` (coolant sensor volts) and `io.ignition`
  (1 = key on);
- the core writes `io.meter_duty` (metering valve, 0 to 1), `io.inj[]`
  (when and how long to fire each injector) and `io.main_relay`;
- the chip layer then turns `io.meter_duty` into a PWM on pin 88.

The core has four entry points: `ecu_init` (once), `ecu_tick_1ms` (every
millisecond), `ecu_crank_edge` and `ecu_cam_edge` (on each tooth), plus
`ecu_background` from the main loop.

Because of this split, the same core runs on the PC simulator, on this
STM32, and later on the S32K148: only the chip layer changes.

![One input and one output through the three layers](img/mcu/signal_path.png)

*One input and one output through every layer. Coolant temperature goes down from the connector to the core; the metering valve command goes up from the core to the connector. The orange boxes are the `ecu_io` struct: the only place the chip layer and the core meet. The valve's current also comes back: its shunt, PA6, ADC2 and `io.i_mu`.*

### Where do I change...?

| I want to change | Where it lives | Layer |
|---|---|---|
| a gain, limit, time or table (for example the overspeed rpm) | `firmware/core/*.h` and `*.c` (the models read the same numbers) | core |
| engine behaviour (when to stop, how to govern) | the Simulink model and its script, and the hand-written C twin in `firmware/core` | core |
| what a switch input **means** (for example open = coolant low) | `firmware/stm32/app_main.c`, `read_inputs` | chip |
| an analog input's **scaling** (after a divider change on the board) | `firmware/stm32/board.h`, the `G_...` constants | chip (and board) |
| a **PWM frequency** (metering valve, EGR) | `board.h` (and the timer's prescaler in `app_main.c`) | chip |
| the **CAN bit rate** | `firmware/stm32/can.c` | chip |
| **what** the CAN messages say | `firmware/core/j1939.c` and the `ecu_j1939` model | core |
| which **chip pin** a signal uses | `prototype/stm32_pins.py` and `board.h`, **and the board** | chip and board |
| the injector **currents** (peak, hold) | `board.h`, the `INJ_...` constants | chip |
| the **clock** or the **flash map** | `clock.c`, `board.h`, `build.py` | chip (rarely) |

---

## 3. What happens from power-on

![Start-up steps and the 1 ms tick](img/mcu/startup_tick.png)

*Left: the ten start-up steps of 3.1, run once. Right: the 1 ms tick of 3.2, run for ever once step 9 starts it. The interrupts in the dashed box (3.3) can come at any moment between.*

### 3.1 Start-up (`main` in `app_main.c`), in order

1. **`pins_safe()`** (`gpio.c`): every output that drives a power stage is
   written **low before** it is made an output, so no injector, valve or relay
   can switch on by accident. The board's pull-down resistors hold them until
   then.
2. **`clock_init()`** (`clock.c`): starts the 8 MHz crystal and raises the
   CPU to 170 MHz. If the crystal does not start within about 100 ms, it runs
   from the chip's internal 16 MHz oscillator instead, and the LED blinks at
   2 Hz to say so.
3. **`adc_init()`**, **`meter_init()`**, **`adc_mu_init()`**, **`egr_init()`**:
   the analog inputs, the metering valve PWM and its current sampling, the EGR
   bridge PWM.
4. **`ecu_init(&io)`**: the core starts.
5. **Stored data**: the fault memory and the end-of-line record are read from
   flash (only if the flash is in dual-bank mode, see 4.7).
6. **`read_inputs()`** once, so the core sees real values from the start.
7. **`timebase_init()`**, **`inj_hw_init()`**: the microsecond clock, crank
   and cam capture, the injector stage.
8. **`can_init()`** twice (J1939 and service), **`usb_init()`**.
9. **`systick_1ms()`**: the 1 ms heartbeat starts.
10. **The main loop**, for ever: `ecu_background` (saves, the watchdog
    check-in), flash writes, USB, and a reset if one was asked for.

### 3.2 Every millisecond (`SysTick_Handler`)

```
read_inputs()        pins and ADC values  -> io (volts at the connector, switch states)
ecu_tick_1ms()       the core: governor, rail, faults, J1939 ...  -> io outputs
inj_hw_sync()        hand new injection commands to the injector stage
write_outputs()      io outputs -> PWM duty, relay, watchdog kick, LED
can_pump(0), (1)     send queued CAN frames on both channels
```

It also measures how long all this took, in CPU cycles, and keeps the longest
in `tick_max_cycles`. The budget is 170 000 cycles (1 ms at 170 MHz), but the
target is **under about 40 000**, so that the same work will fit the
production chip (80 000 cycles per ms at 80 MHz) with a 2× margin.

### 3.3 On events (interrupts)

| Event | Handler | What it does |
|---|---|---|
| a crank tooth | `TIM2_IRQHandler` (capture channel 2) | gives the core the tooth's exact time: `ecu_crank_edge(&io, TIM2->CCR2)` |
| a cam edge | the same handler (channel 3) | `ecu_cam_edge(&io, TIM2->CCR3)` |
| an injection's start or end time | TIM5 compare (`inj_hw.c`) | switches the injector gates on time |
| the injector current crosses a limit | ADC1 watchdog (`inj_hw.c`) | peak reached, hold band, over-current |
| a CAN frame arrives | FDCAN1, FDCAN2 | hands it to the core |

### 3.4 Who may interrupt whom (priorities)

Lower number = more urgent.

| Priority | What | Why |
|---|---|---|
| 0 | injection timing (TIM5) and injector current (ADC1) | a late injector edge is wrong fuel; nothing may delay it |
| 2 | 1 ms tick, crank and cam capture, both CANs | the core's entry points, all at one level so they never interrupt each other |
| 3 | USB | the least urgent |
| (none) | the main loop | runs whenever nothing else is |

---

## 4. The chip's parts, one by one

### 4.1 The clock: 8 MHz to 170 MHz

- **Crystal Y301, 8 MHz** (`HSE_HZ`). Accurate, so CAN bit timing and
  microseconds are right.
- **The PLL multiplies it:** 8 MHz ÷ 2 × 85 = 340 MHz, ÷ 2 = **170 MHz**
  (`SYSCLK_HZ`), the chip's maximum.
- **Flash wait states 4, voltage range 1 boost:** the chip's rules for
  running at 170 MHz, set before the speed goes up.
- **All buses at 170 MHz,** so every timer counts at 170 MHz before its
  prescaler.
- **Fallback:** no crystal → the internal 16 MHz oscillator (÷ 4 × 85 ÷ 2,
  also 170 MHz, but less accurate). The LED then blinks at 2 Hz.
- **USB** has its own 48 MHz oscillator (HSI48), trimmed by the USB signal
  itself.

![The clock tree](img/mcu/clock_tree.png)

*The clock tree in `clock.c`: crystal, PLL, 170 MHz, and what each part makes of it. Dashed: the fallback and the USB clock.*

### 4.2 Pins (GPIO)

Each pin is set to one of: **input**, **output**, **alternate function**
(belongs to a peripheral, such as a timer or CAN; the number `AF` says
which), or **analog** (for the ADC).

- **Names:** `board.h` gives every pin a name, for example
  `#define P_MU_PWM PIN('E', 1)` is port E, pin 1 ("PE1").
- **Three helpers** (`gpio.c`): `pin_mode(p, mode, af)`, `pin_set(p, on)`,
  `pin_get(p)`.
- **No internal pull-ups or pull-downs:** the board has its own resistors.
- **Switch inputs are inverted by the board.** Each switch input goes through
  an NPN transistor buffer, so the chip pin (the "pad") reads the opposite of
  the connector. `read_inputs` turns the pad into what the core expects:

| Input | Connector pin | Chip pin | Code in `read_inputs` | Core sees 1 when |
|---|---|---|---|---|
| ignition | 71 | PC10 | `io.ignition = !pin_get(P_IGNITION)` | 12 V on pin 71 (key on) |
| water in fuel | 21 | PD8 | `io.wif = !pin_get(P_WIF)` | 12 V on pin 21 (water) |
| stop switch | 25 | PD10 | `io.stop_sw = pin_get(P_STOP)` | pin 25 grounded (stop) |
| diagnosis request | 14 | PD9 | `io.diag_sw = pin_get(P_DIAG)` | pin 14 grounded |
| droop switch | 23 | PE5 | `io.droop_sw = pin_get(P_DROOP)` | pin 23 grounded (droop on) |
| coolant level | 43 | PE4 | `io.clt_low = !pin_get(P_COOLANT_SW)` | pin 43 **open** (level low) |

Why the `!` differs: a 12 V "active-high" input turns the transistor on and
pulls the pad **low**, so `!` makes it 1. A contact-to-ground input turns the
transistor **off**, the pad goes **high**, so no `!` is needed. The coolant
level is the exception in meaning: closed means "level OK", so the core's
`clt_low` is the opposite again.

![The switch input buffer](img/mcu/switch_input.png)

*One switch input, as drawn in `hw/gen_sheet_discrete_io.py` (the prototype uses the same sheet). The dashed pull-up is fitted only on the four contact-to-ground inputs.*

### 4.3 Timers: time, capture and PWM

A timer is a counter that counts clock ticks. The **prescaler** (`PSC`)
divides the clock first: the counter steps at 170 MHz ÷ (PSC + 1). The
**auto-reload** (`ARR`) is where it wraps back to 0. A **compare** value
(`CCR`) inside that range switches a pin (PWM) or raises an interrupt; a
**capture** stores the count at the moment a pin changes.

| Timer | Bits | Clock after prescaler | Job | File |
|---|---|---|---|---|
| **TIM2** | 32 | 1 MHz (counts µs) | the ECU's microsecond clock; captures crank teeth (PD4, channel 2) and cam edges (PD7, channel 3) | `timebase.c` |
| **TIM5** | 32 | 1 MHz, started together with TIM2 | injection start and end times (compare) | `timebase.c`, `inj_hw.c` |
| **TIM20** | 16 | 56.67 MHz (PSC 2) | **metering valve PWM**, channel 4 on PE1 → pin 88, 1 kHz; channel 1 marks the middle of the on-time, when the ADC samples the coil current | `app_main.c` `meter_init` |
| **TIM1** | 16 | 56.67 MHz (PSC 2) | **EGR bridge PWM**, channels 1 and 2 on PA8, PA9 → pins 59, 81, 1 kHz | `app_main.c` `egr_init` |
| **SysTick** | 24 | 170 MHz | the 1 ms heartbeat | `clock.c` |

- **Why two 32-bit timers for time?** One timer has one interrupt priority.
  Crank capture is priority 2, injection is priority 0, so they need two
  timers counting the same microseconds.
- **The µs clock wraps** after 2³² µs, about 71.6 minutes. All time sums use
  unsigned subtraction, which handles the wrap.
- **PWM sums, metering valve:** ARR = 170 000 000 ÷ 3 ÷ 1000 − 1 = **56 665**.
  A duty of 0.5 puts CCR4 at 28 333.
- **Crank input filter:** the capture ignores pulses shorter than 8 clock
  ticks (a digital noise filter, `IC2F` = 3).

![How TIM20 makes the metering valve PWM](img/mcu/pwm_timer.png)

*How TIM20 makes the valve PWM, drawn from the register values in `meter_init` and `write_outputs` at a duty of 0.3. The counter climbs to ARR and wraps every 1 ms; the pin is on while the counter is below CCR4; channel 1 starts the ADC at half of CCR4, the middle of the on-time.*

### 4.4 The ADC: measuring voltages

An ADC turns a voltage on a pin into a number. Ours: 12 bits, so
**0 V → 0** and **3.3 V → 4095**.

- **Three ADCs are used:**
    - **ADC2** scans 12 channels in a loop: coolant, oil, rail, boost, EGR
    position, battery (two), sync input, boost rail monitor, EGR current,
    metering current, charge-air temperature (`ADC2_CHANNELS` in `board.h`).
    - **ADC3** scans the 5 V sensor supply monitor, the barometer and the
    chip's internal reference (VREFINT).
    - **ADC1** belongs to the injector stage: the two injector current shunts,
    about every 0.45 µs.
- **DMA** copies each result into memory by itself, so the 1 ms tick just
  reads the latest value: no waiting.
- **Oversampling 16×:** the ADC averages 16 conversions into one result, so
  noise is smaller.
- **VREFINT correction:** the chip's supply is not exactly 3.3 V; each scan
  measures the internal reference and corrects every reading
  (`adc_vdda()`).
- **The metering current** is sampled at the middle of each PWM on-time
  (triggered by TIM20 channel 1), where it equals the average coil current.

**From ADC number to connector volts.** The board shrinks each sensor's
voltage to fit 0 to 3.3 V. `read_inputs` divides by the board's ratio to get
back the volts at the connector, which is what the core wants:

```
pin volts       = count × VDDA ÷ 4095
connector volts = pin volts ÷ ratio          (ratio from board.h)
```

| Constant (`board.h`) | Value | Circuit | Used for |
|---|---|---|---|
| `G_RATIO` | 16/26 = 0.615 | 10k / 16k divider (rail); 100k / 160k, the same ratio but lighter (coolant, charge-air, EGR position) | coolant, rail, EGR position, charge-air |
| `G_DIFF` | 0.5 | INA592 difference amplifier, gain ½ | oil, boost |
| `G_VBAT` | 10/130 = 0.077 | 120k / 10k | battery |
| `G_5V_MON` | 15/25 = 0.6 | 10k / 15k | 5 V sensor supply |
| `G_SYNC` | 10/32 = 0.3125 | 22k / 10k | pin 09 sync input |
| `G_BOOST_MON` | 24.9/1022.9 | 2 × 499k / 24.9k | the 100 V injector boost rail |
| `A_PER_V_MU` | 1.0 A per V | 50 mΩ shunt × gain 20 | metering valve current |
| `A_PER_V_EGR` | 2.5 A per V | 20 mΩ × 20 | EGR current |
| `A_PER_V_INJ` | 10 A per V | 5 mΩ × 20 | injector current |

**Worked examples:**

- Coolant at 20 °C: the sensor pin is 2.49 V; × 16/26 = 1.53 V at the chip;
  that reads about 1901. Back: 1901 × 3.3 ÷ 4095 ÷ 0.615 = 2.49 V.
- Battery 13.5 V: × 10/130 = 1.04 V at the chip, about 1289.
- Injector at its 18 A peak: 18 × 0.1 = 1.8 V at the chip.

![From connector volts to an ADC number and back](img/mcu/adc_chain.png)

*The coolant example above, step by step: the board and the ADC turn 2.49 V into a number; `read_inputs` turns the number back into 2.49 V for the core.*

`prototype/check_io.py` checks every one of these ratios against the actual
resistors in the schematic, starting from the channel the firmware reads.

### 4.5 CAN: talking to the DSE and the service tool

| | CAN 1 | CAN 2 |
|---|---|---|
| Purpose | J1939 to the DSE controller | service link (UDS) for KOEL's tester and our tool |
| Speed | 250 kbit/s | 1 Mbit/s |
| Chip pins | PD0 (RX), PD1 (TX) | PB5 (RX), PB6 (TX) |
| Connector pins | 55 (H), 77 (L) | 87 (H), 86 (L) |
| Peripheral | FDCAN1 | FDCAN2 |

**How the bit rate is set** (`can.c`). The CAN clock is 170 MHz. A bit is
divided into **time quanta** (tq):

```
bit rate     = 170 000 000 ÷ (BRP × (1 + TSEG1 + TSEG2))
sample point = (1 + TSEG1) ÷ (1 + TSEG1 + TSEG2)
```

- 250 kbit/s: BRP 17, TSEG1 34, TSEG2 5 → 170 000 000 ÷ (17 × 40) =
  250 000; sample point 35/40 = 87.5 % (what J1939 asks for).
- 1 Mbit/s: BRP 10, TSEG1 14, TSEG2 2 → 170 000 000 ÷ (10 × 17) =
  1 000 000; sample point 15/17 = 88.2 %.

![One CAN bit divided into time quanta](img/mcu/can_bit.png)

*One bit on each CAN channel, cut into time quanta (tq). The chip reads the bit at the sample point, late in the bit, after the signal has settled.*

There are no filters in the chip: every frame goes to the core, which ignores
what is not for it.

### 4.6 Interrupts

An interrupt makes the CPU stop what it is doing, run a short function (a
"handler"), and go back. Section 3.4 lists ours. Two rules keep them safe:

- handlers are short: read a value, call the core, return;
- the main loop "masks" priority 2 while it copies shared data, so the tick
  cannot change it halfway (`core_mask()` / `core_unmask()`).

### 4.7 Flash memory: program and stored data

The 512 KiB flash is split in two banks. Code runs from bank 1; stored data
lives in bank 2, so writing data never stalls the running program.

| Address | What |
|---|---|
| 0x08000000 | the **bootloader**, 32 KiB: starts first, checks the application, can load a new one over USB or CAN |
| 0x08008000 | the application's header (written last, so a half-loaded program is never started) |
| 0x08008200 | the **application** (the ECU program, about 53 KiB today, all in bank 1) |
| 0x0807C000, 0x0807D000 | **fault memory**, two copies, 4 KiB each |
| 0x0807F000, 0x0807F800 | **end-of-line record** (trims, serial number), two copies |

![The flash memory map](img/mcu/flash_map.png)

*The flash map from `board.h`, not to scale. The application may grow to 0x0807C000, but while it stays below 0x08040000 (about 224 KiB of application) it runs entirely from bank 1, so saving data in bank 2 never pauses it.*

**Option bytes:** the chip must have **DBANK = 1** (dual bank, as it ships).
If not, the program runs but saves nothing.

### 4.8 The watchdog: a second opinion

An external supervisor chip (TPS3850) watches pin `P_WDT_KICK` (PC11). The core
toggles `io.wdg` every 5 ms (a falling edge every 10 ms), **but only while
the main loop has run in the last 50 ms**. If the program hangs, the kicks
stop, the supervisor resets the chip and also turns the injector gates off in
hardware (the `GATE_KILL` line, in about 23 ns). Bring-up checks this first: "the watchdog pin must show a falling
edge every 10 ms".

### 4.9 USB

A USB-C serial port (CDC, TinyUSB). The service tool
(`firmware/tools/ecu_service.py`) uses it to read faults, write the
end-of-line record and load new firmware without a programmer.

### 4.10 The injector stage, simply

The board has no injector driver chip: seven transistor switches, two current
shunts, and firmware (`inj_logic.c` decides, `inj_hw.c` switches).

1. **Start** (TIM5 says it is time): the low side of the cylinder and the
   bank's 100 V switch turn on. The current rises fast, about 0.5 A per µs.
2. **Peak:** ADC1 watches the shunt; at **18 A** the 100 V switch turns off.
   The needle has lifted.
3. **Hold:** the battery switch chops to keep the current between **9 and
   11 A**.
4. **End** (TIM5): everything off.

**Safety rules,** separate from the core: no peak within 60 µs ends the
injection; over 26 A ends it; never longer than 5 ms; a start found more than
50 µs late is skipped; two injections at once are refused.
`firmware/stm32/test_inj.c` tests all of this on a coil model on the PC.

![Injector current during one injection, simulated](img/mcu/injector_current.png)

*Simulated, not measured: the real `inj_logic.c` run on `test_inj.c`'s coil model, test case 1. The current reaches 18 A 37.7 µs after the start, falls back to the hold band, is held between 9.00 and 11.02 A, and ends at 2500 µs. The board's own measurement comes at bring-up.*

### 4.11 The status LED

| LED | Meaning |
|---|---|
| blinks 1 Hz | running, engine stopped |
| blinks 5 Hz | cranking or running |
| on steady | SHUTDOWN |
| blinks 2 Hz | the crystal failed; running on the internal oscillator |

---

## 5. The pins: the diagram, how they are set up, and every pin

The chip has 100 pins: 56 carry a signal, 14 are power and ground, two are
reset and BOOT0, and 28 are not connected. This section shows where each one
is (5.1), which engine signal reaches which pin (5.2), how the firmware sets a
pin up (5.3), and then every pin's set-up, group by group (5.4).

### 5.1 The pin diagram

![The STM32G474VET6 pin diagram](img/mcu/pin_diagram.png)

*All 100 pins of U301, seen from above. Drawn from the pin table in the MCU
design guide, section 3.1, which `prototype/mcu_pin_table.py --check` keeps
equal to ST's pin data, `prototype/stm32_pins.py` and `board.h`.*

How to read it:

- **The dot marks pin 1.** The pins are numbered anticlockwise: 1 to 25 down
  the left side, 26 to 50 along the bottom, 51 to 75 up the right side, 76 to
  100 along the top. This is how the chip sits on the board.
- **Each label** is the port name, then the schematic's net. `PE2` means
  port E, pin 2. A port is a group of up to 16 pins; this chip has ports A to
  G. The net (`INJ_HS_B`) is the wire's name in the schematic.
- **The colour** says what the pin is set to: an ADC input (17 pins), a
  peripheral such as a timer, CAN, USB or the debugger (15 pins), a plain
  input or output (22 pins), the crystal, reset and boot pins (4), power and
  ground (14), or not connected (28 pins). The numbers in the legend are
  counts of pins, not pin numbers.

### 5.2 From the engine connector to the chip

The signals the firmware uses: from the engine connector to the chip, and the
name in the code.

| Connector pin | Signal | Chip pin | Chip part | Name in code |
|---|---|---|---|---|
| 52, 74 | crank sensor (through a comparator) | PD4 | TIM2 capture ch 2 | `P_CRANK` |
| 46 | cam sensor | PD7 | TIM2 capture ch 3 | `P_CAM` |
| 73 / 29 / 07 | injector low side, cylinders 1 / 2 / 3 | PC6 / PC7 / PC8 | output | `P_INJ_LS1..3` |
| 03 | injector bank A (cyl 1, 3), 100 V switch | PC9 | output | `P_INJ_HS_A` |
| 05 | injector bank B (cyl 2), 100 V switch | PE2 | output | `P_INJ_HS_B` |
| (03 / 05) | battery hold switches, banks A / B | PE3 / PF2 | output | `P_INJ_HS_A_BAT`, `_B_BAT` |
| (shunts) | injector currents, banks A / B | PA2 / PA3 | ADC1 ch 3 / 4 | `ADC1_CH_BANK_A/B` |
| 88 | metering valve PWM | PE1 | TIM20 ch 4 (AF6) | `P_MU_PWM` |
| (shunt) | metering valve current | PA6 | ADC2 ch 3 | `AN_I_MU` |
| 59 / 81 | EGR bridge legs | PA8 / PA9 | TIM1 ch 1 / 2 (AF6) | `P_EGR_IN1`, `P_EGR_IN2` |
| — | EGR bridge enable | PA10 | output | `P_EGR_EN` |
| (shunt) | EGR current | PA7 | ADC2 ch 4 | `AN_I_EGR` |
| 50 | main relay | PD5 | output | `P_RLY_MAIN` |
| — | boost converter off | PD14 | output | `P_BOOST_DIS` |
| — | watchdog kick | PC11 | output | `P_WDT_KICK` |
| — | status LED | PB7 | output | `P_LED` |
| 71 | ignition | PC10 | input | `P_IGNITION` |
| 21 | water in fuel | PD8 | input | `P_WIF` |
| 14 | diagnosis request | PD9 | input | `P_DIAG` |
| 25 | stop switch | PD10 | input | `P_STOP` |
| 23 | droop switch | PE5 | input | `P_DROOP` |
| 43 | coolant level | PE4 | input | `P_COOLANT_SW` |
| 33 | coolant temperature | PC2 | ADC2 ch 8 | `AN_CLT` |
| 80 | oil pressure | PC4 | ADC2 ch 5 | `AN_OIL` |
| 35 | rail pressure | PC5 | ADC2 ch 11 | `AN_RAIL` |
| 41 | boost pressure | PC0 | ADC2 ch 6 | `AN_BOOST` |
| 79 | charge-air temperature | PC1 | ADC2 ch 7 | `AN_BOOST_T` |
| 37 | EGR position | PC3 | ADC2 ch 9 | `AN_EGR_POS` |
| 09 | sync input from the GCU | PB2 | ADC2 ch 12 | `AN_SYNC` |
| 04 / 06 | battery feeds | PA0 / PA1 | ADC2 ch 1 / 2 | `AN_VBAT`, `AN_VBAT2` |
| — | 100 V boost rail monitor | PB11 | ADC2 ch 14 | `AN_BOOST_MON` |
| — | 5 V sensor supply monitor | PB1 | ADC3 | `AN_5V` |
| — | barometer (on the board) | PB0 | ADC3 | `AN_BARO` |
| 55 / 77 | CAN 1 (through a transceiver) | PD0 / PD1 | FDCAN1 (AF9) | `P_CAN1_RX/TX` |
| 87 / 86 | CAN 2 (through a transceiver) | PB5 / PB6 | FDCAN2 (AF9) | `P_CAN2_RX/TX` |

The full table of all 100 chip pins is in the MCU design guide, section 3.1;
`prototype/mcu_pin_table.py --check` keeps it current.

### 5.3 How a pin is set up

Every port has a few **registers**. Each register holds one setting for all
16 pins of the port, a few bits per pin:

| Register | Bits per pin | What it chooses | Our setting |
|---|---|---|---|
| `MODER` | 2 | the **mode**: 00 input, 01 output, 10 alternate function, 11 analog | depends on the pin (5.4) |
| `OTYPER` | 1 | push-pull (drives high and low) or open-drain (only pulls low) | push-pull, on every pin we set |
| `OSPEEDR` | 2 | how fast an output's edges are: low, medium, high, very high | high (10): the gate drivers and CAN need sharp edges |
| `PUPDR` | 2 | the chip's own pull-up or pull-down resistor | none: the board has its own resistors |
| `AFR[0]`, `AFR[1]` | 4 | in alternate-function mode, **which peripheral** owns the pin: AF0 to AF15 | AF2 (TIM2), AF6 (TIM1, TIM20), AF9 (FDCAN) |
| `IDR` | 1 | the level on the pin now (read only) | read by `pin_get` |
| `BSRR` | 1 + 1 | switches an output high or low in one write | written by `pin_set` |

The four modes in plain words:

- **Input:** the chip only listens and reads the pin as 0 or 1. Our switch
  inputs.
- **Output:** the chip drives the pin to 0 V or 3.3 V itself. Our gates,
  relays, LED.
- **Alternate function (AF):** a peripheral drives or reads the pin: a
  timer's PWM or capture, a CAN controller. The AF number says which one.
  Each pin offers only certain AFs; ST's datasheet lists them, and
  `build.py --check` compares ours with ST's own data.
- **Analog:** the pin's digital part is switched off and the ADC measures the
  voltage. A pin in analog mode draws no current even if nothing is
  connected.

**One function sets a pin up**, `pin_mode` in `gpio.c`:

```c
void pin_mode(uint8_t p, int mode, uint8_t af)
{
    GPIO_TypeDef *g = pin_gpio(p);
    uint32_t n = PIN_NUM(p), m2 = 3u << (2u * n);
    uint32_t mbits = mode == PM_IN ? 0u : mode == PM_OUT ? 1u : mode == PM_AF ? 2u : 3u;
    if (mode == PM_AF) {
        volatile uint32_t *afr = &g->AFR[n >> 3];
        *afr = (*afr & ~(15u << (4u * (n & 7u)))) | (uint32_t)af << (4u * (n & 7u));
    }
    g->OTYPER &= ~(1u << n);                      /* push-pull */
    g->OSPEEDR = (g->OSPEEDR & ~m2) | (2u << (2u * n));   /* high: gate drivers and CAN */
    g->PUPDR &= ~m2;                              /* the board has the pulls */
    g->MODER = (g->MODER & ~m2) | mbits << (2u * n);
}
```

- **The AF number first, the mode last.** The pin keeps its old mode until
  everything else is ready, then switches in one write.
- **`AFR[n >> 3]`:** pins 0 to 7 have their AF number in `AFR[0]`, pins 8 to
  15 in `AFR[1]`, four bits each.
- **A pin is one byte.** `board.h` packs the port and the number together:
  `#define PIN(port, n) ((uint8_t)(((port) - 'A') << 4 | (n)))`, so
  `PIN('E', 1)` is 0x41, port E (4) pin 1. `PIN_PORT` and `PIN_NUM` take it
  apart again.

**What reset leaves.** After a reset nearly every pin is in **analog mode**:
not driving, not listening, drawing no current. The exceptions are the
debug pins PA13, PA14, PA15, PB3 and PB4, which start in AF0 so that a
debugger can connect at once (ST's reference manual RM0440, GPIO chapter).

**Who sets which pin, in the start-up order of 3.1:**

1. **`pins_safe()`** (`gpio.c`, step 1):
    - switches on the clocks of ports A to G (a port's registers cannot be
      written before);
    - releases the USB-C "dead battery" pull-downs that the chip puts on PB4
      and PB6 at reset, because PB6 is CAN 2's TX;
    - writes each of the **16 outputs low, then makes it an output**. PE1, PA8
      and PA9 are among them: they are low until their timers take them over
      in step 3;
    - makes the **9 inputs** inputs.
2. **`clock_init()`** (step 2): switching the crystal oscillator on takes PF0
   and PF1. They need no pin set-up.
3. **`meter_init()`, `egr_init()`** (step 3): PE1 becomes AF6 (TIM20
   channel 4); PA8 and PA9 become AF6 (TIM1 channels 1 and 2). **`adc_init()`
   and `adc_mu_init()` touch no pin:** the 17 analog pins stay in the analog
   mode reset gave them, and the ADC picks each by its channel number.
4. **`timebase_init()`** (step 7): PD4 and PD7 become AF2 (TIM2 channels 2
   and 3).
5. **`can_init()`** (step 8): PD0 and PD1 become AF9 (FDCAN1), PB5 and PB6
   AF9 (FDCAN2). **`usb_init()`:** the USB block uses PA11 and PA12 directly
   once it is on; on this chip they have no AF number (ST's GPIO data lists
   none).

Nothing changes a pin's set-up after start-up. From then on the firmware only
writes outputs (`pin_set`), reads inputs (`pin_get`) and sets the timers'
compare values.

### 5.4 Every pin's set-up, group by group

"Chip pin" is the number on the diagram; "connector" is the ECU connector's
pin. Every setting below comes from the code named in the last column.

**A. Plain outputs** (13 pins). Mode output, push-pull, high speed, no
pull. Written low before they become outputs, so none can switch anything on
at start-up; before that, the board's pull-downs hold the gates low.

| Chip pin | Port | Net | Drives | Connector | Who writes it |
|---|---|---|---|---|---|
| 65 | PC6 | INJ_LS_1 | cylinder 1 injector, low-side switch | 73 | `inj_hw.c` `write_gates`, priority 0 |
| 66 | PC7 | INJ_LS_2 | cylinder 2, low side | 29 | the same |
| 67 | PC8 | INJ_LS_3 | cylinder 3, low side | 07 | the same |
| 68 | PC9 | INJ_HS_A | bank A (cylinders 1 and 3), 100 V switch: the peak | 03 | the same |
| 1 | PE2 | INJ_HS_B | bank B (cylinder 2), 100 V switch | 05 | the same |
| 2 | PE3 | INJ_HS_A_BAT | bank A, battery switch: the hold | (03) | the same |
| 19 | PF2 | INJ_HS_B_BAT | bank B, battery switch | (05) | the same |
| 71 | PA10 | EGR_EN | EGR bridge enable | — | `write_outputs`: high only while the bridge drives |
| 87 | PD5 | RLY_MAIN | main relay, through a 5 V buffer (SN74AHCT1G125-Q1) and a FET | 50 | `write_outputs` ← `io.main_relay` |
| 62 | PD15 | RLY_BUZZER | buzzer relay, the same circuit | 69 | nothing: stays low |
| 61 | PD14 | BOOST_DIS | stops the 100 V boost converter when high | — | `write_outputs` ← `io.boost_dis` |
| 80 | PC11 | WDT_KICK | the TPS3850 supervisor's watchdog input | — | `write_outputs` ← `io.wdg`, toggled every 5 ms |
| 94 | PB7 | LED_STATUS | status LED | — | `write_outputs`: the blink codes of 4.11 |

The seven injector gates feed the injector stage's gate drivers (AUIRS2181 on
the high sides). They are written from the injection interrupt (priority 0),
not from the 1 ms tick, because their timing is in microseconds.

**B. PWM outputs** (3 pins). Output low first, then alternate function AF6.
Push-pull, high speed, no pull.

| Chip pin | Port | Net | Peripheral | Connector | Setting |
|---|---|---|---|---|---|
| 98 | PE1 | MU_PWM | TIM20 channel 4, PWM mode 1 | 88 (metering valve, low side through Q501) | 1 kHz; `CCR4` ← `io.meter_duty`; channel 1 at half of it starts the ADC |
| 69 | PA8 | EGR_IN1 | TIM1 channel 1 | 59 (EGR leg A, AUIRS2184 driver) | 1 kHz while `io.egr_duty` > 0, else held low |
| 70 | PA9 | EGR_IN2 | TIM1 channel 2 | 81 (EGR leg B) | 1 kHz while `io.egr_duty` < 0, else held low |

The EGR duty is limited to ±0.95, and the leg not switching is held low, which
brakes the motor through the low side.

**C. Switch and status inputs** (9 pins). Mode input, no pull. The eight
switch inputs have the NPN buffer of 4.2 in front, with its own 10k pull-up to
3V3_MCU; WDT_FAULT is the supervisor's output, with a 10k pull-up.

| Chip pin | Port | Net | Connector | In the code |
|---|---|---|---|---|
| 79 | PC10 | IN_IGNITION | 71 | `io.ignition = !pin_get(...)` |
| 55 | PD8 | IN_WIF | 21 | `io.wif = !pin_get(...)` |
| 56 | PD9 | SW_DIAG | 14 | `io.diag_sw = pin_get(...)`, no function yet |
| 57 | PD10 | SW_STOP | 25 | `io.stop_sw = pin_get(...)` |
| 4 | PE5 | SW_DROOP | 23 | `io.droop_sw = pin_get(...)` |
| 3 | PE4 | SW_COOLANT | 43 | `io.clt_low = !pin_get(...)` |
| 5 | PE6 | IN_AUDIO_ABORT | 20 | set as input, not read |
| 97 | PE0 | IN_OVERRIDE_SS | 24 | set as input, not read |
| 81 | PC12 | WDT_FAULT | — (the supervisor's WDO, 10k pull-up) | set as input, not read |

**D. Speed inputs** (2 pins). Alternate function AF2: TIM2 captures the time
of each edge.

| Chip pin | Port | Net | Connector | Board | Timer setting |
|---|---|---|---|---|---|
| 86 | PD4 | CRANK_EDGE | 52, 74 | TLV3201 comparator turns the inductive sensor's wave into 0 / 3.3 V | TIM2 channel 2, falling edge (`CRANK_FALLING`), filter: 8 clock ticks (`IC2F` = 3, about 47 ns) → `ecu_crank_edge` |
| 89 | PD7 | CAM_EDGE | 46 | Hall sensor output through 10k/16k and 22 nF | TIM2 channel 3, falling edge (`CAM_FALLING`), the same filter → `ecu_cam_edge` |

**E. CAN** (4 pins). Alternate function AF9. Each pair goes to a
TCAN1042HGV-Q1 transceiver whose logic side runs at 3.3 V.

| Chip pin | Port | Net | Peripheral | Connector | Bus |
|---|---|---|---|---|---|
| 82 | PD0 | CAN1_RX | FDCAN1 receive | 55 (H), 77 (L) | J1939 to the DSE, 250 kbit/s, 29-bit identifiers |
| 83 | PD1 | CAN1_TX | FDCAN1 transmit | | |
| 92 | PB5 | CAN2_RX | FDCAN2 receive | 87 (H), 86 (L) | service link, 1 Mbit/s, 11-bit identifiers |
| 93 | PB6 | CAN2_TX | FDCAN2 transmit | | (its reset pull-down released by `pins_safe`) |

**F. Analog inputs** (17 pins). Analog mode, left as reset sets it. The
sensor inputs all end in the same "tail" on the board: 22 nF, a BAV199 clamp
to 3V3_MCU and 1 kΩ into the pin, so the pin never leaves 0 to 3.3 V.

| Chip pin | Port | Net | ADC, channel | Connector | Board circuit | In the code |
|---|---|---|---|---|---|---|
| 17 | PC2 | COOLANT_T | ADC2 IN8 | 33 | NTC: 2.49k pull-up, 100k/160k | `io.v_clt` |
| 16 | PC1 | BOOST_T | ADC2 IN7 | 79 | NTC: 100k/160k | `io.v_bts` |
| 18 | PC3 | EGR_POS | ADC2 IN9 | 37 | potentiometer: 100k/160k | `io.v_egr` |
| 31 | PC5 | RAIL_P | ADC2 IN11 | 35 | 10k/16k | `io.v_rail` |
| 15 | PC0 | BOOST_P | ADC2 IN6 | 41 | INA592, gain ½ | `io.v_boost` |
| 30 | PC4 | OIL_P | ADC2 IN5 | 80 | INA592, gain ½ | `io.v_oil` |
| 20 | PA0 | V_BAT_1R_SNS | ADC2 IN1 | 04 | 120k/10k | `io.v_bat` |
| 21 | PA1 | V_BAT_2R_SNS | ADC2 IN2 | 06 | 120k/10k | sampled, not used |
| 34 | PB2 | SYNC | ADC2 IN12 | 09 | 22k/10k | `io.v_sync`, no function yet |
| 50 | PB11 | BOOST_MON | ADC2 IN14 | — | 2 × 499k / 24.9k (the 100 V rail) | `io.v_boost_rail` |
| 28 | PA6 | ISNS_MU | ADC2 IN3 | — | 50 mΩ shunt, INA181 gain 20 | `io.i_mu` (1 A per V) |
| 29 | PA7 | ISNS_EGR | ADC2 IN4 | — | 20 mΩ shunt, INA181 gain 20 | `io.i_egr` (2.5 A per V) |
| 33 | PB1 | SENSOR_5V_MON | ADC3 IN1 | — | 10k/15k | `io.v_5v` |
| 32 | PB0 | BARO | ADC3 IN12 | — | MPXHZ6115A on the board, 10k/16k | sampled, not used |
| 22 | PA2 | ISNS_INJ_A | ADC1 IN3 | — | 5 mΩ shunt, INA181 gain 20 | `inj_hw.c`: peak and hold limits, bank A |
| 25 | PA3 | ISNS_INJ_B | ADC1 IN4 | — | the same, bank B | the same, bank B |
| 51 | PB12 | VBAT_MON | (ADC1 IN11) | — | 120k/10k | not converted: ADC1 belongs to the injectors |

How each ADC is set:

- **ADC2:** the 12 channels in a loop, by DMA; 47.5 cycles of sampling each
  (1.1 µs at 42.5 MHz); 16× oversampling. PA6 is also converted on its own
  when TIM20 says, at the middle of the valve's on-time.
- **ADC3:** the 5 V monitor, the barometer and the internal reference;
  640.5 cycles, because the internal reference needs 4 µs of sampling.
- **ADC1:** only the two injector currents, 6.5 cycles (the INA181 drives the
  sampling capacitor hard), with two watchdogs that interrupt at the peak and
  hold limits.

**G. Communication and debug** (6 pins). Taken by their own blocks; the
firmware never sets them.

| Chip pin | Port | Net | Job | Goes to |
|---|---|---|---|---|
| 72 | PA11 | USB_DM | USB data − (the USB block, no AF number) | J302 USB-C |
| 73 | PA12 | USB_DP | USB data + | J302 USB-C |
| 76 | PA13 | JTAG_TMS | SWDIO: the debugger's data | J301 |
| 77 | PA14 | JTAG_TCK | SWCLK: the debugger's clock | J301 |
| 78 | PA15 | JTAG_TDI | JTAG only; not used by SWD | J301 |
| 90 | PB3 | SWO | trace output | J301 pin 6 |

**H. Crystal, reset and boot** (4 pins).

| Chip pin | Name | Connected to | What it does |
|---|---|---|---|
| 12 | PF0-OSC_IN | crystal Y301, 8 MHz | taken when `clock_init` starts the crystal oscillator |
| 13 | PF1-OSC_OUT | crystal Y301 | the same |
| 14 | PG10-NRST | the TPS3850's RESET; 100 nF to ground | low = the chip is held in reset |
| 95 | PB8-BOOT0 | 10k to ground | low at reset: the chip starts from its flash (our bootloader) |

**I. Power and ground** (14 pins).

| Chip pins | Name | Connected to | Why |
|---|---|---|---|
| 24, 49, 64, 75, 100 | VDD | 3V3_MCU, 100 nF at each pin | the digital supply |
| 23, 48, 63, 74, 99 | VSS | ground | |
| 37 | VDDA | 3V3_A: 3V3_MCU through a ferrite; 1 µF + 100 nF | the analog supply, kept quiet for the ADCs |
| 36 | VREF+ | 3V3_A; 1 µF + 100 nF | the ADCs' 3.3 V reference: 4095 means this voltage |
| 35 | VSSA | ground | the analog ground |
| 6 | VBAT | 3V3_MCU, 100 nF | the backup domain's supply; no backup battery is fitted |

**J. Not connected** (28 pins): PA4, PA5, PB4, PB9, PB10, PB13 to PB15,
PC13 to PC15, PD2, PD3, PD6, PD11 to PD13, PE7 to PE15, PF9, PF10. They stay
in the analog mode reset gives them, so a floating pin draws no current and
needs no resistor. PB4 comes out of reset as a debug pin with a pull-up (and
the dead-battery pull-down that `pins_safe` releases); PC14 and PC15 are the
32 kHz crystal pins, and no real-time clock is used. **Spare:** PA4, PA5,
PB13 to PB15, PD11 to PD13 and PE7 to PE15 can all be read by an ADC, which
leaves room for more sensors without a new chip.

**Wired but not used yet:** PA1 (second battery feed), PB0 (barometer), PB12
(battery monitor), PB2 and PD9 (pins 09 and 14, "no function yet"), PE0 and
PE6 (pins 24 and 20), PD15 (buzzer relay) and PC12 (watchdog fault). The MCU
design guide, section 3.3, says where each was found and what it means.

**Three checks guard the pins**, and all run in `./verify.sh`:

- `prototype/stm32_pins.py`: each signal's pin really has that function, by
  ST's own pin data;
- `firmware/stm32/build.py --check`: `board.h` agrees with `stm32_pins.py`
  and with ST's alternate-function numbers;
- `prototype/check_io.py`: the schematic around each pin matches what the
  firmware assumes (ratios, polarity, edges, which injector is which).

---

## 6. Making changes yourself: recipes

### 6.0 The rules for every change

1. **Know which layer** (section 2's table). Change only that.
2. **Change one thing at a time.**
3. **Run the checks** listed in the recipe, then `./verify.sh` (Git Bash, in
   the project folder). Only **ALL PASS** is a pass.
4. **Write it down** in `docs/decisions-log.md`: what changed, why, and the
   evidence (a measurement, a datasheet).
5. **Commit** only after ALL PASS. If unsure, keep the change uncommitted and
   ask.

The build itself is one command (Git Bash):

```bash
.venv/Scripts/python firmware/stm32/build.py --check   # build all images, check the pins
.venv/Scripts/python firmware/stm32/test_image.py      # check what it built
```

The images land in `firmware/stm32/build/`. The one that goes on the engine
is `app_model_signed.hex` (the Simulink-generated build).

### 6.1 Change a calibration number (core)

**Example:** the overspeed limit, 1650 rpm.

1. Find it: `grep -rn "OVERSPEED_RPM" firmware/core` → `safety.h`.
2. Change the number in the `#define`.
3. The Simulink model uses the same number, read by `ecu_params.m`.
   In MATLAB, from the `model` folder, rebuild that one model and then its
   C: `build_all({'ecu_safety'})`, then `gen_code({'ecu_safety'})` (which
   writes `firmware/gen/ecu_safety/`).
4. `./verify.sh --matlab`. The back-to-back test compares the hand-written C
   and the model's C; both now use the new number, so they still agree.

**Watch out:** never run `build_all()` with no argument: it rebuilds all 27
models.

### 6.2 Change what a switch input means (chip layer)

**Example:** if pin 43's switch turns out to be closed when the coolant is
**low** (today the code assumes closed = level OK).

1. In `firmware/stm32/app_main.c`, `read_inputs`, the line is
   `io.clt_low = (uint8_t)!pin_get(P_COOLANT_SW);`. Remove the `!`.
2. In `prototype/check_io.py`, the table `SWITCH_SENSE` says what each input
   means when it is 1: change `"clt_low": "open"` to `"closed"`. This is how
   the check knows the new meaning was intended.
3. `build.py --check`, `check_io.py`, then `./verify.sh`.

**Watch out:** this only changes the **meaning**. Changing the **electrical
type** (for example, a water-in-fuel sensor that pulls to ground instead of
giving 12 V) also needs a change on the board, such as a pull-up resistor.
Then it is a schematic change (SOP 2).

### 6.3 Change the metering valve PWM frequency (chip layer)

**Example:** if a scope on the old ECU's pin 88 shows about 180 Hz.

The frequency is `METER_PWM_HZ` in `board.h` (1000 today). But there is a
catch: **TIM20 is a 16-bit timer**, so ARR must stay at or below 65 535.
With today's prescaler (PSC 2, 56.67 MHz) the lowest frequency that fits is
56 666 667 ÷ 65 536 ≈ **865 Hz**. For 180 Hz the prescaler must change too.

1. `board.h`: `#define METER_PWM_HZ 180u`.
2. `app_main.c`, `meter_init`: change the prescaler and the matching divider
   **together**:

```c
TIM20->PSC = 16;                                   /* 170 MHz / 17 = 10 MHz */
meter_arr = SYSCLK_HZ / 17u / METER_PWM_HZ - 1u;   /* 10 MHz / 180 - 1 = 55 554 */
```

At 165 Hz ARR is 60 605, at 195 Hz 51 281: all fit.

3. The current sample at mid on-time follows by itself (`CCR1 = CCR4 / 2`).
4. **Also look again at:**
    - the circuit simulation of the valve driver
     (`sim/blocks/metering_unit_pwm.cir`), which compares 100 Hz, 1 kHz and
     10 kHz: 180 Hz is near its 100 Hz case, where the coil current ripples
     much more; read its notes;
    - the current loop's gains (`MU_KP`, `MU_KI` in `actuate.h`), tuned for a
     coil time constant of 3 ms;
    - the board model's CubeMX file (`model/mcu/ecu25kva_g474/ecu25kva_g474.ioc`:
     TIM20 PSC 2, ARR 56 665) if you use the bring-up program.
5. `build.py --check`, `test_image.py`, `./verify.sh`; then the bench: scope
   pin 88 and check the frequency.

### 6.4 Change the EGR PWM frequency

The same as 6.3, with `EGR_PWM_HZ` in `board.h` and TIM1 in `egr_init`
(also 16-bit, PSC 2: lowest about 865 Hz without a prescaler change).

### 6.5 Change the CAN bit rate

**Example:** the DSE set to 500 kbit/s (it must match the DSE exactly).

1. In `firmware/stm32/can.c`, the `NBTP` line for channel 1. Choose BRP,
   TSEG1, TSEG2 with section 4.5's formula. For 500 kbit/s: BRP 17, total
   20 tq: TSEG1 16, TSEG2 3 → 170 000 000 ÷ (17 × 20) = 500 000; sample
   point 17/20 = 85 %. Keep SJW at most TSEG2.
2. Update the comment at the top of `can.c`.
3. `build.py --check`, `./verify.sh`; on the bench, check that the DSE shows
   our values (engine speed, coolant).

### 6.6 Change the crank or cam edge

`board.h`: `CRANK_FALLING 1`, `CAM_FALLING 1` (1 = falling edge is a tooth).
Bring-up step 3 checks this on the scope. **First** check the sensor wiring:
if the crank sensor's two wires are swapped (pin 52 and 74), the edge flips.
Fix the wiring rather than the code if the harness is wrong. `check_io.py`
checks the setting against the circuit.

### 6.7 Change the injector currents

When the injector's part number and data are known: `board.h`,
`INJ_PEAK_A` (18), `INJ_HOLD_LO_A` (9), `INJ_HOLD_HI_A` (11), `INJ_OVER_A`
(26). Run `./verify.sh` (its "injector sequencing, coil model" step runs
`test_inj.c`). If the new coil is very different (not 200 µH, 0.5 Ω),
change the coil model in `test_inj.c` too, and re-run the injector circuit
simulation.

### 6.8 Change an analog input's scaling

If the board's divider changes (for example 10k / 16k becomes 10k / 20k):

1. Schematic first (SOP 2), then `board.h`: the matching `G_...` constant.
2. `check_io.py` compares the constant with the resistors in the schematic:
   it must pass.

### 6.9 Move a signal to another chip pin (big change)

Only before a board is made, or for a new board revision: the copper on an
existing board cannot move.

1. `prototype/stm32_pins.py`: change the signal's pin in `ASSIGN`.
   Run it: it refuses a pin that lacks the function (by ST's data).
2. `board.h`: the `P_...` macro (and the `AF` number if it is a peripheral
   pin). For an analog input, the channel number in `ADC2_CHANNELS`.
3. Regenerate the prototype schematic and board (SOP 2: `gen_prototype.py`,
   `gen_board.py`), then `test_prototype.py`.
4. `build.py --check`, `check_io.py`, `mcu_pin_table.py --check` (and paste
   the new table into the MCU design guide), then `./verify.sh --boards`.

### 6.10 Add a new input or output (biggest change)

It touches every layer: a pin (6.9), a reading in `read_inputs`, a new field
in `ecu_io` (and `ECU_ABI_VERSION` goes up, so the PC simulator knows), the
core's use of it, and the Simulink model if logic changes. Plan it, write it
in the decisions log first, and do it in small steps with `./verify.sh`
after each.

---

## 7. Putting it on a board (when the board exists)

You need an **ST-LINK V3** probe on connector **J301** and
**STM32CubeProgrammer** (free from ST; not installed yet).

1. **Bring-up first:** follow `prototype/docs/bring-up.md` step by step. It
   starts with no power, then a current-limited supply.
2. **First program:** `app_standalone.hex` (the hand-written build alone,
   no bootloader):

```bash
STM32_Programmer_CLI -c port=SWD -w firmware/stm32/build/app_standalone.hex -v -rst
```

Look for: the LED blinking at 1 Hz; the watchdog pin falling every 10 ms.

3. **Normal program:** the bootloader plus the model build:

```bash
STM32_Programmer_CLI -c port=SWD -w firmware/stm32/build/boot.hex -w firmware/stm32/build/app_model_signed.hex -v -rst
```

4. **Later updates without a probe,** over USB with the service tool
   (`firmware/stm32/README.md` gives the command).

**Useful values to read with the debugger** (STM32CubeIDE or CubeProgrammer,
"live expressions"):

| Variable | What it tells you |
|---|---|
| `tick_max_cycles` | the longest 1 ms tick in CPU cycles: should be under about 40 000 |
| `crank_overcap`, `cam_overcap` | edges that came before the last was read: noise or a bad signal |
| `flash_fails` | failed flash writes |
| `ecc_hits` | flash read errors caught |
| `io` | the whole core interface: every input and output live |

---

## 8. The separate board model

`model/mcu/mcu_g474.slx` is a different, small program: made with MathWorks'
STM32 blockset and STM32CubeMX, from the project's `.ioc` file. It sets up the
same clock, ADCs, TIM20 PWM and pin levels as the ECU firmware, and is meant
for bring-up tests. It is **not** the engine program. `test_mcu_g474.m`
checks it (37 checks, including generating it with CubeMX and compiling it).
`docs/mcu-model-guide.md` explains it.

![The board model, top level](../model/mcu/mcu_g474.png)

*`mcu_g474.slx`, top level: the blocks marked STM32 are the chip's peripherals, each set to a pin and a
module; in the middle is `logic`, the only part that is ours. It reads coolant with ADC1, where the
firmware uses ADC2: PC2 reaches both, and the board model gives each of its three readings an ADC of its
own (board model guide, item 5). The picture is the one `mdl_mcu_g474.m` draws.*

---

## 9. Common mistakes

| Mistake | What happens | Avoid it |
|---|---|---|
| Changing `METER_PWM_HZ` below about 865 Hz alone | ARR overflows 16 bits: the wrong frequency | change the prescaler too (6.3) |
| Removing a `!` in `read_inputs` without `SWITCH_SENSE` | `check_io.py` fails | change both (6.2) |
| Changing a pin in `board.h` only | `build.py --check` fails | change `stm32_pins.py` too, and the board |
| Making an output pin an output before writing it low | a power stage may switch on at start | `pins_safe()` writes low first: keep that order |
| Long work in an interrupt handler | the tick overruns; injections late | keep handlers short; check `tick_max_cycles` |
| A `double` in chip code | slow software maths | use `float` (single) |
| Flash in single-bank mode | nothing saved | option byte DBANK = 1 |
| Editing generated code in `firmware/gen` | overwritten at the next `gen_code` | change the model, then regenerate |

---

## 10. Words used in this guide

| Word | Meaning |
|---|---|
| Register | a memory address inside the chip that controls a peripheral |
| Peripheral | a hardware block on the chip with one job (timer, ADC, CAN) |
| GPIO | general-purpose input/output: a pin the program reads or sets |
| Alternate function (AF) | a pin handed to a peripheral instead of the program |
| Pad | the chip's pin itself, as opposed to the connector pin |
| Prescaler (PSC) | divides a timer's clock |
| ARR | the count where a timer wraps; sets the PWM frequency |
| CCR | a compare or capture value; sets the PWM duty, or holds an edge's time |
| PWM | a fast on-off signal whose on-fraction (duty) sets the average |
| ADC | turns a voltage into a number (0 to 4095 here) |
| DMA | copies data between peripherals and memory without the CPU |
| Oversampling | averaging several conversions into one |
| Interrupt, handler | a hardware event that runs a short function at once |
| Priority | which interrupt may break into which |
| SysTick | the Cortex-M's own timer: our 1 ms heartbeat |
| PLL | a circuit that multiplies a clock |
| Bootloader | a small program that starts first and can load the main program |
| Option bytes | settings stored in the chip, such as dual-bank flash |
| Watchdog | a circuit that resets the chip if the program stops kicking it |
| SWD, ST-LINK | the two-wire debug connection, and ST's probe for it |
| `ecu_io` | the one C struct between the chip layer and the engine logic |
