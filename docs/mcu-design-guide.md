# The ECU's Microcontroller Design: the STM32G474 Prototype, from Pin to Program

**For:** anyone learning how this ECU's microcontroller design works: what
a microcontroller is, why this one was chosen and how it is set up, what
every one of its 100 pins does, the circuits around it, the firmware
that runs on it, how it talks to the genset controller, and how to test
it on the bench. It starts simple and goes on to the details. Each
section explains the electrical side first, then the firmware.

**Which microcontroller.** The project has two:

| Board | Chip | State |
|---|---|---|
| Prototype (`prototype/`) | **STM32G474VET6**, LQFP-100 | Schematic, board, chip layer (`firmware/stm32/`) and the build that is flashed (`app_model`) all exist. Not yet assembled |
| Production (`hw/`) | NXP S32K148, LQFP-144 | Schematic exists. No chip layer: the port is listed as next work in `docs/status.md` |

This guide teaches the **STM32G474VET6**, because it is the only one
whose firmware exists. The eight circuit sheets around the MCU are the
same on both boards (`prototype/gen_prototype.py` imports them), so
section 4 applies to both.

**How to read the labels.** Every statement that matters carries one:

| Label | Meaning |
|---|---|
| **[V]** | **Verified:** read from the named file, or produced by a check run on 17 December 2026 |
| **[I]** | **Interpretation:** engineering reasoning from verified facts; not yet checked on hardware |
| **[R]** | **Recommendation:** what should be done; not done |
| **[M]** | **Missing:** the document or measurement that would settle it |

**Nothing here has been measured on a board.** The prototype has not
been built. Every expected reading below comes from a circuit simulation
(`sim/blocks/*.cir`, shown in the *Circuit Reference*), a value written on
the schematic, or a constant in the firmware, and each one names its
source.

**Checks run for this guide, 17 December 2026:**

| Check | Result |
|---|---|
| `prototype/stm32_pins.py`: every assigned function exists on its pin in ST's own pin data | "56 signals, pin map sound" |
| `prototype/check_io.py`: every scaling constant, polarity and active edge in the firmware against the schematic | "46/46 prototype I/O checks agree with the firmware" |
| `firmware/stm32/build.py --check`: all four images build; the pins, AF numbers and ADC channels in `board.h` against ST's data | all built; "31 pins, 9 AF numbers and the ADC channels agree with ST" |
| `prototype/mcu_pin_table.py --check`: section 3's 100-row table against ST's data, `stm32_pins.py` and `board.h` | the table matches |

**The files this guide is built from:**

| What | Where |
|---|---|
| Pin assignment, checked against ST's XML | `prototype/stm32_pins.py`, `prototype/lib/` |
| The MCU sheet: crystal, reset, decoupling, USB, LEDs | `prototype/gen_sheet_mcu_stm32.py` |
| Supervisor, gate kill, debug header | `hw/gen_sheet_mcu.py` (called unchanged by the prototype) |
| The other circuits | `hw/gen_sheet_*.py`; simulated in `sim/blocks/`, shown in the *Circuit Reference* |
| Chip layer | `firmware/stm32/`: `board.h`, `startup.c`, `clock.c`, `gpio.c`, `timebase.c`, `adc.c`, `inj_hw.c`, `inj_logic.c`, `can.c`, `usb.c`, `flash.c`, `app_main.c`, `boot_main.c`, `build.py` |
| Engine logic | `firmware/core/` (hand-written) and `firmware/gen/` (generated from the Simulink models) |
| The connector | `refs/bosch-pinout-md1cs162.md` (Bosch drawing 0 462 YU4 15D) |
| Bench procedure | `prototype/docs/bring-up.md` |

---

## 1. MCU fundamentals

A **microcontroller** (MCU) is a small computer on one chip: a processor,
its memory and a set of **peripherals**, which are circuits that do one
job in hardware, such as measuring a voltage, timing an edge or sending
a CAN frame. A desktop computer has these as separate chips; an MCU has
them all inside, which is why one chip can run an engine.

In this ECU the STM32G474:

- reads 17 analog voltages;
- time-stamps every crank tooth to the microsecond;
- switches the injector gates within microseconds of the right moment;
- talks on two CAN buses and USB;
- stores its fault memory in its own flash.

### 1.1 The parts of a microcontroller, and what each does here

| Part | What it is | In this ECU |
|---|---|---|
| **CPU** | Runs the program, one instruction at a time | Arm Cortex-M4 with a single-precision floating-point unit (FPU), at 170 MHz. Built with `-mcpu=cortex_m4+vfp4d16sp -mfloat-abi=hard` **[V]** `build.py` |
| **Flash memory** | Keeps the program and data with the power off | 512 KiB in two banks of 256 KiB, 2 KiB pages: bootloader 32 KiB, application 464 KiB, stored data 16 KiB **[V]** `board.h` |
| **RAM** | Working memory, lost at power-off | The build uses 96 KiB from 0x20000000 ("SRAM1 + SRAM2") **[V]** `build.py`. The chip also has 32 KiB of CCM SRAM, unused **[I]** from ST's datasheet DS12288 |
| **Registers** | Memory addresses that control a peripheral | The firmware writes them directly through ST's CMSIS headers, with no HAL library: e.g. `TIM20->ARR = meter_arr` **[V]** `app_main.c` |
| **Clock** | The beat everything runs to | 8 MHz crystal, multiplied to 170 MHz (section 2.3) |
| **Reset** | Puts the chip into a known starting state | The NRST pin, driven by the TPS3850 supervisor; the cause is read back at start (section 2.4) |
| **Interrupts, NVIC** | A hardware event pauses the program and runs a short function, the *handler* | 4 priority bits, 3 levels used (section 14.3) |
| **GPIO** | General-purpose digital pins: a 1 or a 0 in or out | 16 outputs and 9 inputs, set up by `pins_safe()` **[V]** `gpio.c` |
| **ADC** | Analog-to-digital converter: a voltage 0–3.3 V becomes a number 0–4095 | ADC1 (injector currents), ADC2 (12 channels), ADC3 (3 channels) **[V]** `adc.c`, `inj_hw.c` |
| **Timers** | Counters of clock pulses: they measure time, capture edges, make pulses | TIM2 crank and cam capture, TIM5 injection timing, TIM20 metering PWM, TIM1 EGR PWM, SysTick 1 ms, the DWT cycle counter **[V]** `timebase.c`, `app_main.c` |
| **PWM** | A timer output switched on for part of each period (the *duty*) | Metering valve and EGR bridge, 1 kHz **[V]** `board.h` |
| **DMA** | Copies data between a peripheral and RAM without the CPU | ADC2 and ADC3 results into RAM, continuously **[V]** `adc.c` |
| **CAN** | A two-wire bus for vehicles and machines | FDCAN1 (J1939 to the DSE4522) and FDCAN2 (service link) **[V]** `can.c` |
| **UART, SPI, I2C** | Other serial links | **None used.** Every sensor is analog or a switch; the service link is CAN or USB **[V]** no driver in `build.py`'s list |
| **USB** | Full-speed device link to a PC | A serial port (CDC) for the service tool **[V]** `usb.c` |
| **Watchdog** | Resets the chip if the program stops | The external TPS3850, kicked by a pin. The chip's own IWDG and WWDG are not started **[V]** `clock.c` only reads their reset flags |
| **Low-power modes** | Sleep states | **None used.** The chip always runs; there is no `WFI` in the code **[V]**. **[I]** Sensible: the board is powered only while the main relay is held |

### 1.2 How they work together

```
  8 MHz crystal --> clock --> 170 MHz to the CPU, timers, ADCs, CAN
                                  |
  sensors ---> ADC2/ADC3 --DMA--> RAM <---- CPU runs: read inputs,
  crank/cam -> TIM2 capture --interrupt--->        decide (engine logic),
  CAN bus ---> FDCAN --interrupt---------->        write outputs
                                  |
  TIM5 compare --interrupt--> injector gates (GPIO)
  TIM20, TIM1 PWM ----------> metering valve, EGR bridge
  GPIO ---------------------> relays, boost stop, watchdog kick, LED
```

The CPU never waits for a peripheral. The ADCs convert continuously,
the timers capture edges by themselves, and each peripheral raises an
interrupt when it has something. The program only reads results that are
already there.

---

## 2. MCU selection and configuration

### 2.1 The exact part

**STM32G474VET6** **[V]** `gen_sheet_mcu_stm32.py` (MPN field), `prototype/docs/spec.md` §3:

| Letters | Meaning |
|---|---|
| STM32G4 | ST's G4 family: Cortex-M4F, analog-rich, for motor and power control |
| 74 | The line with the high-resolution timer and five ADCs |
| V | 100 pins |
| E | 512 KiB flash |
| T | LQFP package (here 14 × 14 mm, 0.5 mm pitch) |
| 6 | Temperature range −40 to 85 °C **[V]** spec §3 |

**Why this part** **[V]** spec §1, §3; decisions log "STM32G474 cheaper and easier":

- The prototype needs the same functions as production, and the
  STM32G474 is cheaper and easier to buy and program than the S32K148.
- What the chip must provide (spec §3): 2 CAN, 2 input captures, 8
  injector and metering outputs, 3 EGR outputs, 18 analog channels, 5
  discrete inputs, 2 relay outputs, a watchdog kick and its fault line.
- The 64-pin STM32G474**R**ET6 was rejected: about 47 of its 52 I/O
  would be used, and the timer and CAN functions sit on fixed pins.

**The temperature grade is a finding.** The prototype's chip is rated
to 85 °C **[V]** spec §3. The production S32K148 was chosen at the
−40 to 125 °C grade for an engine-bay ECU **[V]** research memo 05.
**[I]** On a bench this does not matter; on the engine, a board near the
block can pass 85 °C. **[R]** For engine runs, keep the prototype off the
engine in a cool place, or fit the 125 °C grade of the same part.
**[M]** ST's ordering table in DS12288, to confirm the 125 °C grade
(suffix 3) and that its pinout is identical.

### 2.2 What the firmware needs from it

| Need | Why | Peripheral used **[V]** |
|---|---|---|
| A 32-bit µs timer with input capture | Crank teeth 666 µs apart at 1500 rpm must be timed to 1 µs; a 16-bit counter wraps every 65 ms | TIM2 (32-bit), 1 MHz |
| A second 32-bit timer with compare | Injection start and end at an exact µs, with no software delay | TIM5 (32-bit), 1 MHz, started with TIM2 |
| Many ADC channels, converted without the CPU | 12 sensor and monitor channels every few hundred µs | ADC2 scan + DMA |
| A fast ADC with a hardware threshold | The injector current must be caught at 18 A within a microsecond | ADC1 analog watchdogs |
| Two CAN controllers | J1939 at 250 kbit/s and the service link at 1 Mbit/s | FDCAN1, FDCAN2 |
| Flash in two banks | Faults are saved while the program keeps running | Dual-bank flash, bank 2 for data |
| A single-precision FPU | The generated code is all `single` | Cortex-M4F |

### 2.3 Clock configuration

**Electrical side.** An 8 MHz crystal Y301 sits between PF0-OSC_IN
(pin 12) and PF1-OSC_OUT (pin 13), with a 12 pF capacitor from each pin
to ground **[V]** `gen_sheet_mcu_stm32.py`. The crystal is specified
3225 size, load capacitance CL 10 pF, ±20 ppm, ESR ≤ 80 Ω.

**Why 12 pF.** A crystal oscillates at its marked frequency only when it
sees its load capacitance. The two capacitors are in series as the
crystal sees them, plus stray capacitance of the pins and tracks:

```math
C_L = \frac{C}{2} + C_{stray} \quad\Rightarrow\quad C = 2\,(C_L - C_{stray}) = 2\,(10 - 4) = 12\ \mathrm{pF}
```

The 4 pF stray is the sheet's assumption **[V]** the part's "Source" field.

**Why a crystal at all.** Every node on a CAN bus must agree on the bit
time, so the clock must be accurate; the crystal's ±20 ppm is far tighter
than the internal RC oscillator **[V]** spec §3 ("CAN needs the accuracy").

**Firmware side** **[V]** `clock.c`:

```
 HSE 8 MHz --/M=2--> 4 MHz --xN=85--> 340 MHz (PLL VCO) --/R=2--> 170 MHz SYSCLK
                                                                   |
            AHB /1 = 170 MHz (CPU, DMA)    APB1 /1, APB2 /1 = 170 MHz
            ADC clock = HCLK/4 = 42.5 MHz (synchronous)
            FDCAN kernel clock = PCLK1 = 170 MHz
            TIM2, TIM5: prescaler 169 -> 1 MHz (1 us per count)
 HSI48 (internal) trimmed by CRS from the USB start-of-frame -> USB 48 MHz
```

- Voltage scaling Range 1 *boost* mode, set before the clock rises above
  150 MHz, and 4 flash wait states; prefetch and caches on.
- The AHB clock is halved across the switch to the PLL and restored
  after 1 µs, as RM0440 §6.1.5 and ST's HAL do it **[V]** `clock.c` header.
- **If the crystal fails** to start within about 100 ms, the clock is
  built from the internal 16 MHz HSI (divided by 4, then the same ×85/2),
  still 170 MHz. The status LED then blinks at 2 Hz instead of 1 Hz, so
  the fault shows **[V]** `clock.c`, `app_main.c`, bring-up step 2.
  **[I]** CAN still works on HSI, but with a less accurate bit time.

### 2.4 Reset

**Electrical side** **[V]** `gen_sheet_mcu_stm32.py`, `hw/gen_sheet_mcu.py`:

- NRST (pin 14) is driven by the TPS3850G33's open-drain RESET, with a
  pull-up and a **100 nF** capacitor to ground (filtering).
- The TPS3850 holds the chip in reset while 3V3_MCU is outside its window
  (the bring-up gives 3.143–3.459 V), and pulls RESET when the watchdog is
  not kicked in time (through D302 from WDO; section 4.4).

**Firmware side** **[V]** `clock.c` `reset_cause()`: at start the reset flags in
`RCC->CSR` give `io.reset_cause`: 0 power-on (brown-out flag), 1 watchdog or
pin (the TPS3850 resets the chip through NRST, so it shows as a pin reset),
2 anything else. The core counts watchdog resets in the stored record
(`wdg_resets`).

### 2.5 Boot

- **BOOT0** (PB8-BOOT0, pin 95) has 10 kΩ to ground: the chip starts from
  its main flash at 0x08000000 **[V]** `gen_sheet_mcu_stm32.py`.
- **[M]** The option bytes (`nBOOT0`, `nSWBOOT0`, `DBANK`) are left at the
  factory values; no file in the project sets or records them. Read them
  once with STM32CubeProgrammer at bring-up. The firmware checks `DBANK`
  itself: in single-bank mode it saves nothing (`flash_dual_bank()`, `main`).

The flash map **[V]** `board.h`:

```
0x08000000  bootloader (32 KiB)         boot_main.c, firmware/boot/boot.c
0x08007FE0  BOOT_INFO (version)
0x08008000  application header (64 B)   written by the service tool
0x08008200  application vectors + code  app_model: ends at 0x08015264 (17 Dec)
   ...      (must stay below 0x08040000, bank 1)
0x0807C000  stored data, slot A (4 KiB)   bank 2
0x0807D000  stored data, slot B (4 KiB)
0x0807F000  end-of-line record, copy A (2 KiB)
0x0807F800  end-of-line record, copy B (2 KiB)
0x20000000  SHARED_RAM: the "stay in the bootloader" flag between the two programs
```

The application uses **52.6 KiB** (53 860 bytes, 0x08015264 − 0x08008000) of its 464 KiB
and 48.6 KiB of RAM **[V]** `build.py`, 17 December. Code is kept in bank 1
so that a write to bank 2 never stalls it **[V]** `build.py`.

### 2.6 Power and decoupling

**Electrical side** **[V]** `gen_sheet_mcu_stm32.py`, *Circuit Reference* "3V3_MCU decoupling":

```
 5V_MAIN --[TLV76733 LDO]--> 3V3_MCU --+--> VDD pins 24, 49, 64, 75, 100 and VBAT (6)
                                       |     6 x 100 nF 0402 (one per pin)
                                       |     4.7 uF 0805
                                       |     150 uF polymer + 22 mOhm in series (C313, R306)
                                       |
                                       +--[ferrite 600 R at 100 MHz]--> 3V3_A
                                              VDDA (37):  1 uF + 100 nF
                                              VREF+ (36): 1 uF + 100 nF
```

- **100 nF at each pin** removes the fast current spikes of the core and
  the pins switching. A capacitor works only for the loop it closes, so
  each sits at its own pin.
- **150 µF with a 22 mΩ resistor** is there because of a resonance, not
  for charge. The LDO's output looks inductive; with a small, low-loss
  bulk capacitor it rang at 3.4 Ω near 48 kHz. A larger, deliberately
  lossy bulk part damps it: the simulated peak impedance is 60 mΩ at
  2.63 MHz, under the 100 mΩ target **[V]** `mcu_pdn.cir` (13/13 checks).
  **[I]** That block was simulated for the S32K148; the prototype keeps the
  same network and the same regulator, so the result should carry over.
- **The ferrite and its capacitors** keep digital noise off the ADC's
  reference: every ADC count is a fraction of VREF+ (section 6.1).
- VBAT (the backup domain) is tied to 3V3_MCU: there is no backup
  battery and no real-time clock in use.

### 2.7 How the pins were chosen

**[V]** `prototype/stm32_pins.py`:

1. **Fixed pins first:** USB (PA11/PA12), the crystal (PF0/PF1), SWD
   (PA13/PA14) and SWO (PB3) can only go where ST put them.
2. **Timers next:** crank and cam on two channels of the same 32-bit
   timer (TIM2), so both edges are stamped on one clock. The injector
   gates and the metering valve on the advanced timers TIM8/TIM20, the
   EGR on TIM1.
3. **Analog:** 17 signals, each on its own ADC input, checked against
   ST's list of which ADC can read which pin.
4. **No gate on a pin that comes out of reset pulled.** PA13, PA14,
   PA15, PB3, PB4 and PB8-BOOT0 have a pull-up or pull-down (or are a
   boot strap) during reset. A gate driver on one of them would see a
   level, not a floating input, before the firmware runs. The check
   refuses it.
5. **Routing:** the discrete inputs were moved to PD8–PD10, which face
   their input stages, after the router could not reach PE8 (comment in
   `stm32_pins.py`, 9 November).

**[V]** spec §3: "Every gate output must float at reset. STM32 pins come
out of reset in analog mode, so the production gate-kill reasoning
holds."

### 2.8 Peripheral configuration at a glance

| Peripheral | Setting | File **[V]** |
|---|---|---|
| SysTick | 1 ms, priority 2 | `clock.c`, `app_main.c` |
| DWT CYCCNT | cycle counter: `delay_us`, `tick_max_cycles` | `clock.c` |
| TIM2 | 32-bit, 1 MHz; CH2 (PD4) and CH3 (PD7) input capture, falling edge, filter of 8 samples; interrupt priority 2 | `timebase.c` |
| TIM5 | 32-bit, 1 MHz, started with TIM2; CH1 compare for injection; priority 0 | `timebase.c`, `inj_hw.c` |
| TIM20 | prescaler 2 (56.67 MHz), ARR 56 665 (1 kHz); CH4 PWM mode 1 on PE1; CH1 compare at half the on-time drives TRGO | `app_main.c` |
| TIM1 | as TIM20; CH1 (PA8) and CH2 (PA9) PWM | `app_main.c` |
| ADC1 | one channel (bank A or B shunt), continuous; analog watchdog 1 (the next threshold) and 2 (over-current); 6.5-cycle sample | `inj_hw.c` |
| ADC2 | 12-channel scan, continuous, DMA1 channel 1 circular, 16× oversampling with a 4-bit shift, 47.5-cycle sample; one injected channel (IN3, the valve current) triggered by TIM20 | `adc.c` |
| ADC3 | 3-channel scan (5 V monitor, barometer, VREFINT), DMA1 channel 2, 16×, 640.5-cycle sample | `adc.c` |
| FDCAN1 / FDCAN2 | classic CAN; 250 / 1000 kbit/s; all frames to RX FIFO 0; priority 2 | `can.c` |
| USB | full-speed device, CDC, HSI48 with CRS; priority 3 | `usb.c` |
| Flash | dual bank; bank 2 written page by page from the main loop | `flash.c`, `app_main.c` |

---

## 3. Pin-by-pin

### 3.1 The whole package

The table has all 100 pins of the LQFP-100, in package order. It is
generated, not typed: `prototype/mcu_pin_table.py` takes the pin numbers
and names from ST's pin data, the function from `stm32_pins.py`, the AF
number from ST's GPIO data, the ADC channel from `board.h`'s lists, and
the firmware use from the chip layer; `--check` fails if this copy
differs **[V]** 17 December.

How to read the columns:

- **Function (AF):** what the pin is set to. `AF6` is the *alternate
  function* number, which connects a pin to a peripheral inside the
  chip. For an analog pin it is the ADC and channel the firmware actually
  converts (PC2 can be read by ADC1 or ADC2; the firmware uses ADC2 IN8).
  "GPIO (TIM8_CH1 not used)" means the pin sits on a timer channel but the
  firmware drives it as a plain output.
- **Net:** the schematic's name for the wire.
- **Firmware:** the `board.h` name and what the chip layer does with it.

<!-- pin table: prototype/mcu_pin_table.py -->
| Pin | Name | Function (AF) | Net | Dir | Firmware |
| ---: | --- | --- | --- | --- | --- |
| 1 | PE2 | GPIO (TIM20_CH1 not used) | INJ_HS_B | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 2 | PE3 | GPIO (TIM20_CH2 not used) | INJ_HS_A_BAT | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 3 | PE4 | GPIO | SW_COOLANT | in | `io.clt_low` = not pad |
| 4 | PE5 | GPIO | SW_DROOP | in | `io.droop_sw` = pad |
| 5 | PE6 | GPIO | IN_AUDIO_ABORT | in | set as input, not read |
| 6 | VBAT | power | 3V3_MCU | supply | no backup battery; 100 nF |
| 7 | PC13 | unused | not connected | - | left as reset leaves it |
| 8 | PC14-OSC32_IN | unused | not connected | - | left as reset leaves it |
| 9 | PC15-OSC32_OUT | unused | not connected | - | left as reset leaves it |
| 10 | PF9 | unused | not connected | - | left as reset leaves it |
| 11 | PF10 | unused | not connected | - | left as reset leaves it |
| 12 | PF0-OSC_IN | RCC_OSC_IN | OSC_IN | in | 8 MHz crystal Y301 (`clock.c`) |
| 13 | PF1-OSC_OUT | RCC_OSC_OUT | OSC_OUT | out | 8 MHz crystal Y301 (`clock.c`) |
| 14 | PG10-NRST | reset | ~RESET | in | TPS3850 RESET; 100 nF to GND |
| 15 | PC0 | ADC2 IN6 | BOOST_P | analog in | `AN_BOOST` -> `io.v_boost` = V / 0.5 |
| 16 | PC1 | ADC2 IN7 | BOOST_T | analog in | `AN_BOOST_T` -> `io.v_bts` = V / `G_RATIO` |
| 17 | PC2 | ADC2 IN8 | COOLANT_T | analog in | `AN_CLT` -> `io.v_clt` = V / `G_RATIO` |
| 18 | PC3 | ADC2 IN9 | EGR_POS | analog in | `AN_EGR_POS` -> `io.v_egr` = V / `G_RATIO` |
| 19 | PF2 | GPIO (TIM20_CH3 not used) | INJ_HS_B_BAT | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 20 | PA0 | ADC2 IN1 | V_BAT_1R_SNS | analog in | `AN_VBAT` -> `io.v_bat` = V / `G_VBAT` (10/130) |
| 21 | PA1 | ADC2 IN2 | V_BAT_2R_SNS | analog in | `AN_VBAT2`: sampled, not used (decisions log 55) |
| 22 | PA2 | ADC1 IN3 | ISNS_INJ_A | analog in | `inj_hw.c`: continuous, watchdogs AWD1/AWD2, bank A |
| 23 | VSS | ground | GND | supply |  |
| 24 | VDD | power | 3V3_MCU | supply | 100 nF at each pin |
| 25 | PA3 | ADC1 IN4 | ISNS_INJ_B | analog in | `inj_hw.c`: continuous, watchdogs AWD1/AWD2, bank B |
| 26 | PA4 | unused | not connected | - | left as reset leaves it |
| 27 | PA5 | unused | not connected | - | left as reset leaves it |
| 28 | PA6 | ADC2 IN3 | ISNS_MU | analog in | injected, TIM20 TRGO mid on-time -> `io.i_mu` (1 A/V) |
| 29 | PA7 | ADC2 IN4 | ISNS_EGR | analog in | `AN_I_EGR` -> `io.i_egr` (2.5 A/V) |
| 30 | PC4 | ADC2 IN5 | OIL_P | analog in | `AN_OIL` -> `io.v_oil` = V / 0.5 |
| 31 | PC5 | ADC2 IN11 | RAIL_P | analog in | `AN_RAIL` -> `io.v_rail` = V / `G_RATIO` |
| 32 | PB0 | ADC3 IN12 | BARO | analog in | `AN_BARO`: sampled, not used |
| 33 | PB1 | ADC3 IN1 | SENSOR_5V_MON | analog in | `AN_5V` -> `io.v_5v` = V / 0.6 |
| 34 | PB2 | ADC2 IN12 | SYNC | analog in | `AN_SYNC` -> `io.v_sync` = V / `G_SYNC`: no function yet |
| 35 | VSSA | analog ground | GND | supply |  |
| 36 | VREF+ | ADC reference | 3V3_A | supply | 1 uF + 100 nF |
| 37 | VDDA | analog power | 3V3_A | supply | ferrite from 3V3_MCU; 1 uF + 100 nF |
| 38 | PE7 | unused | not connected | - | left as reset leaves it |
| 39 | PE8 | unused | not connected | - | left as reset leaves it |
| 40 | PE9 | unused | not connected | - | left as reset leaves it |
| 41 | PE10 | unused | not connected | - | left as reset leaves it |
| 42 | PE11 | unused | not connected | - | left as reset leaves it |
| 43 | PE12 | unused | not connected | - | left as reset leaves it |
| 44 | PE13 | unused | not connected | - | left as reset leaves it |
| 45 | PE14 | unused | not connected | - | left as reset leaves it |
| 46 | PE15 | unused | not connected | - | left as reset leaves it |
| 47 | PB10 | unused | not connected | - | left as reset leaves it |
| 48 | VSS | ground | GND | supply |  |
| 49 | VDD | power | 3V3_MCU | supply | 100 nF at each pin |
| 50 | PB11 | ADC2 IN14 | BOOST_MON | analog in | `AN_BOOST_MON` -> `io.v_boost_rail` |
| 51 | PB12 | ADC1 IN11 (not converted) | VBAT_MON | analog in | not sampled (decisions log 55) |
| 52 | PB13 | unused | not connected | - | left as reset leaves it |
| 53 | PB14 | unused | not connected | - | left as reset leaves it |
| 54 | PB15 | unused | not connected | - | left as reset leaves it |
| 55 | PD8 | GPIO | IN_WIF | in | `io.wif` = not pad |
| 56 | PD9 | GPIO | SW_DIAG | in | `io.diag_sw` = pad: no function yet |
| 57 | PD10 | GPIO | SW_STOP | in | `io.stop_sw` = pad |
| 58 | PD11 | unused | not connected | - | left as reset leaves it |
| 59 | PD12 | unused | not connected | - | left as reset leaves it |
| 60 | PD13 | unused | not connected | - | left as reset leaves it |
| 61 | PD14 | GPIO | BOOST_DIS | out | <- `io.boost_dis` (high = boost stopped) |
| 62 | PD15 | GPIO | RLY_BUZZER | out | held low: nothing drives it |
| 63 | VSS | ground | GND | supply |  |
| 64 | VDD | power | 3V3_MCU | supply | 100 nF at each pin |
| 65 | PC6 | GPIO (TIM8_CH1 not used) | INJ_LS_1 | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 66 | PC7 | GPIO (TIM8_CH2 not used) | INJ_LS_2 | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 67 | PC8 | GPIO (TIM8_CH3 not used) | INJ_LS_3 | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 68 | PC9 | GPIO (TIM8_CH4 not used) | INJ_HS_A | out | gate: `inj_hw.c` `write_gates`, priority 0 |
| 69 | PA8 | TIM1_CH1 (AF6) | EGR_IN1 | out | PWM 1 kHz while `io.egr_duty` > 0 |
| 70 | PA9 | TIM1_CH2 (AF6) | EGR_IN2 | out | PWM 1 kHz while `io.egr_duty` < 0 |
| 71 | PA10 | GPIO (TIM1_CH3 not used) | EGR_EN | out | high only while the bridge drives |
| 72 | PA11 | USB_DM | USB_DM | in/out | full-speed device, CDC (`usb.c`, TinyUSB) |
| 73 | PA12 | USB_DP | USB_DP | in/out | full-speed device, CDC (`usb.c`, TinyUSB) |
| 74 | VSS | ground | GND | supply |  |
| 75 | VDD | power | 3V3_MCU | supply | 100 nF at each pin |
| 76 | PA13 | SYS_JTMS-SWDIO | JTAG_TMS | in/out | SWD; firmware leaves it alone |
| 77 | PA14 | SYS_JTCK-SWCLK | JTAG_TCK | in | SWD; firmware leaves it alone |
| 78 | PA15 | SYS_JTDI | JTAG_TDI | in | on the debug header; not used by SWD |
| 79 | PC10 | GPIO | IN_IGNITION | in | `io.ignition` = not pad |
| 80 | PC11 | GPIO | WDT_KICK | out | <- `io.wdg`, toggled every 5 ms |
| 81 | PC12 | GPIO | WDT_FAULT | in | set as input, not read |
| 82 | PD0 | FDCAN1_RX (AF9) | CAN1_RX | in | J1939, 250 kbit/s, 29-bit (`can.c`) |
| 83 | PD1 | FDCAN1_TX (AF9) | CAN1_TX | out | J1939, 250 kbit/s, 29-bit (`can.c`) |
| 84 | PD2 | unused | not connected | - | left as reset leaves it |
| 85 | PD3 | unused | not connected | - | left as reset leaves it |
| 86 | PD4 | TIM2_CH2 (AF2) | CRANK_EDGE | in | capture, falling edge -> `ecu_crank_edge` |
| 87 | PD5 | GPIO | RLY_MAIN | out | <- `io.main_relay` |
| 88 | PD6 | unused | not connected | - | left as reset leaves it |
| 89 | PD7 | TIM2_CH3 (AF2) | CAM_EDGE | in | capture, falling edge -> `ecu_cam_edge` |
| 90 | PB3 | SYS_JTDO-SWO | SWO | out | trace out to J301 pin 6 |
| 91 | PB4 | unused | not connected | - | pulled up at reset (NJTRST); its dead-battery pull-down released by `pins_safe` |
| 92 | PB5 | FDCAN2_RX (AF9) | CAN2_RX | in | service link, 1 Mbit/s, 11-bit (`can.c`) |
| 93 | PB6 | FDCAN2_TX (AF9) | CAN2_TX | out | service link, 1 Mbit/s, 11-bit (`can.c`) |
| 94 | PB7 | GPIO | LED_STATUS | out | 1 Hz stopped, 5 Hz turning, 2 Hz on HSI, on in SHUTDOWN |
| 95 | PB8-BOOT0 | boot strap | BOOT0 | in | 10 k to GND: boot from flash |
| 96 | PB9 | unused | not connected | - | left as reset leaves it |
| 97 | PE0 | GPIO | IN_OVERRIDE_SS | in | set as input, not read |
| 98 | PE1 | TIM20_CH4 (AF6) | MU_PWM | out | PWM 1 kHz, CCR4 <- `io.meter_duty` |
| 99 | VSS | ground | GND | supply |  |
| 100 | VDD | power | 3V3_MCU | supply | 100 nF at each pin |
<!-- end of pin table -->

**Counts.** 56 signals, 14 supply and ground pins, NRST, BOOT0, and 28
pins not connected **[V]** the table.

### 3.2 The pins by group: hardware and electrical characteristics

"Pad" means the MCU pin itself. The STM32's pins work from 0 to 3.3 V.

| Group | Pins | Connected to | At the pad | Purpose |
|---|---|---|---|---|
| Divided sensor inputs | PC5 rail, PC3 EGR position, PC2 coolant, PC1 charge-air temperature | Divider 10k/16k (rail) or 100k/160k (the NTCs, the EGR pot); then 22 nF, a BAV199 clamp to 3V3_MCU and 1 kΩ to the pad | 0.31 V at 0.5 V in, 2.77 V at 4.5 V, 3.08 V at 5.0 V. A 40 V harness short puts 0.4 mA into the pad (limit ±3 mA) | Engine sensors |
| Differential sensor inputs | PC0 boost pressure, PC4 oil pressure | INA592 difference amplifier, gain ½, against the sensor's return pin; then the same tail | 0.25–2.25 V for 0.5–4.5 V | Engine sensors |
| Monitors | PB1 sensor 5 V, PA0 / PA1 battery feeds 04 / 06, PB12 VBAT_MON, PB11 boost rail, PB2 GCU sync, PB0 barometer | Dividers: 10k/15k; 120k/10k; 120k/10k; 2 × 499k / 24.9k; 22k/10k; MPXHZ6115A behind 10k/16k | 3.00 V at 5 V; 1.04 V at 13.5 V; 2.43 V at 100 V; 3.13 V at 10 V; 2.51 V at 101.3 kPa | Supplies and the board's own health |
| Current senses | PA2 / PA3 injector banks, PA6 metering valve, PA7 EGR | Shunt + INA181A1 (gain 20): 5 mΩ, 50 mΩ, 20 mΩ | 0.1 V/A (33 A full scale), 1 V/A (3.3 A), 0.4 V/A (8.25 A) | Current control and fault detection |
| Speed inputs | PD4 crank, PD7 cam | TLV3201 comparator (push-pull, 3.3 V); Hall output through 10k/16k + 22 nF | 0 / 3.3 V; cam high 3.08 V | Engine speed and position |
| Switch inputs | PC10, PD8, PD9, PD10, PE0, PE4, PE5, PE6 | PMBT3904 NPN buffer with a pull-up to 3.3 V, 4.7 µF debounce | 0.02–3.3 V for −24 to +40 V at the harness | Operator and panel commands |
| Gate outputs | PC6–PC9, PE2, PE3, PF2 | The injector stage's gate drivers (AUIRS2181 on the high sides) | 0 / 3.3 V push-pull | Injector switches |
| PWM outputs | PE1 metering valve, PA8 / PA9 EGR, PA10 EGR enable | Low-side driver to Q501; AUIRS2184 half-bridge drivers | 0 / 3.3 V, 1 kHz | Actuators |
| Control outputs | PD5 main relay, PD15 buzzer relay, PD14 boost stop | SN74AHCT1G125-Q1 buffers on 5V_MAIN to the relay FETs; 100 Ω + BAT54Q into the boost controller's DIS/EN | PD14 sources about 4.5 mA when high | Relays, boost cut-off |
| Supervisor | PC11 kick, PC12 fault, NRST | TPS3850G33 WDI, WDO (10 k pull-up), RESET | — | Watchdog |
| CAN | PD0 / PD1, PB5 / PB6 | TCAN1042HGV-Q1, logic side on VIO = 3.3 V | 0 / 3.3 V | J1939 and service link |

Sources **[V]**: `hw/gen_sheet_sensors_analog.py` (`adc_tail`, `baro`,
`sgnd_tie`), `prototype/check_io.py` (all the dividers and gains, 46/46),
the *Circuit Reference* blocks `sensor_ratiometric`, `discrete_input`,
`vr_conditioner`, `cam_frontend`, `boost_ovp`, `relay_driver`, and
`hw/gen_sheet_can.py`.

**[M]** The *Circuit Reference* checks the input thresholds against the
S32K148's (logic high at 2.31 V). The STM32G474's input thresholds and
pin currents from ST's datasheet DS12288 should be checked against the
same numbers; no file in the project does it yet.

### 3.3 Pins that are wired but not used by the firmware

These are findings, each recorded where it was found:

| Pin | Signal | What happens | Where it is recorded |
|---|---|---|---|
| PA1 | V_BAT_2R_SNS (pin 06 feed) | Converted, never used. A dead pin-06 feed shows as an EGR open load, not as a supply fault | decisions log §55 **[V]** |
| PB12 | VBAT_MON | Not converted: ADC1 belongs to the injector shunts | decisions log §55 **[V]** |
| PB0 | BARO | Converted, never used; no pressure conversion exists in the firmware | this guide **[V]** `app_main.c` |
| PB2, PD9 | Pin 09 sync, pin 14 diagnosis request | Read into `io.v_sync`, `io.diag_sw`; "no function yet" | `ecu.h`; the owner, status line "functions configured later" **[V]** |
| PE6, PE0 | Pins 20, 24 (audio abort, override) | Set as inputs, never read | as above **[V]** |
| PD15 | Buzzer relay, pin 69 | Held low from reset; nothing ever drives it | this guide **[V]** `gpio.c`, `app_main.c` |
| PC12 | WDT_FAULT | Set as input, never read, so a watchdog reset cannot be told from another NRST reset | bring-up step 5 **[V]** |

**[M]** What the buzzer is for and when it should sound: KOEL's or
Bosch's functional description. Nothing in the project says.

### 3.4 Unused pins

The 28 unconnected pins are left as reset leaves them. On the STM32G4 a
pin comes out of reset in **analog mode**: its digital input is switched
off, so a floating pin draws no current and needs no resistor **[V]**
spec §3; **[I]** ST's RM0440, GPIO chapter. Two are not plain:

- **PB4** comes out of reset pulled up (it is JTAG's NJTRST) and carries a
  USB-C "dead battery" pull-down. `pins_safe()` releases those pull-downs,
  because PB6 (CAN2 TX) has one too **[V]** `gpio.c`.
- **PC14/PC15** are the 32 kHz crystal pins: no real-time clock is used.

**Spare capacity** **[V]** ST's data via `stm32_pins.py`: PA4 (ADC2 IN17), PA5
(ADC2 IN13), PB13–PB15, PD11–PD13 and PE7–PE15 can all be read by an ADC.
**[I]** Room for the sensors this ECU does not have (section 6.10),
without a new chip.

---

## 4. Hardware circuit analysis

Each circuit is explained the same way: **why** it exists, **how** it
works and where the current flows, **why these values**, what happens
**if it fails**, and **how to test** it. Values are from the generator
scripts and the *Circuit Reference*, whose 28 simulated blocks all pass
**[V]** the *Circuit Reference* header. The bench steps are
`prototype/docs/bring-up.md`.

### 4.1 Battery input and protection (pin 04)

**Why.** A genset's 12 V supply has load dumps (40 V for 400 ms), fast
spikes (+112 V, ISO 7637-2 pulse 2a), negative spikes (−150 V, pulse 1)
and the chance of a reversed battery. Everything downstream must survive
them.

**How, and the current path.** Battery + → main relay contact → pin 04
→ EMI filter (two LC stages) → fuse F101 → TVS to ground → reverse-
battery P-FET → **VBAT_PROT**, the protected rail. Return: through the
board's ground to pins 01/02 and battery −.

```
 pin 04 --[LC]--[LC]--[F101 5 A]--+--[P-FET]--+-- VBAT_PROT --> buck, dividers
                                  |           |
                              [SMCJ43CA]   [negative clamp: TLV3201 +
                                  |         UCC27517A switch an N-FET
 pins 01/02 (GND) ----------------+         when VIN goes below -0.1 V]
```

**Values, and why** **[V]** *Circuit Reference* "Power chain":

- **SMCJ43CA TVS:** its 43 V standoff lets a 40 V load dump pass without
  conducting (a 33 V part would have to absorb ~46 J and fail); it clamps
  pulse 2a at 73.3 V.
- So **every part on VBAT_PROT must be rated above 73.3 V**: the buck is
  100 V, the FETs 100–150 V. Integrated H-bridges (40–45 V) were excluded
  for this reason.
- **F101 0437005.WRA, 5 A:** 3.16 A continuous at 105 °C; pulse 2a uses
  2.5 % of its melting I²t.
- **Reverse FET SQM120P10 (−100 V):** gate held to ground through 47 kΩ
  with a 12 V zener gate–source. Right way round, the gate is below the
  source and the FET is on (24 mV drop at 3 A, against 465 mV for a
  Schottky). Reversed, the gate is above the source: the FET blocks −14 V
  with 0.014 mV leakage.
- **Negative clamp:** the buck's VIN must not go below −0.3 V. A
  comparator (TLV3201) switches an N-FET (through a UCC27517A driver) at
  −100 mV; worst VIN on pulse 1 is −0.18 V.
- **EMI filter:** 40.6 dB at 150 kHz (the start of the CISPR 25 band),
  50.7 dB at 400 kHz (the buck's frequency).

**If it fails.** A shorted TVS blows F101: the ECU goes dark, the engine
stops (fail-safe). An open TVS leaves the rail unclamped: the next spike
can kill the buck. A FET that does not turn on runs the board through its
body diode: it works, with ~0.7 V lost and heat **[I]**.

**How to test.** Bring-up step 1: TP1 (VBAT_PROT) > 1 kΩ to ground,
unpowered. Step 2: 13.5 V on pin 04 at a 1 A limit, TP1 ≈ 13.5 V less a
FET drop. Reversed polarity and transients need a pulse generator: not in
the bring-up **[M]** (ISO 7637-2 test at a lab).

### 4.2 The power feeds: pins 04 and 06

**Why.** Bosch's wiring has no permanent battery feed: the main relay's
contact feeds pins 04 (electronics and injectors) and 06 (EGR bridge),
each behind its own 10 A loom fuse **[V]** `refs/bosch-pinout-md1cs162.md`.
Two feeds are kept separate because two fuses in parallel never share.

**How.** Each feed has its own TVS, reverse P-FET (SQM120P10) and
filter: 2 × 2.2 µF, 10 µH (XAL1510-103), 2 × 82 µF and two 0.68 Ω +
82 µF dampers → VBAT_INJ and VBAT_EGR **[V]** "Power path", "Feed filters".

**Values.** EGR stall 6.4 A: FET drop 0.13 V, junction 139 °C on a
105 °C board (limit 175 °C). The dampers are resistors because the boost
converter and the hold loop draw constant power and so look like a
negative resistance (about 0.94 Ω at 9 V); the filter's output impedance
peaks at 0.64 Ω, below it. **The filter's margin holds only with the
PWM at or below 25 kHz** **[V]**: a firmware requirement; the firmware uses
1 kHz **[V]** `board.h`.

**Test.** Bring-up step 2 (TP2 VBAT_INJ) and step 4 (TP3 VBAT_EGR,
13.5 V).

### 4.3 Rails: 5 V, 3.3 V and the sensor supplies

**Why.** The MCU needs 3.3 V within ±5 %; the sensors need a 5 V supply
that a shorted sensor wire cannot pull down.

**How** **[V]** schematic guide §4.2, *Circuit Reference* "Buck pre-regulator",
"5V_SENSOR distribution":

```
 VBAT_PROT --[LM5164 buck, 400 kHz]--> 5V_MAIN --[TLV76733 LDO, 1 %]--> 3V3_MCU
                                          |
                                          +--> 10k/15k --> PB1 (SENSOR_5V_MON)
 VBAT_PROT --[TPS48110-Q1 cut-off, opens above 40.5-42.1 V]--+
                                                             +--[TPS7B4253-Q1]--> 5V_SENSOR_A
                                                             +--[TPS7B4253-Q1]--> 5V_SENSOR_B
                                                             +--[TPS7B4253-Q1]--> 5V_SENSOR_C
                    (each tracker follows 5V_MAIN, limits its own short at 301-520 mA)
```

**Values, and why.**

- **400 kHz** puts the buck's fundamental above CISPR 25's 150 kHz band
  start, so its harmonics fall where the filter is strongest.
- The inductor is sized at **high** line (40 V), where ripple is
  largest: 0.35 A, 22 mV output ripple.
- **Trackers** follow 5V_MAIN within 4 mV, so the ratiometric correction
  through PB1 is valid for every sensor group. A short on one group
  leaves the other two tracking.
- The **cut-off** opens on pulse 2a and stays closed through the 40 V load
  dump; the trackers' input peaks near 22 V, under their 45 V rating.

**If it fails.** 3V3_MCU outside 3.143–3.459 V: the supervisor resets the
MCU and GATE_KILL drops every gate. A sensor group shorted: its sensors
read out of range, the range faults set (section 10), the MCU runs on.

**Test.** Step 2: TP5 5.0 V (ripple < 50 mV p-p), TP7 3.30 V,
TP8–TP10 ≈ 5.0 V.

### 4.4 Supervisor, watchdog and the gate kill

**Why.** If the firmware hangs, or the MCU is in reset, nothing may keep
an injector, the metering valve or the EGR switched on. The DSE4522 takes
its engine speed from this ECU over CAN and its fuel relay only signals
**[V]** status U12, U13, so this hardware is the first line of defence, not
a spare one **[V]** *Circuit Reference* "Supervisor".

**How** **[V]** `hw/gen_sheet_mcu.py`:

```
 3V3_MCU --> TPS3850G33 SENSE           CRST 10 nF (reset delay)
 PC11 WDT_KICK --> WDI                  CWD 10 nF (watchdog time)
                   WDO --10k pull-up--> PC12 WDT_FAULT
                    |
                  D302 BAT54Q (a watchdog trip also pulls RESET)
                    v
                  RESET --pull-up--> NRST (pin 14), 100 nF
                    |
                  100 k
                    v
                Q301 2N7002BK (inverter)        Q302 (from the pin 25 stage)
                    |  drain                       pulls Q301's gate low
 VBAT_PROT --47 k---+---> GATE_KILL (BZX84-C12-Q clamps it at 12 V)
                               |
                kill FETs at every protected gate:
                injector high and low sides, metering FET, EGR bridge
```

- **Normal:** RESET is high, Q301 conducts, GATE_KILL is held low, the
  kill FETs are off, the drivers work.
- **Fault** (3.3 V out of window, a missed kick, or a reset): RESET goes
  low, Q301 turns off, the 47 kΩ pulls GATE_KILL to 12 V, the kill FETs
  short every protected gate to its source. No firmware is in this path.
- **Stop switch, pin 25:** its input stage drives Q302, which pulls Q301's
  gate low: GATE_KILL rises in 0.86 ms, while ~RESET stays at 3.0 V so
  the MCU runs on and records the stop **[V]** "Stop switch kill path".

**Values, and why** **[V]** *Circuit Reference*:

- **12 V zener on GATE_KILL:** unclamped, GATE_KILL would follow VBAT_PROT
  to 73.3 V on pulse 2a, 3.7 times the kill FETs' 20 V gate rating.
- **470 Ω gate pull-downs** at the protected gates: with 10 kΩ, a fast
  100 V edge couples through the FET's Miller capacitance (Crss) and
  lifts the gate over its threshold from Crss 50 pF; 470 Ω holds it at
  500 pF, against the chosen FETs' 300 pF worst case.
- **Kill time:** the gate falls in 23 ns; across brown-out ramps from
  293 µs to 1 s, the gates are safe before 3V3_MCU reaches 2.97 V.
- **Stop switch trip:** a 1 kΩ worn contact still kills; 47 kΩ of harness
  leakage does not (trip at 10.8 kΩ).
- **Window:** the firmware toggles WDI every 5 ms, a falling edge every
  10 ms, for a 5–20 ms window **[V]** `ecu.c` `WDG_TOGGLE_MS`, bring-up step 2.
  **[M]** The window straps SET0/SET1 are marked *OPEN* on the sheet; the
  window is confirmed only by bring-up step 5.

**The relays are not on GATE_KILL.** The main relay stays in while the
ignition is on (the wake FET holds it), so the board keeps its supply
through a reset **[V]** bring-up step 5.

**If it fails.** Q301 shorted: GATE_KILL never rises; the firmware's own
protections remain. 47 kΩ open: GATE_KILL floats low; same. Either is a
hidden fault, found only by the bring-up test **[I]**. **[R]** Repeat the
step-5 test at every service.

**How to test.** Bring-up step 5 (stop kicking: every gate drops,
GATE_KILL ≈ 12 V, NRST and WDT_FAULT low together) and step 6.7 (pin 25
with the MCU halted: GATE_KILL within 1 ms, ~RESET stays 3.0 V).

### 4.5 MCU support: crystal, reset, boot, USB, debug, LEDs

Section 2 covers the crystal (12 pF), reset (100 nF), BOOT0 (10 kΩ) and
decoupling. The rest **[V]** `gen_sheet_mcu_stm32.py`:

- **USB-C J302 (USB4105-GF-A), data only:** VBUS goes only to the
  USBLC6-2SC6 ESD array, never to a supply, so a laptop cannot power or
  back-feed the board. 5.1 kΩ on CC1 and CC2 tells the host it is a
  device.
- **Debug J301:** Cortex 10-pin, 1.27 mm: SWDIO, SWCLK, SWO (PB3, on pin
  6, prototype only), TDI and ~RESET.
- **LEDs:** D303 green on 3V3_MCU through 1 kΩ (power present); D304 on
  PB7 through 1 kΩ (status).

**Test.** Step 2: D303 on; the debugger reads the device ID 0x469; with
the firmware, D304 blinks at 1 Hz (2 Hz means the crystal did not start).

### 4.6 Battery voltage sensing

**Why.** The metering valve's duty is fed forward from the battery
voltage (a 12 V coil current depends on the voltage across it), and every
fault record stores the battery voltage.

**How.** 120 kΩ from pin 04's feed to the pin, 10 kΩ to ground, then the
22 nF / clamp / 1 kΩ tail, to PA0 **[V]** `check_io.py` (v_bat from V_BAT_1R).

```math
V_{pin} = V_{bat}\,\frac{10}{120 + 10} = 0.0769\,V_{bat}
```

| Battery | At the pin | ADC counts (3.30 V) |
|---|---|---|
| 6 V (cranking dip) | 0.462 V | 573 |
| 13.5 V | 1.038 V | 1289 |
| 40 V (load dump) | 3.077 V | 3818 |

One count is 10.5 mV of battery.

**Why 120k/10k.** The inherited 75k/10k gave 4.69 V at 40 V, which would
damage a 3.3 V pin. 120k/10k peaks at 3.08 V and still resolves the 6 V
dip **[V]** "Battery voltage sense".

**If it fails.** The upper resistor open: the reading falls to 0 V. The
valve's supervision then uses the nominal 13.5 V (it accepts only 6–18 V)
**[V]** `actuate.h` `MU_VBAT_MIN/MAX`, `MU_V_NOM`.

**Test.** Measure PA0 against the supply: 1.04 V at 13.5 V. (Bring-up
step 3.3 names VBAT_MON on PB12, the identical divider that the firmware
does not read; PA0 is the one it uses.)

### 4.7 Analog sensor inputs

**Why.** The engine sensors give 0.5–4.5 V from a 5 V supply. The ADC
reads 0–3.3 V. Each channel must scale the signal, filter noise, survive
a harness short to 40 V and, where the ground is shared, reject ground
offset.

**The common tail** **[V]** `adc_tail`: every channel ends in 22 nF to
ground, a BAV199 clamp to 3V3_MCU, then 1 kΩ to the pad. In a 40 V short
the clamp holds 4.3 V and the 1 kΩ limits the pad's current to 0.4 mA.

**Three kinds of front end:**

1. **Ratiometric divider, 10k/16k** (rail pressure, pin 35, own return
   pin 08). Gain 16/26 = 0.615. 0.5–4.5 V becomes 0.31–2.77 V, which
   leaves 0.53 V below the clamp so the clamp never touches a good
   signal. Low-pass corner 1175 Hz with the 22 nF; 100 Hz signals lose
   0.03 dB.
2. **NTC with a pull-up** (coolant pin 33, charge-air temperature pin
   79): 2.49 kΩ 0.1 % from 5V_SENSOR_A to the pin, the NTC to ground,
   then a 100k/160k divider (same 0.615 gain, a 260 kΩ load the firmware
   removes exactly) **[V]** `check_io.py`, decisions log §33. EGR position
   (pin 37) is a potentiometer: its wiper goes through the same 100k/160k
   with no pull-up **[V]** decisions log §36.
3. **Difference amplifier INA592, gain ½** (boost pressure pin 41, oil
   pressure pin 80): it measures the signal minus its own return pin
   (34 or 36).

**The sensor grounds, and what the INA592 now rejects.** Pins 34 and 36
are the sensors' returns. Since decisions log §33 they are tied to the
board's ground through 0 Ω links (R633, R634) at the connector, because
before that the sensors' supply current had no return at all **[V]**.
**[I]** That fix was necessary, and it changes what the difference
amplifier does. Its reference (−IN) now sits at the ECU end of the
return wire, which carries the sensors' supply current. It still rejects
ground offsets inside the board between the connector and the ADC. It
does not reject the drop along that return wire. With an assumed 10 mA
of return current that is 1 mV over a good harness (0.1 Ω) and 10 mV,
0.25 % of a 4 V span, over a corroded one (1 Ω). The *Circuit Reference*'s
"394 times better" figure was simulated with a return that does not
carry the sensors' current. **[R]** Re-run `sensor_differential.cir` with the
0 Ω tie and the sensors' real supply currents. **[M]** The boost
sensor's supply current (Bosch 0 281 006 102 data). (The layout guide's
line "SGND_34 and SGND_36 are not ground", older than §33, was corrected
in §68.)

**If it fails.** A wire open or shorted puts the pin outside 0.2–4.8 V
(0.1 V for the coolant). After 100 ms the reading is replaced by a safe
value and the range fault is raised (section 10).

**Test.** Bring-up step 3.2: a 10 kΩ potentiometer from each excitation
to its return, wiper on the input: the divided channels read 0–3.07 V for
0–5 V.

### 4.8 Discrete (switch) inputs

**Why.** The switch inputs see 0 V, 12 V, 24 V on a jump start, 40 V on a
load dump and −24 V reversed. No divider can map that onto a 3.3 V pin:
reading high at 6 V needs a ratio above 0.385, staying below 3.3 V at
40 V needs one below 0.0825 **[V]** "Discrete switch input".

**How.** Each input drives the base of a PMBT3904 NPN transistor (a
3.0 V zener sets the level); its collector has a pull-up to 3.3 V and is
the pad. So **the pad is the inverse of the transistor's base**:

| Input type | Pins | Contact closed | Pad | Firmware reads |
|---|---|---|---|---|
| Switched to battery (active high) | 71 ignition, 21 water in fuel, 20, 24 | input at 12 V, transistor on | low | `!pin_get` = 1 |
| Contact to ground (active low) | 25 stop, 14 diagnosis, 23 droop, 43 coolant level | input pulled to 0 V, transistor off | high | `pin_get` = 1 |

**[V]** `app_main.c` `read_inputs`, `check_io.py`. The coolant level switch is
closed when the level is fine, so `clt_low = !pin_get`.

**Values.** 4.7 µF debounce: τ = (10 k ∥ 4.7 k) × 4.7 µF = 15 ms, so a
bouncing contact gives one edge, not two (the first 100 nF let a bounce through
as two edges in simulation). Wetting current 1.12 mA at 12 V, enough for a non-gold
contact. The water-in-fuel input loads its sensor with 3.4–3.6 kΩ,
τ = 4.8 ms. The pad stays between 0.02 and 3.3 V over −24 to +40 V.

**If it fails.** A transistor open: the pad sits at 3.3 V permanently.
For the ignition that reads "off": the engine cannot start. For the stop
input it reads "pressed": the firmware shuts down **[I]** from the polarity
table; both fail towards stopping.

**Test.** Bring-up step 6: 13.5 V on J1007-6 for over 2 s raises SPN 97;
grounding J1007-8 shuts the firmware down.

### 4.9 Crank speed sensor conditioner (pins 52/74, shield 30)

**Why.** The crank sensor is inductive (variable reluctance, Bosch DG6
0 281 002 214): it makes a voltage proportional to speed, about 45 V
peak at 1500 rpm and 0.5 V at 150 rpm. A fixed threshold works at
1500 rpm and sees **nothing** at cranking, so the engine would never
start, and the bench would not show it **[V]** "Crank speed conditioner".

**How.** A **zero-crossing** comparator (TLV3201-Q1, 3.3 V, push-pull)
with ±198 mV hysteresis compares pin 52 against pin 74 through 100 kΩ
bias legs, with BAV199 clamps. The zero crossing is independent of
amplitude and is where the signal is steepest, so timing jitter is
smallest. Above 1777 rpm the clamps clip the peaks but keep the
crossing.

**Edge.** The comparator does not invert: the output is high on the
positive half and **falls where the sine falls through zero, at the
tooth's centre**. The firmware captures the falling edge
(`CRANK_FALLING 1`) **[V]** `check_io.py`, bring-up step 3.4.

**Values.** 0.51 V at 150 rpm (widest gap) is 2.6 times the hysteresis;
the slowest speed seen at a 1.5 mm gap is 58 rpm. The coil (860 Ω,
370 mH) loses 1.7 % into the 100 kΩ legs.

**If it fails.** No edges: the decoder never syncs; while running, a
lost or extra tooth trips the engine to SHUTDOWN (sections 6.1, 10).

**Test.** Bring-up step 3.4: 1 kHz sine, 2 V peak on J1006: TP19 falls at
each falling zero crossing. **[M]** On the engine, confirm once that TP19
falls where pin 52 against 74 falls through zero; if not, the sensor's
leads are reversed relative to Bosch's naming and `CRANK_FALLING` must be
0.

### 4.10 Cam (phase) sensor input (pins 45/46/44)

**Why.** A 4-stroke cycle is two crank turns; the crank alone cannot
tell which. The cam sensor (Hall, Bosch 0 281 002 667) marks the cycle.

**How.** The Hall sensor's output is an open collector: it can only pull
down. 10 kΩ pulls it up, then 10k/16k + 22 nF scale it into the 3.3 V
domain: high 3.08 V (2.77 V even with the supply at its 4.5 V fault
floor), low ≤ 0.31 V **[V]** "Cam signal front-end".

**Values.** Sink current 0.525 mA (its rating is 20 mA). The 22 nF adds
93 µs of delay, 0.84° of crank at 1500 rpm, which does not matter because
the cam only picks the cycle. Active edge: falling (`CAM_FALLING 1`).

**Test.** Bring-up step 3.4: switch J1006 `CAM_FREQ_46` to ground: TP20
falls.

### 4.11 The injector stage (pins 03, 05; 73, 29, 07)

**Why.** A common-rail injector opens at about 18 A. From 13.5 V the
current takes 439 µs to get there; from 100 V, 38 µs. On a 1 ms
injection the battery would spend 44 % of it just lifting the needle
**[V]** "Why the boost rail exists".

**How** **[V]** schematic guide §4.4, *Circuit Reference* "Injection":

```
 VBAT_PROT --[TPS40210 boost]--> BOOST_100V (99.7 V, 2 x 82 uF in series = 41 uF)
                                   |  110 V zener -> DIS/EN: stops it at 105-119 V
                                   |  PD14 BOOST_DIS -> 100 R + BAT54Q -> DIS/EN
 bank A (pin 03, cylinders 1, 3):  HS_A (from 100 V, peak), HS_A_BAT (from battery, hold)
 bank B (pin 05, cylinder 2):      HS_B, HS_B_BAT
 low sides: LS1 pin 73 (cyl 1), LS2 pin 29 (cyl 2), LS3 pin 07 (cyl 3), SQM85N15 150 V
 each bank's current: 5 mOhm shunt + INA181A1 (x20) -> PA2 / PA3 (0.1 V/A)
```

**Current path, one injection on cylinder 1:**

1. **Peak:** BOOST_100V → HS_A → pin 03 → injector → pin 73 → LS1 →
   bank A shunt → ground. 0 to 18 A in ~38 µs.
2. **Hold:** HS_A off, HS_A_BAT on: battery → blocking diode → pin 03 →
   injector → LS1 → shunt. The current chops between 9 and 11 A.
3. **Off:** LS1 opens. The coil keeps its current flowing, now through
   the recirculation diode **into the boost rail**: 18 A to zero in
   33 µs, and the energy goes back into the capacitors instead of a clamp
   **[V]** "Turn-off / recirculation".

The 12V_GATE supply for the drivers (≈ 12.3 V) is a follower from the
boost rail; the AUIRS2181 drivers' undervoltage lock-out is 9.8 V.

**The 100 V rail's protection, three layers:** the firmware stops it
above 106 V for 20 ms (BOOST_DIS, and the engine shut down: latched red
fault SPN 520192/0), and keeps it stopped whenever the ECU is in
SHUTDOWN; the
110 V zener stops the converter in hardware at 105–119.3 V; every part on
it is rated 150 V **[V]** `ecu.h`, "Boost overvoltage cutoff".

**If it fails.** A feedback resistor open: the converter runs flat out,
the zener holds the rail at 119.3 V. A low side shorted: that injector's
current is limited by the high side's timing; the over-current watchdog
(26 A) ends the injection (section 7.1).

**Test.** Bring-up steps 2 (TP12 99.7 V; BOOST_MON 2.43 V), 4 (38 µs peak,
36 µs turn-off on TP15/TP16), 7 (BOOST_DIS high → EN 2.1 V, TP12 decays
through 22 kΩ in about 3 s). **TP12 holds ~100 V for minutes after
power-off: measure it below 5 V before touching the board.**

### 4.12 Fuel metering valve driver (pin 88)

**Why.** The metering valve sets how much fuel the high-pressure pump
lets in, so it sets rail pressure. It is **normally open**: more current,
less fuel; 1.8 A closes it **[V]** `actuate.h`.

**How, and the current path:**

```
 main-relay line (+12 V) --> valve pin 2 --[coil]--> valve pin 1 --> ECU pin 88
                                  ^                                     |
                                  +------- D501 freewheel <-------------+
                                                                        |
                                                            Q501 (low side, PWM)
                                                                        |
                                                        R501 50 mOhm --> GND
                                                  INA181A1 x20 -> PA6 (1 V/A)
```

- **On:** current flows through the coil, Q501 and the shunt.
- **Off:** the coil's current freewheels through D501 back to its
  supply; it decays slowly (time constant L/R), so the coil current is
  nearly steady at 1 kHz.
- The shunt is in Q501's source, so it **sees current only while Q501 is
  on**. The firmware samples it in the middle of the on-time, which equals
  the average of a ripple that rises and falls linearly **[V]** `app_main.c`
  (`CCR1 = CCR4 / 2`), `check_io.py`; **[I]** the averaging argument.

**Values.** Coil 3.75 Ω nominal, 2.5–5 Ω measured; inductance not
measured (the simulation assumes 11.25 mH, a 3 ms time constant). At
1 kHz the ripple is 0.19 A; at 100 Hz the valve would follow the PWM
instead of its average. A cold 2.5 Ω coil on 16 V with nothing limiting
it would draw 8.6 A, beyond the 3.3 A sense range: hence the current loop
and its supervision (section 7.2) **[V]** "Fuel metering unit driver".

**If it fails.** Open coil: no current with duty applied: DTC 1347/5
within about 0.5 s, the loop falls back to feedforward on the learned
coil resistance. Q501 shorted: the coil sees the full battery, the valve
is fully **closed**, the rail loses pressure and the engine stops **[I]**.
Q501 open, or GATE_KILL: no current, the valve is fully **open**, so the
pump feeds the rail at full flow. Under GATE_KILL the injectors are off
too, so the engine stops; what the rail pressure does then depends on the
pump and rail, which no project document describes **[M]** (Bosch CB18 and
rail data).

**Test.** Bring-up step 4b: ignition on, engine stopped, the loop drives
1.8 A; TP17 reads about 1.8 V; duty about 0.48 for 3.75 Ω on 14 V.

### 4.13 EGR valve H-bridge (pins 59/81, position pin 37)

**Why.** The EGR actuator is a DC motor that must be driven both ways
and held at a position, so it needs a full bridge **[V]** "EGR actuator H-bridge".

**How.** Four 100 V FETs (Q503–Q506), one AUIRS2184 half-bridge driver
per leg (a driver can never switch its own leg's two FETs on together).
EGR_EN (PA10) enables both drivers; low means **coast**, the safe state,
also forced by GATE_KILL. 20 mΩ R507 + INA181 → PA7, 0.4 V/A.

**Current path, opening** (`egr_duty` > 0): VBAT_EGR → leg A high side →
pin 59 → motor → pin 81 → leg B low side → shunt → ground. The firmware
uses sign-magnitude PWM: the driving leg switches at 1 kHz, the other
leg's low side stays on **[V]** `app_main.c` `write_outputs`.

**Values.** Stall about 4.4 A at an assumed 3 Ω armature, up to 6.4 A on
the bench; the firmware lets the bridge coast after 5 A for 1.5 s,
retries after 5 s, and gives up after three stalls **[V]** `ecu.h`,
bring-up step 7.4. The duty is limited to 0.95 because each high-side
driver's bootstrap capacitor recharges only while its low side is on
**[V]** `actuate.h` `EGR_DUTY_MAX`.

**If it fails.** Open motor: no current while driven: DTC 2791/5. A
stall: 2791/6, coast. **[M]** The actuator's spring direction (coast is
assumed to close it) and its wiring direction: bring-up step 4 checks
that 59 positive opens the valve.

### 4.14 Relays: the main relay and its wake, the buzzer relay

**Why.** The ECU has no permanent supply. Ignition (pin 71) must close
the main relay **before** the MCU has power; the MCU then holds it
through the after-run to save its fault memory **[V]** Bosch pinout,
decisions log §18.

**How:**

- **Pin 50 (main relay):** a 100 V low-side FET driven by PD5 through an
  SN74AHCT1G125-Q1 buffer on 5V_MAIN (the FET needs more than the 3.3 V
  pin gives: 1.7 V of overdrive instead of 0.6 V). A second FET, the
  **wake FET**, is driven from pin 71 through 10k/22k and a 12 V zener:
  ignition alone closes the relay, even with the MCU in reset.
- **Drain clamp:** an SMAJ48CA TVS to ground, not a flyback diode. Bosch
  marks pin 50 "not equipped with freewheeling diode", and the old diode
  to the supply was a sneak path: 22.8 mA through the coil with the relay
  "off", so it could never drop out **[V]** "Main relay and ignition wake".
- **Pin 69 (buzzer relay):** a low-side FET with a flyback diode to the
  main-relay line, which feeds the coil too, so there is no sneak path.

**Values.** Wake gate 5.5 V at 8 V on pin 71 (the relay's pull-in), 12.0 V
at 73.3 V (FET rated 20 V). Turn-off peak 53.6–59.2 V against the FET's
100 V. The fitted relay (KOEL 4H.865.27.0.00) has a resistor across its
coil: pin 50 carries at most 133 mA.

**Test.** Bring-up step 6: with the ignition off, J1004-4 at 13.5 V and
no coil current; ignition on, under 0.1 V, also with the MCU held in
reset; ignition off with firmware: the relay is released within about
10 s.

### 4.15 CAN transceivers and termination

**Why.** The DSE4522 takes engine speed, coolant and oil from this bus,
and its protections act on them; the bus runs beside 415 V wiring and
contactor coils **[V]** "CAN split termination".

**How.** Two TCAN1042HGV-Q1 transceivers: "H" survives ±70 V on the bus
wires, "V" has a VIO pin so the logic side runs at 3.3 V and needs no
level shifter. STB (standby) is pulled low: always in normal mode, not on
an MCU pin **[V]** `hw/gen_sheet_can.py`. Each bus has a **split
termination**: 60 Ω + 60 Ω (thin film, 0.1 %, 50 ppm/°C) with 4.7 nF from
the midpoint to ground.

**Values, and why.** Split and single 120 Ω are identical for the
differential signal; for common-mode noise the split network is 30 Ω at
10 MHz against 500 kΩ, so noise on both wires together is shunted to
ground. Thin film keeps the pair within J1939's 120 ± 2 Ω over
temperature; ordinary thick film missed it by 4 Ω.

**[M]** Whether this ECU is an **end** of the J1939 backbone (status U4,
partly answered): a terminator belongs only at each end. The bring-up
reads 120 Ω across each pair on the board.

**Test.** Bring-up step 1 (120 Ω H to L, unpowered) and step 3.1
(frames at 250 and 1000 kbit/s; first frame `18EEFF00`, then
`0CF00400` every 20 ms).

### 4.16 Grounding, layout, EMC and connectors

**[V]** `docs/layout-guide.md` §3–4, schematic guide §1:

- **4 layers, 1.6 mm FR-4, Tg ≥ 170 °C;** outer layers 2 oz copper for
  current, inner 1 oz.
- **Layer 2 is one solid ground plane:** no splits. Power and signal
  returns are kept apart by placement, not by cutting the plane.
- **One join:** every high-current return (injector, boost, EGR and
  metering shunts; the TVSs; the negative clamp; the freewheel diodes;
  the boost reservoir) runs on outer copper to the battery-ground pins
  and only there drops into the plane. So the injectors' 18 A pulses do
  not flow under the MCU and the ADC.
- **Widths** by IPC-2221 for a 20 °C rise: 18 A needs 5.35 mm on a 2 oz
  outer layer; the 100 V nets keep 0.6 mm clearance (uncoated, up to
  150 V). **Conformal coating** is required before the engine.
- **EMC:** the input and feed filters, the 400 kHz buck, the split CAN
  termination, ESD arrays on USB, clamps on every harness input; the
  target is CISPR 25 Class 5. **[M]** A common-mode choke per CAN channel
  has space on the layout but is not on the schematic; emissions are not
  measured.
- **Connectors.** Prototype: pluggable 5.08 mm screw terminals J1001–
  J1009, grouped by job and labelled with the production pin number;
  USB-C J302; SWD J301. Production: the Bosch 94-pin header
  1 928 405 192/194, code C.

---

## 5. Firmware architecture and code

### 5.1 Three layers and one boundary

```
 +------------------------------------------------------------------+
 | GENERATED  firmware/gen/: 27 models' C from Simulink (Embedded   |
 |            Coder): governor, rail, sensors, state machine, ...   |
 +------------------------------------------------------------------+
 | CORE       firmware/core/: hand-written C99, chip-independent.   |
 |            Calls the generated code through model_glue.c when    |
 |            built with ECU_MODEL (the app_model image)            |
 +--------------------------- ecu_io --------------------------------+
 | CHIP LAYER firmware/stm32/: registers, interrupts, pins, ADC,     |
 |            timers, CAN, USB, flash. Knows the board, not the     |
 |            engine                                                |
 +------------------------------------------------------------------+
```

**[V]** schematic guide §2, `firmware/core/model_glue.c`, `build.py`. The same
core and generated code also run on the PC (unit tests, the engine
simulator) and in Simulink; only the chip layer is the STM32's. The
`app_model` image is the core plus the generated code (`-DECU_MODEL`); the
`app` image is the same core with the hand-written reference bodies, kept
to tell a model problem from a board problem **[V]** bring-up step 2.

**The boundary, `ecu_io`** (`firmware/core/ecu.h`, ABI 6) is one structure. The
chip layer writes the inputs and reads the outputs; the core never
touches a register:

| Direction | Fields **[V]** |
|---|---|
| Inputs, volts at the connector | `v_clt`, `v_oil`, `v_rail`, `v_boost`, `v_egr`, `v_bts`, `v_5v`, `v_bat`, `v_sync`, `v_boost_rail` |
| Inputs, amps | `i_egr`, `i_mu` (+ `i_mu_valid`) |
| Inputs, logical switches (polarity already applied) | `ignition`, `droop_sw`, `stop_sw`, `wif`, `diag_sw`, `clt_low` |
| Inputs, other | `reset_cause`, `boot_ver`, `usb_in[]` |
| Outputs | `inj[3]` (start µs, duration µs, sequence number), `meter_duty` 0–1, `egr_duty` −1–1, `egr_off`, `main_relay`, `boost_dis`, `wdg` (the WDI pin level), `can[]`, `can2[]`, `usb_out[]`, `nvm_save`, `eol_save`, `boot_req`, `reset_req` |
| Status | `state`, `rpm`, `fuel_mg`, `rail_bar`, `clt_c`, `oil_kpa`, `bts_c`, `fault_n`, `synced`, `spd_state`, `afterrun`, `session` |

**Why a boundary.** Everything above it is tested on a PC against the
same engine scenarios (19 of them) and bit-exact against the models; the
only untested part on the chip is the thin layer below **[V]** decisions log
§66 reruns: back-to-back largest difference 0, 19/19 scenarios.

### 5.2 The chip layer, function by function

All **[V]** from the files named.

| Function | File | Called by | Does | Peripherals |
|---|---|---|---|---|
| `Reset_Handler` | `startup.c` | the reset vector | copies `.data` from flash, zeroes `.bss`, turns the FPU on (CPACR), points VTOR at its vectors, calls `main` | SCB |
| `pins_safe` | `gpio.c` | `main`, first | GPIO clocks on; releases the dead-battery pull-downs; every output written low **before** it becomes an output; inputs set | RCC, PWR, GPIO |
| `clock_init` | `clock.c` | `main` | 170 MHz from HSE (or HSI16); returns 1 on HSI | RCC, PWR, FLASH |
| `adc_init` | `adc.c` | `main` | calibrates ADC2/ADC3, starts both scans into DMA | ADC2, ADC3, DMA1, DMAMUX |
| `meter_init`, `egr_init` | `app_main.c` | `main` | TIM20 and TIM1 PWM at 1 kHz, duty 0 | TIM20, TIM1 |
| `adc_mu_init` | `adc.c` | `main` | the injected conversion of IN3 on TIM20's trigger | ADC2 |
| `reset_cause` | `clock.c` | `main` | reads and clears the reset flags | RCC |
| `load_stored` | `app_main.c` | `main` (dual bank) | reads both data slots and both end-of-line copies, hands them to the core | flash |
| `read_inputs` | `app_main.c` | `main`, `SysTick_Handler` | pads → logical switches; ADC → volts at the connector (pin volts ÷ gain) | GPIO, ADC buffers |
| `timebase_init` | `timebase.c` | `main` | TIM2 and TIM5 at 1 MHz, started together; capture on CH2/CH3 | TIM2, TIM5 |
| `inj_hw_init` | `inj_hw.c` | `main` | injector logic reset, thresholds from VDDA, gates low, ADC1 priority 0 | ADC1 |
| `can_init` | `can.c` | `main`, ×2 | bit timing, message RAM, RX interrupt | FDCAN1/2 |
| `usb_init`, `usb_task` | `usb.c` | `main`, the loop | TinyUSB CDC device; ring buffers | USB |
| `systick_1ms` | `clock.c` | `main`, last | starts the 1 ms tick at priority 2 | SysTick |
| `SysTick_Handler` | `app_main.c` | every 1 ms | the periodic task (section 11.3) | all of the above |
| `write_outputs` | `app_main.c` | `SysTick_Handler` | duty → CCR4 (and CCR1 = half); EGR sign-magnitude; WDI, relay, BOOST_DIS, LED | TIM20, TIM1, GPIO |
| `TIM2_IRQHandler` | `app_main.c` | each crank or cam edge | `ecu_crank_edge(CCR2)` then `inj_hw_sync`; `ecu_cam_edge(CCR3)`; counts over-captures | TIM2 |
| `inj_hw_sync` | `inj_hw.c` | after every core entry | passes new injection commands (by sequence number) to the injector logic, interrupts off for a few cycles | — |
| `TIM5_IRQHandler` | `inj_hw.c` | an injection event is due | `inj_timer`, then `apply` (gates, ADC1 window, next compare) | TIM5, GPIO, ADC1 |
| `ADC1_2_IRQHandler` | `inj_hw.c` | the shunt crossed a threshold | `inj_over` (AWD2) or `inj_cross` (AWD1), then `apply` | ADC1 |
| `inj_hw_levels` | `inj_hw.c` | every 1 s | thresholds re-scaled to the measured VDDA, between injections only | — |
| `FDCANx_IT0_IRQHandler` | `can.c` | a frame arrived, or the TX FIFO emptied | drain RX FIFO 0 to the core; `can_pump` | FDCAN |
| `can_pump` | `can.c` | tick, CAN interrupt | rejoin after bus-off; move queued frames into the TX FIFO | FDCAN |
| `storage_step` | `app_main.c` | the main loop | one flash job step at a time: data slot, then end-of-line copy A, then B | flash |
| `maybe_reset` | `app_main.c` | the main loop | 50 ms after a reset request, once the reply has gone and no write is open (500 ms at most): stops the injectors, resets | NVIC |
| `Fault_Handler` | `startup.c` | HardFault, other faults, unknown interrupts | every gate low by register (PE1, PA8, PA9 taken from their timers), then waits for the external watchdog | GPIO |
| `NMI_Handler` | `startup.c` | flash double-bit ECC error | counts it (`ecc_hits`) and carries on; anything else is a fault | FLASH |

### 5.3 The core's entry points

| Function | Called by | Inputs → outputs **[V]** `ecu.c` |
|---|---|---|
| `ecu_init` | `main` | resets everything; `wdg` = 0 |
| `ecu_crank_edge(t_us)` | TIM2 capture | the tooth time → decoder (`crank_edge`), rpm, overspeed check on this very tooth (`check`), WAIT → CRANK → RUN, and the next injection (`inject_edge`) into `io.inj[]` |
| `ecu_cam_edge(t_us)` | TIM2 capture | the cam edge → `crank_cam` (phase) |
| `ecu_tick_1ms(t_us)` | SysTick | the slow loops, in this order: watchdog toggle; relay, boost and EGR guards; USB; the state machine; sensors and their faults; water in fuel; speed checks; speed states; governor; rail pressure → valve current → duty; EGR position → bridge duty; diagnoses; CAN frames; the 20 ms recorder |
| `ecu_background` | the main loop | marks the loop alive (for the watchdog); prepares a save of the fault memory when one is due |
| `ecu_can_rx`, `ecu_can2_rx` | the CAN interrupts | J1939 requests; the service link's ISO-TP/UDS frames |
| `ecu_nvm_load`, `ecu_eol_load` | `main` | the stored records |

**The generated models** **[V]** `firmware/gen/`: `ecu_boostg`, `ecu_boostm`,
`ecu_crank`, `ecu_crankrd`, `ecu_deb`, `ecu_diag`, `ecu_egrg`, `ecu_egrpos`,
`ecu_egrtgt`, `ecu_gov`, `ecu_injdur`, `ecu_j1939`, `ecu_lamps`, `ecu_mode`,
`ecu_muclose`, `ecu_mucur`, `ecu_musup`, `ecu_rail`, `ecu_railset`,
`ecu_relay`, `ecu_safety`, `ecu_sensaux`, `ecu_sensors`, `ecu_soi`, `ecu_spdst`,
`ecu_underg`, `ecu_wifg`: 27. Each keeps the hand-written function's
interface, so `model_glue.c` swaps one for the other.

### 5.4 The code that touches the hardware, quoted

The inputs, every 1 ms: six of `read_inputs`' lines **[V]** `app_main.c`:

```c
io.ignition = (uint8_t)!pin_get(P_IGNITION);   /* active high, inverted by the buffer */
io.stop_sw = (uint8_t)pin_get(P_STOP);         /* contact to ground: closed = pad high */
io.v_clt = adc_pin_v(AN_CLT) / G_RATIO;          /* NTC channel, 100k/160k (decisions log 33) */
io.v_oil = adc_pin_v(AN_OIL) / G_DIFF;
io.v_bat = adc_pin_v(AN_VBAT) / G_VBAT;
io.i_mu = adc_mu_amps();
```

`adc_pin_v` turns a count into volts with the measured VDDA **[V]** `adc.c`:

```c
float adc_vdda(void)
{
    uint16_t r = buf3[AN_VREFINT];
    if (r == 0)
        return VDDA_NOM;
    float v = 3.0f * (float)VREFINT_CAL / (float)r;
    return (v > 3.1f && v < 3.5f) ? v : VDDA_NOM;
}
float adc_pin_v(int idx) { return (float)buf2[idx] * adc_vdda() / 4095.0f; }
```

`VREFINT_CAL` is ST's factory reading of the internal 1.2 V reference at
VDDA = 3.0 V, stored in the chip. If VDDA is really 3.25 V, the reference
reads fewer counts, and every channel is corrected by the same ratio.

The metering valve's output, with the sample point (CCR1 is the ADC trigger) **[V]** `write_outputs`:

```c
uint32_t c4 = (uint32_t)(d * (float)(meter_arr + 1u) + 0.5f);
TIM20->CCR4 = c4;
TIM20->CCR1 = c4 / 2u;                                  /* the middle of the on-time */
```

A crank tooth **[V]** `TIM2_IRQHandler` (`TIM2->CCR2` is the tooth's captured time in µs):

```c
if (sr & TIM_SR_CC2IF) {
    ecu_crank_edge(&io, TIM2->CCR2);                /* reading CCR2 clears CC2IF */
    inj_hw_sync(&io);
}
```

---

## 6. Sensors

### 6.1 The path every analog reading takes

```
 sensor -> harness -> front end (gain g) -> ADC count N (0-4095)
   pin volts   = N x VDDA / 4095            VDDA from VREFINT (section 5.4)
   connector V = pin volts / g              read_inputs (chip layer)
   trimmed V   = V x gain_i + offset_i      end-of-line record (calibration)
   ratiometric = trimmed V x 5.0 / v_5v     the sensor supply as measured on PB1
   range check : below 0.2 V (coolant 0.1 V) or above 4.8 V for 100 ms -> fault
   value       = transfer function (table or straight line)
```

**[V]** `app_main.c`, `adc.c`, `sensors.c` (`sens_step_1ms`).

- **Ratiometric correction.** A sensor's output is a fraction of its own
  supply. If 5V_SENSOR is 4.75 V instead of 5.00 V, a half-scale sensor
  gives 2.375 V; × 5.0 / 4.75 restores 2.50 V. A supply reading outside
  4.5–5.5 V is treated as a fault and 5.0 is used.
- **Calibration.** The end-of-line record holds a gain and an offset for
  each of the five sensors and for the 5 V reference, written by the
  service tool and kept in flash (two copies). Without a good record the
  trims are 1 and 0 and the ECU reports SPN 628 FMI 13 **[V]** `ecu.h`, `ecu.c`.
- **Filtering.** In hardware only: the RC tail (1175 Hz on the divided
  channels) and 16× oversampling in the ADC. The firmware does not filter
  the values further **[V]** `sensors.c`.
- **Faults.** Out of range for 100 ms latches FMI 3 (high) or FMI 4
  (low). While out of range the last good value is held; once latched, a
  safe default is used. Back in range for 100 ms clears it.

### 6.2 Crank speed and position (pins 52/74)

- **Physics.** A toothed wheel passes an inductive sensor; each tooth
  changes the magnetic flux and induces a voltage proportional to speed.
  The wheel has 60 positions with 2 teeth missing (60−2): 58 teeth and
  one gap per turn.
- **Interface.** Zero-crossing comparator (section 4.9) → PD4 → TIM2 CH2,
  falling edge, captured by hardware to 1 µs.
- **Conversion** **[V]** `crank.h`, `crank.c`: each period between edges is
  6° (the gap 18°). A period more than 1.5 times the previous one is the
  gap. A period under half the previous one is noise and is dropped.
  Speed is the angle over the time of the last six periods. No edge for
  50 ms loses sync.
- **Worked example, 1500 rpm:** a turn takes 40 ms, so a tooth every
  666.7 µs and the gap 2000 µs (more than 1.5 × 666.7 = 1000 µs, so it is
  found). Six teeth: 36° in 4000 µs:

```math
n = \frac{36/360}{4000\ \mu s}\times 60 = 1500\ \mathrm{rpm}
```

One microsecond of error in 4000 is 0.025 %, 0.4 rpm.

- **Limits.** The gap times out at 50 ms: below 60 rpm (18° in 50 ms) the
  decoder cannot sync **[I]** from `CRANK_TIMEOUT_US`; the conditioner sees
  edges down to 58 rpm. The overspeed trip, 1650 rpm, is a tooth of
  606 µs, checked on the tooth itself **[V]** `safety.h`, `ecu.c`.
- **Faults.** A lost or extra tooth while running trips the engine to
  SHUTDOWN (`TRIP_SYNC`); while cranking the decoder just resyncs.

### 6.3 Cam (phase) (pins 45/46/44)

- **Physics.** A Hall sensor switches as a cam lobe passes: once per
  engine cycle (two crank turns) on a one-lobe wheel.
- **Interface.** Open collector → pull-up, 10k/16k → PD7 → TIM2 CH3,
  falling edge.
- **Conversion** **[V]** `crank.h`. The cam wheel's lobe count is not known
  (decisions log 29, 39), so the decoder learns it: each crank turn's cam
  edges are summarised (how many, the first and last tooth). Two turns
  that differ teach it the wheel; the turn with more cam edges is the
  marker, and the turn after it is turn 0. A wheel whose two turns look
  alike never phases: the engine is not injected, rather than injected
  360° out.
- **Calibration.** `CRANK_TDC1_DEG` (90°, the angle of cylinder 1's firing
  TDC) is set at bring-up.

### 6.4 Boost (manifold) pressure (pin 41, return 34)

- **Sensor:** Bosch 0 281 006 102, pressure and temperature in one
  housing, supply on pin 11 **[V]** Bosch pinout.
- **Interface:** INA592, gain ½ → PC0 → ADC2 IN6.
- **Conversion:** a straight line 0.5–4.5 V = 50–400 kPa absolute.
  **[V]** `sensors.c` marks every transfer function except the coolant's and
  the oil's as *assumed* until each front end is characterised.
  **[M]** Bosch's characteristic for 0 281 006 102.
- **Worked example:** 2.5 V at the sensor → 1.25 V at the pin → 1551
  counts → 50 + (2.5 − 0.5)/4 × 350 = **225 kPa**.
- **Faults:** SPN 102, FMI 3/4; default 100 kPa.

### 6.5 Rail pressure (pin 35, return 08)

- **Sensor:** Bosch 0 281 006 425, an 1800 bar RDS4-family sensor
  **[V]** `sensors.c`, decisions log 30. Its curve is assumed: 0.5–4.5 V =
  0–1800 bar. **[M]** Bosch's characteristic.
- **Interface:** 10k/16k divider → PC5 → ADC2 IN11. Its own return pin
  (08), spliced with nothing, as Bosch does for the one signal that
  cannot tolerate ground offset.
- **Worked example, 1000 bar:** V = 0.5 + 1000/1800 × 4 = 2.722 V at the
  sensor → 1.675 V at the pin → 2079 counts.
- **Faults:** SPN 157; reported after 0.5 s (KOEL's sheet), the set
  stops; the valve runs a fixed limp command **[V]** `sensors.h`, `ecu.c`.

### 6.6 Coolant temperature (pin 33, return 34)

- **Sensor:** Bosch 0 281 002 209, an NTC thermistor, 2.5 kΩ ±6 % at
  20 °C: its resistance falls as it warms **[V]** `sensors.c`, decisions log 32.
- **Interface:** 2.49 kΩ pull-up from 5V_SENSOR_A, 100k/160k (260 kΩ)
  to PC2 → ADC2 IN8.
- **Conversion** **[V]** `sens_convert`: undo the divider, take out the
  260 kΩ, then interpolate Bosch's table in ln R:

```math
R_{meas} = 2490\,\frac{V}{5 - V}, \qquad R_{NTC} = \frac{R_{meas}\cdot 260\,000}{260\,000 - R_{meas}}
```

| °C | NTC Ω (table) | At the sensor pin | At the MCU pin | Counts |
|---|---|---|---|---|
| −40 | 45 313 | 4.697 V | 2.890 V | 3587 |
| 20 | 2 500 | 2.493 V | 1.534 V | 1904 |
| 90 | 243 | 0.444 V | 0.273 V | 339 |
| 100 | 187 | 0.349 V | 0.215 V | 267 |
| 150 | 57 | 0.112 V | 0.069 V | 85 |

- **Faults:** open sensor reads 4.95 V (over the 4.8 V limit); short
  under 0.1 V. SPN 110; reported after 2 s and the set stops (KOEL's DSM
  sheet); default 90 °C **[V]** `sensors.h`, `sensors.c`, decisions log 59.
  Bring-up step 3: the coolant input open shows as P0118-03.

### 6.7 Charge-air temperature (pin 79)

The NTC inside the boost sensor; the same front end and table as the
coolant **[V]** decisions log 33; the table "not confirmed for this part".
SPN 105, default 40 °C, sent as J1939 IC1.

### 6.8 Oil pressure (pin 80, return 36)

- **Sensor:** Honeywell PX3AN2BF010BSDAX, 0–10 bar sealed gauge,
  0.5–4.5 V, with diagnostics **[V]** `sensors.c`, decisions log 31: the
  part's own data sheet.
- **Interface:** INA592, gain ½ → PC4 → ADC2 IN5.
- **Worked example, 300 kPa:** 0.5 + 0.3 × 4 = 1.70 V → 0.85 V at the
  pin → 1055 counts. To the DSE: 300 / 4 = 75 in EFL/P1 byte 4.
- **Faults:** SPN 100; reported after 2 s, the set stops; default
  300 kPa.

### 6.9 Water in fuel (pin 21)

A switch in the fuel filter (Bosch F 002 H23 583) that connects the
main-relay line to pin 21 when water is present: active high, floating
when dry **[V]** Bosch pinout. NPN buffer → PD8. Held 2 s → amber DTC
SPN 97 FMI 31, never a stop **[V]** `ecu.h` `WIF_MS`, `ecu.c`.

### 6.10 Barometer (on the board)

NXP MPXHZ6115A, 15–115 kPa, Vout = Vs × (0.009 P − 0.095), supplied from
5V_MAIN, behind 10k/16k to PB0 → ADC3 IN12. At sea level (101.3 kPa):
4.08 V at the sensor, 2.51 V at the pin **[V]** `gen_sheet_sensors_analog.py`.
**The firmware converts it but never uses it** **[V]** `app_main.c`. **[M]**
What the reading is for (the sheet says altitude and fuelling
correction); no function or calibration exists.

### 6.11 Also read: EGR position, coolant level, battery

- **EGR position (pin 37):** the actuator's potentiometer, 100k/160k →
  PC3. Assumed 0.5–4.5 V = 0–100 %; bring-up step 4 records the real end
  voltages. SPN 27.
- **Coolant level (pin 43):** a switch to ground, closed when the level
  is fine; `clt_low` goes to the DSE in EFL/P1 byte 8 **[V]** `j1939.c`.
- **Battery:** section 4.6.

### 6.12 Sensors this ECU does not have

The prompt for this guide lists **fuel level, exhaust temperature (EGT),
DEF (urea)** and an **intake throttle**. None is on Bosch's terminal
diagram for this engine, and the board connects nothing else **[V]**
`refs/bosch-pinout-md1cs162.md` ("all 46 pins ... nothing else is
connected"). The intake throttle was closed as U8: the governor holds the
speed by fuel **[V]** status. Fuel level on a genset is normally the
panel's (the DSE's) job **[I]**. If one is ever needed, the spare
ADC-capable pins in section 3.4 can take it without a new chip.

---

## 7. Actuators

### 7.1 Injectors

**When and how long** **[V]** `ecu.c`, `inject.h`, the generated `ecu_soi`,
`ecu_injdur`: on each crank tooth the core computes the next injection's
start (from the start-of-injection angle and the time per degree) and its
duration (from the governor's fuel in mg and the rail pressure), and
writes `io.inj[k]` with a new sequence number. In RUN the fuel is the
governor's; while cranking, 30 mg.

**The current shape** **[V]** `inj_logic.h`, `board.h`, `inj_hw.c`:

```
 A  |      ___
 18 |     /   \   peak: boost high side + low side; ends when ADC1 sees 18 A
    |    /     \______________________
 11 |   /       /\  /\  /\  /\  /\  / \   hold: battery high side chopped
  9 |  /          \/  \/  \/  \/  \/   \  between 9 and 11 A by the window
  0 |_/                                 \___  off: low side opens, current
    +---------------------------------------->  returns to the 100 V rail
      start    ~38 us                  end = start + duration
```

| Number | Value | At the pin (0.1 V/A) | ADC count at 3.30 V |
|---|---|---|---|
| Peak, the end of the boost phase | 18 A | 1.8 V | 2234 |
| Hold, low edge | 9 A | 0.9 V | 1117 |
| Hold, high edge | 11 A | 1.1 V | 1365 |
| Over-current, any time | 26 A | 2.6 V | 3226 |

**How the chip does it.** TIM5's compare fires at the start: the gates
switch and ADC1 starts converting the bank's shunt continuously (about
0.45 µs per sample). Analog watchdog 1 flags the next crossing the logic
is waiting for (18 A, then 11 A or 9 A); watchdog 2 flags 26 A at any
time. Each flag is an interrupt at priority 0, where the gates are
switched by one register write per port. The counts are recomputed from
the measured VDDA once a second, between injections.

**Limits** **[V]** `board.h`, `inj_logic.c`: a peak not reached in 60 µs
(38 µs nominal, 45 µs worst) ends that injection, because the current
sense must be broken (`peak_timeout`); no injection is longer than
5000 µs, whatever the core asks (`capped`); a start more than 50 µs late
is skipped, not shifted (`late`). If the
battery cannot hold 9 A through the coil (a coil above about 1 Ω), the
bank switches to a **boost-assisted hold**: short 100 V top-ups, at most
60 µs per injection (bring-up step 4).

**Open and short detection.** An open coil never reaches 18 A: counted
as `peak_timeout`. A shorted coil or a short to ground trips 26 A: the
injection is forced off (`over`). **[V]** these are counters in
`inj_hw_stats()`, read with a debugger. **No injector fault becomes a DTC**:
`diag.h` has no injector diagnosis **[V]**. **[R]** Report an injector open
circuit and over-current as DTCs, so the operator sees them.

### 7.2 Fuel metering valve (pin 88)

**PWM arithmetic** **[V]** `app_main.c`:

```math
f_{TIM20} = \frac{170\ \mathrm{MHz}}{\mathrm{PSC}+1} = \frac{170}{3} = 56.667\ \mathrm{MHz},\qquad
f_{PWM} = \frac{56.667\ \mathrm{MHz}}{\mathrm{ARR}+1} = \frac{56\,666\,666}{56\,666} = 1000.01\ \mathrm{Hz}
```

Resolution is one count in 56 666, 0.0018 % of duty.

**Worked example, the valve closed with the engine stopped:** command
1.0 (1.8 A). Feedforward duty = 1.0 × 6.75 V / 14 V = 0.482 (6.75 V =
1.8 A × 3.75 Ω). CCR4 = 0.482 × 56 666 = 27 313 counts, 482 µs on; CCR1 =
13 656, so the ADC samples the coil current 241 µs into the pulse.

**The control law** **[V]** `actuate.h`, `ecu.c`:

```
 rail set point (bar) --[rail PI]--> current command (x 1.8 A)
       --[supervision: trust the reading? learn the coil's ohms]-->
       --[current PI + feedforward cmd x 6.75 V / V_bat]--> duty 0..1 --> CCR4
```

- Current loop gains P 0.1 duty/unit, I 10 duty/(unit·s), integral at
  most 0.5 (calibration values).
- The coil's resistance is **learned** while the reading is trusted and
  above 0.9 A (time constant 1 s), so the fallback still drives the right
  current if the measurement is lost.
- **Distrust:** a reading that is impossible for 10 ms (three coil time
  constants) switches to feedforward alone.
- Engine not cranking or running: the command is "closed" (1.0). Rail
  sensor faulted: a fixed limp command.

**Faults** **[V]** `diag.h`: 1347/5 open load (at most 0.05 A with the coil
driven where 0.25 A is expected), 1347/6 over-current (above 3.0 A).

### 7.3 EGR valve (pins 59/81)

**[V]** `actuate.h`, `app_main.c`, `ecu.h`:

- **Target:** a table of fuel; **all zeros until the emissions
  calibration**, so today the bridge only coasts **[V]** status.
- **Position PID:** P 0.02, I 0.1, D 0.0005 on the measurement (no kick
  when the target steps), derivative filtered (α 0.1 per ms); integral
  frozen while the output is saturated.
- **Output:** −0.95…+0.95, sign-magnitude: positive drives TIM1 CH1
  (pin 59, open), negative CH2 (pin 81); EGR_EN high only while the duty
  is not zero. At or below 2 % the bridge coasts and the spring closes
  the valve.
- **Stall guard:** above 5 A for 1.5 s → coast, amber 2791/6, retry after
  5 s, off after three stalls until the ignition cycles. Open load
  (≤ 0.1 A while driven): 2791/5.

### 7.4 Relays and the boost stop

- **Main relay (pin 50, PD5):** held while the ignition is on, and after
  ignition-off until the engine has stopped and the fault memory is
  saved; at most 60 s **[V]** `ecu.h` `AFTERRUN_MAX_MS`. The wake FET closes it
  without the MCU.
- **Buzzer relay (pin 69, PD15):** never switched (section 3.3).
- **Boost stop (PD14):** high above 106 V for 20 ms, which also shuts the
  engine down, latched with red 520192/0; and high whenever the ECU is in
  SHUTDOWN **[V]** `ecu.h`, `ecu.c` `boost_guard`, bring-up step 7.

### 7.5 What this ECU does not drive

No intake throttle, no glow plugs (the DSE switches the heater, U14), no
DEF dosing **[V]** status U8, U14; Bosch pinout.

---

## 8. Communications

### 8.1 The physical layer

Two TCAN1042HGV-Q1 transceivers (section 4.15). Bosch's drawing asks for
both pairs twisted **[V]** Bosch pinout.

| Channel | Pins | Speed | Identifiers | To |
|---|---|---|---|---|
| FDCAN1 | 55 (H) / 77 (L) | 250 kbit/s | 29-bit (J1939) | the DSE4522 |
| FDCAN2 | 87 (H) / 86 (L) | 1000 kbit/s | 11-bit | KOEL's tester, the service tool |

### 8.2 Bit timing, calculated

The CAN controller's clock is PCLK1 = 170 MHz **[V]** `can.c`. A bit is cut
into *time quanta* (tq); the sample point sits near the end of the bit,
where the level has settled on a long bus.

```math
t_q = \frac{\mathrm{prescaler}}{170\ \mathrm{MHz}},\qquad
\text{bit} = (1 + \mathrm{TSEG1} + \mathrm{TSEG2})\,t_q,\qquad
\text{sample point} = \frac{1 + \mathrm{TSEG1}}{1 + \mathrm{TSEG1} + \mathrm{TSEG2}}
```

| Bus | Prescaler | tq | TSEG1 | TSEG2 | tq per bit | Bit | Sample point | SJW |
|---|---|---|---|---|---|---|---|---|
| J1939 | 17 | 100 ns | 34 | 5 | 40 | 4.0 µs = 250 kbit/s | 87.5 % (J1939-11) | 3 |
| Service | 10 | 58.8 ns | 14 | 2 | 17 | 1.0 µs = 1000 kbit/s | 88.2 % | 2 |

### 8.3 The controller

**[V]** `can.c`:

- Classic CAN (no FD, no bit-rate switch), automatic retransmission on.
- **No hardware filters:** every frame goes to RX FIFO 0 (3 deep) and the
  core ignores what is not its own. Remote frames are rejected. Frames of
  the wrong identifier length are dropped in `rx_drain`.
- **Transmit:** straight from the core's queue into the 3-entry TX FIFO;
  what does not fit waits, and the FIFO-empty interrupt calls `can_pump`
  again. A long multi-frame answer is paced by the bus, never dropped.
- **Bus-off:** after too many errors the controller leaves the bus
  (sets INIT); `can_pump` clears INIT and the controller rejoins after
  128 × 11 recessive bits, by itself.
- **Lost frames:** an RX FIFO overrun is counted (`can_rx_lost`).

### 8.4 J1939 to the DSE4522

A J1939 identifier packs a priority, a parameter group number (PGN) and
the sender's source address (SA). Ours is 0, "Engine #1"; the DSE's own
addresses are 234 and 44 **[V]** decisions log §51.

```math
\mathrm{ID} = \mathrm{priority}\cdot 2^{26} + \mathrm{PGN}\cdot 2^{8} + \mathrm{SA}
```

| Frame | PGN | ID | Every | Content **[V]** `j1939.c`, `ecu.c` |
|---|---|---|---|---|
| Address claimed | 60928 | `18EEFF00` | at power-up, and on request | our NAME (manufacturer code 0 for now, §52) |
| EEC1 | 61444 | `0CF00400` | 20 ms | engine speed, bytes 4–5, 0.125 rpm/bit |
| EFL/P1 | 65263 | `18FEEF00` | 500 ms | oil pressure byte 4, 4 kPa/bit; coolant level byte 8 |
| ET1 | 65262 | `18FEEE00` | 1 s | coolant temperature byte 1, 1 °C/bit, −40 °C offset |
| IC1 | 65270 | `18FEF600` | 1 s | charge-air temperature byte 3, as ET1 |
| DM1 | 65226 | `18FECA00` | 1 s, and at once when a fault changes (at most once a second per fault, J1939-73) | active faults; several faults go as a BAM transfer, packets 50 ms apart |
| HOURS | 65253 | `18FEE500` | 10 s, and on request | engine hours |
| DM2, DM4 | 65227, 65229 | | on request | stored faults; freeze frames |

**Worked example, EEC1 at 1500 rpm:** 1500 / 0.125 = 12 000 = 0x2EE0, so
byte 4 = 0xE0 and byte 5 = 0x2E. **ET1 at 90 °C:** 90 + 40 = 130 = 0x82.
A value that cannot be read is sent as 0xFE, "error".

**Bus load** **[I]**: EEC1 is about 128 bits 50 times a second, 6400 bit/s,
2.6 % of 250 kbit/s; everything else together adds well under 1 %.

**The genset link.** The DSE4522 takes engine speed from EEC1 and runs
its own protections on coolant and oil; it has no speed pickup of its own
**[V]** status U3, U13. **This is why the board's hardware kill and an
independent overspeed trip matter** (section 10). **[M]** What the DSE
expects of this ECU on the bus is confirmed only at the first power-up
with it (U4).

### 8.5 The service link

**[V]** `ecu.h`, `service.c`, bring-up step 3:

- CAN2: requests on 0x7E0, answers on 0x7E8, 11-bit, ISO-TP for long
  messages, UDS services: read and clear faults (0x19, 0x14), read
  identification (0x22, e.g. F181 software number), reset (0x11), the
  programming session that hands over to the bootloader.
- The prototype also carries the same service protocol over USB (CDC).
- **Test:** `ecu_service.py --link can:... faults`, `clear-faults`,
  `info` (first line `ECU25KVA V1.00 MODEL`), then KOEL's own tester.

---

## 9. Timing

### 9.1 One engine cycle at 1500 rpm

```
 crank teeth  |||||||||||||||||||||||||||||  ||||||||||||||||||||||||||||| ...
 (every 666.7 us; the gap of 2000 us once per turn: 40 ms)
              ^gap                           ^gap
 cam          ___________________|___________________________________________
                                 (once per 720 deg, on a one-lobe wheel)
 injections   cyl 1 ..... 26.67 ms ..... cyl 2 ..... 26.67 ms ..... cyl 3 ...
              (720 deg / 3 cylinders = 240 deg = 26.67 ms at 1500 rpm)
```

### 9.2 What runs when, by priority

```
 priority 0  TIM5 compare, ADC1 watchdogs   injector gates (a few us each)
 priority 2  TIM2 capture                   ecu_crank_edge (each tooth, ~1450 per second)
             SysTick                        the 1 ms task
             FDCAN1/2                       frames in and out
 priority 3  USB
 thread      main loop                      saves, flash jobs, USB, resets
```

A priority-0 interrupt can interrupt anything, including the 1 ms task
and a crank tooth: injection timing never waits **[V]** `board.h` (`PRIO_INJ`,
`PRIO_CORE`, `PRIO_USB`), `hw.h`. Interrupts at the same level (tooth,
tick, CAN) do not interrupt each other; they wait their turn.

### 9.3 The 1 ms task

```
 0 us     SysTick fires
          read_inputs          pads and ADC buffers -> ecu_io
          ecu_tick_1ms         the engine logic (section 5.3)
          inj_hw_sync          new injection commands to the injector stage
          write_outputs        PWM compares, EGR, WDI, relay, BOOST_DIS, LED
          can_pump x 2         frames into the TX FIFOs
          USB out; reset request; every 1000 ms the injector thresholds
 < 1000 us must be done: the budget is 170 000 CPU cycles
```

The worst duration seen is kept in `tick_max_cycles`. **[M]** It has not
been measured: bring-up step 2 reads it with the debugger on both builds.
**The limit to hold it to is about 40 000, not 170 000.** The production
S32K148 runs at 80 MHz, so it has 80 000 cycles per tick; under 40 000 on
the prototype leaves it a 2× margin **[I]** (decisions log §69). Cycle
counts carry over between the two chips only roughly (different flash and
caches), so the production board is measured again.

### 9.4 The metering PWM and its sample

```
 PE1 (PWM)   ____|‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾|________________________|‾‾‾‾‾‾‾‾...
                 0      241 us      482 us                  1000 us
 TIM20 CC1           ^ TRGO -> ADC2 injected conversion of ISNS_MU
 coil current  ~~~~~/‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾\~~~~~~~~~~~~~~~~~~~~~~~~/‾‾‾  (ripple ~0.19 A)
```

### 9.5 The watchdog

```
 WDT_KICK  ‾‾‾‾‾|_____|‾‾‾‾‾|_____|‾‾‾‾‾|_____   toggled every 5 ms:
                 ^ falling edge every 10 ms, inside the 5-20 ms window
 the kick toggles only while ecu_background has run within the last 50 ms
```

**[V]** `ecu.c` (`WDG_TOGGLE_MS`, `ECU_BG_MS`). So a hung main loop stops the
kicks even though the interrupts still run; the supervisor then resets
the chip and GATE_KILL drops the gates **[I]** within the window's upper
edge after the last kick.

### 9.6 Start-up

```
 ignition on (pin 71) -> wake FET closes the main relay -> pins 04/06 powered
 -> rails up, TPS3850 releases RESET after its delay
 -> bootloader on HSI16: checks the application (~40 ms, decisions log 50), jumps
 -> application: pins safe, 170 MHz, ADCs, PWM at 0, stored data, timers, CAN, USB
 -> SysTick starts: first address claim 18EEFF00, then EEC1 every 20 ms
```

**[M]** The whole start-up time, from ignition to the first CAN frame, is
measured at bring-up step 2.

---

## 10. Faults and protection

### 10.1 Layers

Protection is built in layers, so that no single failure, including a
firmware failure, leaves the engine fuelled without control.

| Layer | What it catches | How fast | Reaction | Source **[V]** |
|---|---|---|---|---|
| Hardware: supply | load dump, spikes, reverse battery, negative pulses | µs | TVS clamp, reverse FET blocks, active negative clamp | section 4.1 |
| Hardware: sensor supplies | a shorted sensor wire | µs | that group's tracker limits at 301–520 mA; others unaffected | section 4.3 |
| Hardware: inputs | a harness wire shorted to 40 V | µs | BAV199 clamp + 1 kΩ: 0.4 mA into the pad | section 4.7 |
| Hardware: boost rail | runaway converter | µs | 110 V zener stops it at 105–119.3 V | section 4.11 |
| Hardware: supervisor | 3.3 V out of window; a missed kick | within the window | MCU reset **and** GATE_KILL: every injector, metering and EGR gate off | section 4.4 |
| Hardware: stop switch | pin 25 pressed | 0.86 ms | GATE_KILL; the MCU runs on and latches SHUTDOWN | section 4.4 |
| Chip | HardFault and other CPU faults | at once | `Fault_Handler`: every gate low by register, then the watchdog resets | `startup.c` |
| Chip | a flash double-bit ECC error | at once | counted; the copy being read is blanked (0xFF), so its CRC fails and the other copy is used | `startup.c`, `app_main.c` `read_safe` |
| Chip | a hung main loop | 50 ms | kicks stop, the supervisor resets | `ecu.c` |
| Firmware | overspeed 1650 rpm | on the tooth (≈ 0.6 ms) | SHUTDOWN | `safety.h`, `ecu.c` |
| Firmware | crank sync lost while running | on the tooth | SHUTDOWN | `ecu.c` |
| Firmware | sensor out of range | 100 ms | safe default value; coolant and oil reported after 2 s and the rail after 0.5 s, each stopping the set | `sensors.h` |
| Firmware | 100 V rail above 106 V | 20 ms | boost stopped (BOOST_DIS) and SHUTDOWN, red 520192/0, both latched to the next ignition cycle | `ecu.h`, `ecu.c` |
| Firmware | EGR stall above 5 A | 1.5 s | coast, amber 2791/6; retry after 5 s; off after the third stall until the ignition cycles | `ecu.h`, bring-up step 7 |
| Firmware | valve coil open or over-current | 500 ms | DTC 1347/5 or /6; feedforward on the learned coil resistance | `diag.c`, `ecu.c` |
| Firmware | injector over 26 A | µs | that injection forced off | `board.h`, `inj_hw.c` |
| Firmware | 18 diagnoses with KOEL's timings | per diagnosis | DTC, lamp, and a stop where the DSM sheet says | `diag.h`, `safety.c`; *Work Step 1* §6 |

**Beyond the board.** The DSE4522 takes engine speed only from this ECU.
**An independent overspeed stop** (the DSE's own overspeed shutdown on
its own measurement, or a fuel or air cut-off) must be confirmed before
the first start **[V]** bring-up, "Before the board goes on the engine";
schematic guide §3 ("mandatory").

### 10.2 The safe state of every output

| Output | Firmware's stop (SHUTDOWN) | Hardware's stop (GATE_KILL, reset) |
|---|---|---|
| Injectors | no commands: no injection | gates forced off |
| Metering valve | command "closed": 1.8 A through the coil, no flow **[V]** `ecu.c` (`METER_CLOSED` outside CRANK/RUN) | no current: valve open, but no injection either |
| EGR | coast | coast (EN low) |
| Boost converter | stopped (BOOST_DIS high): a stopped engine carries no 100 V | runs (its DIS/EN is pulled low in copper and the pin is high-impedance in reset); the zener caps it at 105–119.3 V |
| Main relay | held through the after-run, then released | held by the wake FET while the ignition is on |
| Buzzer relay | off | off (the MCU is in reset) |

`Fault_Handler` is a third stop, between the two: it drops every injector,
metering and EGR gate by register and leaves the relays and BOOST_DIS as
they were; the watchdog then resets the chip **[V]** `startup.c`.

**[I]** The stops differ for the metering valve: firmware closes it
actively, hardware can only remove current, which opens it. Both stop
injection, which is what stops the engine. **[V]** The boost rail stays
charged after any stop: TP12 holds close to 100 V for minutes (bring-up).

---

## 11. The full execution sequence

### 11.1 Once, at power-up

**The bootloader** (0x08000000) **[V]** `boot_main.c` header, `build.py`:

1. Runs on the 16 MHz HSI, as reset left it.
2. Reads and clears the "stay" flag in SHARED_RAM, reads the hardware
   revision from the end-of-line record.
3. If `boot_decide` accepts the application's header (magic `0x1A6EC25`,
   `IMG_MAGIC` in `firmware/boot/boot.h`; length; CRC of the image), jumps
   to it with the chip as reset left it, only the watchdog pin touched.
   The check takes about 40 ms (bring-up step 2, decisions log §50).
4. Otherwise it stays: 170 MHz, CAN2 and USB up, serving the service link
   (reprogramming) until a reset request. While it runs, every gate is
   low, the valve off, the main relay not held, and the watchdog fed
   from its main loop and from inside every flash wait.

**The application** **[V]** `startup.c`, `app_main.c` `main()`, in this order:

| # | Step | Why first |
|---|---|---|
| 1 | `Reset_Handler`: `.data` copied, `.bss` zeroed, FPU on, VTOR set | C code needs its variables; the generated code needs the FPU |
| 2 | `pins_safe()` | every gate defined low before anything else can run |
| 3 | `clock_init()` | 170 MHz (or HSI); remembers which, for the LED |
| 4 | `adc_init()`, `meter_init()`, `adc_mu_init()`, `egr_init()` | measurements running, PWM outputs at 0 % |
| 5 | `ecu_init()`, `reset_cause()`, boot info | the core in a known state; why we reset |
| 6 | `load_stored()`, only if `flash_dual_bank()` | the fault memory and the end-of-line trims; on a single-bank chip nothing is loaded **and nothing is ever saved** (the loop clears every save request), so the DBANK option byte matters (section 2.5) |
| 7 | `read_inputs()` | the first input values, before any tick |
| 8 | `timebase_init()`, `inj_hw_init()` | the µs timers; the injector stage armed, gates low |
| 9 | `can_init()` × 2, `usb_init()` | communications |
| 10 | `systick_1ms(PRIO_CORE)` | **last**: the engine logic starts only when everything below it is ready |

### 11.2 The main loop, forever

```c
    for (;;) {
        uint32_t b = core_mask();                       /* sec. 14 item 9: the image copy */
        ecu_background(&io);
        core_unmask(b);
        if (flash_dual_bank())
            storage_step();
        else
            io.nvm_save = io.eol_save = 0;
        usb_task();
        maybe_reset();
    }
```
*(`app_main.c`, as it is.)* `ecu_background` marks the loop alive for the
watchdog and prepares a save; `storage_step` advances one flash job (the
data slot, or the end-of-line record's copy A then B) and returns;
`maybe_reset` performs a requested reset 50 ms after the request, once the
reply has left and no flash write is running (at most 500 ms more), after
stopping the injector stage.

### 11.3 Periodic work

| Every | What **[V]** `app_main.c`, `ecu.c` |
|---|---|
| 1 ms | the whole SysTick task (section 9.3) |
| 5 ms | WDI toggles (if the loop is alive) |
| 20 ms | EEC1; a sample into the trip recorder |
| 500 ms | EFL/P1 |
| 1 s | ET1, IC1, DM1; injector thresholds from VDDA; the hour log |
| 10 s | HOURS |

### 11.4 Event-driven work (interrupts)

| Event | Handler | Priority |
|---|---|---|
| injection start, end, timeout | `TIM5_IRQHandler` | 0 |
| shunt threshold crossed | `ADC1_2_IRQHandler` | 0 |
| crank or cam edge | `TIM2_IRQHandler` | 2 |
| CAN frame received, TX FIFO empty | `FDCAN1_IT0_IRQHandler`, `FDCAN2_IT0_IRQHandler` | 2 |
| USB | `USB_LP_IRQHandler` and others (TinyUSB) | 3 |
| CPU fault, unknown interrupt | `Fault_Handler` | fixed, highest |
| flash ECC | `NMI_Handler` | fixed, highest |

### 11.5 Flowchart

```
            power on (ignition -> main relay)
                        |
                  [bootloader]
            application valid? --no--> serve the service link
                        | yes
                  [Reset_Handler] -> main()
                        |
   pins_safe -> clock -> ADC, PWM at 0 -> core init -> stored data
     -> inputs -> timers -> injector stage -> CAN, USB -> SysTick on
                        |
          +-------------+---------------------------+
          |                                         |
     main loop (thread)                      interrupts
     background (masked)            1 ms: inputs -> engine logic -> outputs -> CAN
     flash job step                 tooth: speed -> checks -> next injection
     USB                            TIM5 / ADC1: gates (priority 0)
     reset if asked                 CAN: frames in, queue out
```

---

## 12. Testing and hardware validation

### 12.1 What has already been tested, without a board

**[V]** the checks named, last run as stated:

| Test | What it proves | Last result |
|---|---|---|
| 28 circuit simulations (`sim/blocks/`) | each circuit block meets its numbers, with tolerances | 7 Dec: all 28 pass (`docs/status.md`) |
| `stm32_pins.py`, `build.py --check`, `check_io.py`, `mcu_pin_table.py --check` | pins, AF numbers, ADC channels, scaling constants, polarities, edges | 17 Dec: all pass (46/46 I/O checks) |
| Unit tests (`firmware/sim`) | the core's behaviour, both builds | 17 Dec: 0 failures (with decisions log §66) |
| Back-to-back | each generated model equals its hand-written C | 17 Dec: largest difference 0 for the governor, every model ok (§66) |
| Engine scenarios (SIL) | 19 scenarios on a simulated engine | 17 Dec: 19/19 (with §66) |
| `verify.sh --boards --matlab` | everything above plus the boards | last recorded passing as a whole on 8 Dec, all 20 steps (`docs/status.md` §9); the rows above are the parts rerun since |

### 12.2 On the bench: the procedure

`prototype/docs/bring-up.md` is the procedure. Its order, and the
expected readings it gives, each with its source:

| Step | Check | Expected | From |
|---|---|---|---|
| 1 | Resistance to ground, unpowered | feeds > 1 kΩ; rails > 100 Ω (climbing); TP12 > 10 kΩ; each CAN pair 120 Ω | circuit values |
| 2 | 13.5 V on pin 04 at 1 A | TP5 5.0 V (< 50 mV ripple); TP7 3.30 V (3.143–3.459 V); TP8–10 ≈ 5.0 V; TP12 99.7 V; BOOST_MON 2.43 V; EN_BOOST < 0.1 V; TP4 ≈ 12.3 V | simulations, sheet notes |
| 2 | Debugger | device ID 0x469 | ST |
| 2 | Firmware `app_standalone.hex` | LED 1 Hz (2 Hz = no crystal); WDT_KICK falling edge every 10 ms; `tick_max_cycles` under about 40 000, for the production chip's sake | `app_main.c`, `ecu.c`; §69 |
| 2 | `boot.hex` + `app_model_signed.hex` | `tick_max_cycles` again; start-up to the first CAN frame, about 40 ms of it the bootloader's check | decisions log §50 |
| 3 | CAN | `18EEFF00`, then `0CF00400` every 20 ms; the tester reads, clears and identifies | `ecu.c`, §52, §57 |
| 3 | Sensors (10 kΩ pot) | divided channels 0–3.07 V for 0–5 V | `sensor_ratiometric.cir` |
| 3 | Battery | VBAT_MON (PB12) 1.04 V at 13.5 V (the firmware reads PA0 instead: section 13, item 4) | 120 k / 10 k |
| 3 | Crank, cam | TP19 falls at each falling zero crossing; TP20 falls when the cam input is grounded | `check_io.py` |
| 4 | EGR feed; direction | TP3 13.5 V; 59 positive opens the valve and the wiper rises | §55 |
| 4 | Injectors (dummy loads, 5 A limit) | 18 A in ≈ 38 µs; off in ≈ 36 µs; rail back before the next cylinder; hold 9–11 A | `injector_boost.cir`, `injector_turnoff.cir` |
| 4b | Metering valve | 1.8 A, TP17 ≈ 1.8 V, duty ≈ 0.48 at 14 V; pulled connector → 1347/5 in ≈ 0.5 s | `actuate.h` |
| 5 | Watchdog kill | stop kicking: every gate drops, GATE_KILL ≈ 12 V | `supervisor.cir` |
| 6 | Wake and relay | ignition alone closes it, also in reset; released ≈ 10 s after ignition off | `main_relay.cir` |
| 6 | Inputs | WIF 2 s → SPN 97; stop switch → shutdown; sync 0–10 V → 0–3.125 V on PB2 | `ecu.h`, dividers |
| 6.7 | Pin 25 with the MCU halted | GATE_KILL ≈ 12 V within 1 ms; ~RESET stays 3.0 V | `stop_kill.cir` |
| 7 | Boost stop, heat, EGR stall | EN 2.1 V; TP12 under 5 V in ≈ 3 s; parts under 100 °C; stall → coast after 1.5 s | `boost_ovp.cir`, `ecu.h` |

**Instruments** (bring-up): bench supply 0–20 V with current limit,
multimeter, 100 MHz scope with a 300 V CAT II probe, ST-LINK V3 or J-Link,
dummy loads, a 12 V relay or 160 Ω 2 W resistor, a USB-CAN adapter
(step 3), a 10 kΩ potentiometer and a signal generator (step 3).

### 12.3 Further checks this guide recommends

**[R]**, none in the bring-up yet:

- **Option bytes:** read `nBOOT0`, `nSWBOOT0` and `DBANK` with
  STM32CubeProgrammer and record them (section 2.5).
- **VDDA:** compare `adc_vdda()` with a meter on VDDA; then each channel
  at three points (low, middle, high) against a meter at the pin.
- **PWM:** 1000.0 Hz on PE1 and PA8/PA9; the ADC trigger in the middle of
  the on-time (scope on PE1 and an ISNS_MU probe).
- **CAN bit time:** 4.0 µs on CAN1, 1.0 µs on CAN2, on the scope.
- **Stack high-water mark** (section 14.2), after an engine run.
- **Crystal fallback:** with Y301 removed (or its pin shorted), the LED
  blinks at 2 Hz and CAN still works.

---

## 13. Firmware to hardware: how they are kept matching

### 13.1 What enforces it

| Mismatch it would catch | Check **[V]** |
|---|---|
| A function on a pin that cannot do it | `prototype/stm32_pins.py`, against ST's XML |
| `board.h` naming another pin, AF or ADC channel than the pin map | `firmware/stm32/build.py --check` |
| A gain, pull-up, polarity or active edge in the firmware that is not the schematic's | `prototype/check_io.py` (46 checks; of twelve deliberate breakages eleven were caught and the twelfth, a resistor the firmware does not read, rightly passed: decisions log §55) |
| This guide's pin table out of date | `prototype/mcu_pin_table.py --check` |
| Generated code not what the models make, or not what the reference C does | `model/` regenerate-and-compare; `run_b2b.sh` |

### 13.2 Mismatches and gaps found while writing this guide

Each is new unless a source is given.

| # | Finding | Kind | What to do |
|---|---|---|---|
| 1 | The schematic guide (§2 table, §4.6) says coolant, charge-air temperature and EGR position use INA592 amplifiers. Since decisions log §33 they are dividers (100k/160k, the NTCs with a 2.49 kΩ pull-up); `check_io.py` confirms the board | document out of date | corrected the same day (decisions log §68) |
| 2 | The layout guide §4 says "SGND_34 and SGND_36 are not ground"; since §33 they are tied to ground by R633/R634 | document out of date | corrected the same day (§68) |
| 3 | With that tie, the INA592 channels no longer reject the drop along the shared return wire (section 4.7) | **[I]** | **[R]** re-simulate `sensor_differential.cir` with the tie; **[M]** the sensors' supply currents |
| 4 | Bring-up step 3.3 checks VBAT_MON (PB12), which the firmware does not read; the firmware's battery is PA0 | procedure gap | **[R]** add PA0 to step 3.3 |
| 5 | No injector fault becomes a DTC (open coil, over-current are counters only) | firmware gap | **[R]** add injector diagnoses |
| 6 | The buzzer relay (pin 69) is never driven; no document says when it should sound | requirement missing | **[M]** KOEL's or Bosch's description of the buzzer |
| 7 | The prototype's MCU is rated to 85 °C | part grade | **[R]** keep the board off the block, or fit the 125 °C grade; **[M]** DS12288 |
| 8 | The STM32 build may fuse a multiply and an add (clang's default); the back-to-back proof is built with `-ffp-contract=off` | recorded, decisions log §54 ("The last bit on the chip"); status, optional | **[R]** add `-ffp-contract=off` to `build.py` |
| 9 | The input thresholds were simulated against the S32K148's, not the STM32G474's | **[M]** | check against DS12288 |
| 10 | Bosch pins 09, 14, 20, 24 (PB2, PD9, PE6, PE0) read or set up but unused; PA1 and the barometer converted but unused; VBAT_MON not converted; WDT_FAULT never read | recorded (§55; status, "functions configured later"; section 3.3) | none until their functions are decided |
| 11 | The TPS3850's window straps are marked *OPEN* | **[M]** | bring-up step 5 confirms the window |
| 12 | Sensor curves for boost pressure, rail pressure and EGR position are assumed | recorded, `sensors.h` | **[M]** Bosch's characteristics, the bring-up's EGR end voltages |
| 13 | PWM frequencies (1 kHz) not settled | recorded, `board.h` | tune on the machine, at or below 25 kHz |
| 14 | `tick_max_cycles`, the stack depth and the start-up time are unmeasured | **[M]** | bring-up step 2, section 14.2 |
| 15 | The production S32K148 has no chip layer | recorded, status | the S32K148 port |

---

## 14. Advanced topics

### 14.1 Memory

**[V]** `build.py`, 17 December build:

| Region | Size | Used by `app_model` |
|---|---|---|
| Flash, application | 464 KiB (0x08008000–0x0807C000) | 52.6 KiB, all in bank 1 as required |
| Flash, bootloader | 32 KiB | to 0x08005D50 (23.3 KiB); its RAM 24.1 KiB, given back when it jumps |
| RAM (SRAM1 + SRAM2) | 96 KiB less 32 bytes | 48.6 KiB static (`.data` + `.bss`) |
| CCM SRAM | 32 KiB | unused |
| Heap | — | none: nothing calls `malloc` **[V]** |

The stack starts at the top of RAM (`_estack` = 0x20018000) and grows
down towards the end of `.bss` (0x2000C394), leaving 47.1 KiB. There is no guard between them **[V]** the
linker script in `build.py`.

**Calibration is compiled in** (Simulink's inlined parameters): changing
a calibration means rebuilding and reflashing **[V]** decisions log; right
for a prototype.

### 14.2 The stack

The deepest stack is the main loop's frame plus one interrupt frame at
each priority level that can nest: USB (3), then tick, tooth or CAN (2),
then injection (0), then a fault. Each Cortex-M4F exception frame is 32
bytes, or 104 with the floating-point registers, which every handler here
uses **[I]** Arm's exception model. **[M]** The real depth has never been
measured. **[R]** Fill the stack with a pattern at start-up and read
the high-water mark after an engine run.

### 14.3 Interrupt priorities

**[V]** `board.h`, `hw.h`. The STM32G4 has 4 priority bits; a lower number
is more urgent.

| Level | Sources | May interrupt |
|---|---|---|
| 0 `PRIO_INJ` | TIM5, ADC1 (injector) | everything below |
| 2 `PRIO_CORE` | SysTick, TIM2, FDCAN1, FDCAN2 | USB, the main loop |
| 3 `PRIO_USB` | USB | the main loop |
| thread | main loop | — |

`core_mask()` raises BASEPRI to level 2: it holds off the tick, the
tooth, CAN and USB, **but never the injectors**. `irq_save()` sets PRIMASK
and holds off everything; it is used only for the few cycles in which
injection commands are handed over.

### 14.4 Shared data and race conditions

| Shared between | Danger | How it is handled **[V]** |
|---|---|---|
| tick, tooth and CAN handlers, all on `ecu_io` | one half-updating what another reads | they share level 2, so none interrupts another |
| main loop and the core | a save copying the record while the tick changes it | `ecu_background` runs under `core_mask()` |
| core and injector stage | a command read half-written | each command carries a sequence number; `inj_hw_sync` copies the changed ones with all interrupts off, for a few cycles |
| USB interrupt and USB task | the ring buffer | one producer, one consumer, a memory barrier (`__DMB`) before the index moves |
| flash writes and running code | a stall while writing | data in bank 2, code in bank 1 |
| the 32-bit µs clock | wrap after 71.6 minutes | signed differences, `(int32_t)(a - b)`; a compare already due is set pending at once |
| chip layer and core, saves | a slot rewritten while the host is still writing it | the `nvm_save` / `eol_save` flags: the core sets, the host clears when done |

**Atomic operations.** On the Cortex-M4 an aligned 32-bit load or store
(an `int`, a pointer, a `float`) is indivisible; anything larger is made
safe by the priority scheme above, not by atomic instructions **[I]**.

### 14.5 Floating point or fixed point

The FPU does single precision in hardware. All engine arithmetic is
`float`; the generated code is checked to contain no `double` (which
would run in slow software) **[V]** decisions log §64, §66. Times and counts
stay integers: the µs timers, the ADC counts, the injector thresholds.
**[I]** Single precision has 24 bits of mantissa: 1500 rpm is held to
about 0.0001 rpm, far below anything that matters.

### 14.6 CPU load

**[I]** Budget per 1 ms tick: 170 000 cycles here, 80 000 on the production
S32K148 at 80 MHz; hold `tick_max_cycles` under about 40 000 (section 9.3).
The tooth handler runs about
1450 times a second at 1500 rpm, the injector handlers a few times per
injection. **[M]** No load has been measured; `tick_max_cycles` (the
longest tick seen, in cycles) is the first number to read on the bench.

### 14.7 Noise immunity

- **Analog:** the 22 nF RC (1175 Hz), clamps, 16× oversampling, the
  ferrite-fed VDDA and VREF+, VDDA measured from VREFINT.
- **Crank and cam:** the capture filter needs 8 equal samples at
  170 MHz (≈ 47 ns); the decoder drops a period shorter than half the
  previous tooth's, silently (`crank.c`); the comparator's ±198 mV hysteresis.
- **Switches:** a 15 ms RC; the firmware then waits 2 s for water in
  fuel and 500 ms for ignition off.
- **Sensors:** 100 ms before a range fault is declared.

### 14.8 Robustness summary

Safe pins at reset (analog mode, no gate on a pulled pin); every output
written low before it is an output; a fault handler that drops the gates
by register; ECC errors counted and stored records checked by CRC, two
copies each; CAN rejoins after bus-off; the clock falls back to HSI; a
hung loop stops the watchdog; the hardware kill works with the MCU dead.

### 14.9 Functional safety

**[V]** No project document names a functional-safety standard (ISO 26262,
IEC 61508), and none is claimed. **[I]** The
design uses that discipline's usual techniques: a defined safe state, an
independent shutdown path that needs no software (GATE_KILL), a windowed
watchdog, diagnostics with defined reactions, and the requirement for an
independent overspeed stop. **[R]** Before commercial use: a written hazard
analysis (overspeed is the main hazard), and the MATLAB code regenerated
under a commercial licence (the current one is academic) **[V]** status.

### 14.10 Implemented and recommended

| Topic | Implemented **[V]** | Recommended **[R]** |
|---|---|---|
| Watchdog | external windowed TPS3850, kicked only while the loop is alive | confirm the window (straps *OPEN*) |
| Safe outputs | GATE_KILL, `pins_safe`, `Fault_Handler` | repeat the kill test at every service |
| Stack | top of RAM, ~47 KiB free | measure the high-water mark; consider a guard |
| CPU load | `tick_max_cycles` recorded | measure on both builds; under about 40 000 cycles for the 80 MHz production chip |
| Arithmetic | single precision, no `double` | `-ffp-contract=off` on the chip build |
| Diagnostics | 18 diagnoses, sensor ranges, valve, EGR | injector open and over-current as DTCs |
| Temperature | 85 °C part on the prototype | the 125 °C grade for engine runs |
| Overspeed | firmware trip at 1650 rpm on the tooth | an independent stop, confirmed before the first start |

---

## 15. Final learning and documentation

Parts A to M gather the guide for revision, a handover or a talk. Each
points back to the section that explains and sources it; the labels
there apply here.

### A. System architecture

```
 battery 12 V
   | ignition (pin 71) -> wake FET -> main relay -> pin 04 (logic + injectors), pin 06 (EGR)
   v
 protection: 2 LC stages, F101 5 A, SMCJ43CA, reverse FET, negative clamp   (4.1, 4.2)
   |
   +-> LM5164 buck 5 V -> TLV76733 3.3 V -> STM32G474VET6, 170 MHz Cortex-M4F
   +-> 3 x TPS7B4253 trackers -> 5 V sensor groups A, B, C               (4.3)
   +-> TPS40210 boost -> 100 V rail for the injector peaks                (4.11)
   TPS3850 supervisor -> NRST and GATE_KILL: every protected gate off     (4.4)

 in:   crank VR -> zero-crossing comparator -> PD4 (TIM2 CH2)            (4.9)
       cam Hall -> pull-up, divider -> PD7 (TIM2 CH3)                     (4.10)
       6 engine sensors -> dividers or INA592 -> ADC2                    (4.7)
       8 switches -> transistor stages -> GPIO                            (4.8)
 out:  3 injectors: 18 A peak from 100 V, 9-11 A hold from the battery;
       gates by GPIO at priority 0, current by ADC1's watchdogs          (4.11, 7.1)
       metering valve: PE1, TIM20 CH4, 1 kHz, 0-1.8 A                     (4.12, 7.2)
       EGR bridge: PA8/PA9, TIM1, 1 kHz, sign-magnitude                   (4.13, 7.3)
       main relay PD5, buzzer relay PD15, boost stop PD14                (4.14, 7.4)
 links: FDCAN1 J1939 250 kbit/s -> DSE4522; FDCAN2 1 Mbit/s -> tester; USB CDC  (8)
```

**Software:** the chip layer (`firmware/stm32/`) owns every register; the
engine logic (`firmware/core/` with 27 Simulink-generated models from
`firmware/gen/` in the flashed `app_model` build) sees only `ecu_io`
(section 5). The injector stage is hand-written and runs at the highest
priority.

### B. Pin table

The full 100-row table is section 3.1, generated by
`prototype/mcu_pin_table.py` and checked against ST's data, the pin map
and `board.h`: **56 signals, 14 supply pins, NRST, BOOT0 and 28 unused
pins.** The pins to remember:

| Pin | Name | Job | Why this pin |
|---|---|---|---|
| 86 | PD4 | crank, TIM2 CH2 capture | a 32-bit timer's capture input |
| 89 | PD7 | cam, TIM2 CH3 capture | the same timer, so both share one time base |
| 65–68, 1, 2, 19 | PC6–PC9, PE2, PE3, PF2 | injector gates | plain GPIO switched by register at priority 0 |
| 22, 25 | PA2, PA3 | injector currents, ADC1 IN3/IN4 | ADC1 alone, for its watchdogs |
| 28 | PA6 | metering current, ADC2 IN3 (injected) | triggered by TIM20 mid on-time |
| 98 | PE1 | metering PWM, TIM20 CH4 | a timer whose TRGO can trigger ADC2 |
| 69, 70, 71 | PA8, PA9, PA10 | EGR PWM (TIM1 CH1/CH2), EGR_EN | one timer for both legs |
| 20 | PA0 | battery, ADC2 IN1 | |
| 33 | PB1 | sensor 5 V, ADC3 IN1 | the ratiometric reference |
| 80 | PC11 | watchdog kick | |
| 82, 83 / 92, 93 | PD0, PD1 / PB5, PB6 | FDCAN1 / FDCAN2 | the controllers' fixed pins (AF9) |
| 72, 73 | PA11, PA12 | USB | the USB peripheral's fixed pins |
| 76, 77 | PA13, PA14 | SWD | the debug port, never reused |


### C. Circuits

| Circuit | Section | Key parts | The number that matters | Bench step |
|---|---|---|---|---|
| Battery input | 4.1 | SMCJ43CA, SQM120P10, F101 5 A, TLV3201 clamp | pulse 2a clamped at 73.3 V; every part rated above it | 1, 2 |
| Feeds 04, 06 | 4.2 | per-feed TVS, FET, LC with 0.68 Ω dampers | stable only with PWM at or below 25 kHz | 2, 4 |
| Rails | 4.3 | LM5164 400 kHz, TLV76733, 3 × TPS7B4253, TPS48110 | 3V3_MCU 3.143–3.459 V | 2 |
| Supervisor and kill | 4.4 | TPS3850G33, Q301, 47 kΩ, BZX84-C12-Q | GATE_KILL ≈ 12 V; gates off in 23 ns | 5, 6.7 |
| MCU support | 4.5 | 8 MHz crystal with 12 pF, USB-C data only, SWD | LED 1 Hz (2 Hz: no crystal) | 2 |
| Battery sense | 4.6 | 120 k / 10 k | 1.038 V at 13.5 V | 3.3 (PB12); PA0 recommended |
| Analog inputs | 4.7 | 10k/16k; 2.49 kΩ NTC pull-up; INA592 ½; 22 nF + BAV199 + 1 kΩ | 0.5–4.5 V becomes 0.31–2.77 V | 3.2 |
| Switch inputs | 4.8 | PMBT3904, 3.0 V zener, 4.7 µF | 15 ms debounce; active-high inputs inverted at the pad | 6 |
| Crank | 4.9 | TLV3201-Q1 zero-crossing, ±198 mV | edges from 58 rpm | 3.4 |
| Cam | 4.10 | 10 kΩ pull-up, 10k/16k | high 3.08 V, low ≤ 0.31 V | 3.4 |
| Injectors | 4.11 | TPS40210, AUIRS2181, SQM85N15, 5 mΩ + INA181 | 18 A in 38 µs | 4 |
| Metering valve | 4.12 | Q501, D501, 50 mΩ + INA181 ×20 | 1.8 A closes it; sampled mid on-time | 4b |
| EGR bridge | 4.13 | Q503–Q506, AUIRS2184, 20 mΩ | coast after 5 A for 1.5 s | 4, 7 |
| Relays | 4.14 | wake FET, AHCT buffer, SMAJ48CA | ignition alone closes the main relay | 6 |
| CAN | 4.15 | TCAN1042HGV-Q1, split 60 + 60 Ω, 4.7 nF | 120 Ω across each pair | 1, 3.1 |
| Board | 4.16 | 4 layers, one solid ground plane | 18 A track 5.35 mm on 2 oz | — |

### D. Firmware

| Entry point | Called from | Every | Does |
|---|---|---|---|
| `main` | reset | once | safe pins, clock, ADCs, PWM at 0, core, stored data, timers, CAN, USB, then SysTick (11.1) |
| `ecu_tick_1ms` | `SysTick_Handler`, priority 2 | 1 ms | sensors, states, governor, rail, valve, EGR, diagnoses, CAN out (9.3) |
| `ecu_crank_edge`, `ecu_cam_edge` | `TIM2_IRQHandler`, priority 2 | each tooth | speed, sync, overspeed, the next injection (F below) |
| `ecu_can_rx`, `ecu_can2_rx` | FDCAN interrupts, priority 2 | each frame | J1939 requests; the service link |
| injector stage | `TIM5_IRQHandler`, `ADC1_2_IRQHandler`, priority 0 | each injection | gates on time and on current (7.1) |
| `ecu_background` | main loop, under `core_mask` | continuously | proves the loop is alive; prepares saves (11.2) |

### E. Calculations, collected

| Quantity | Working | Result | Section |
|---|---|---|---|
| Crystal load capacitors | 2 × (10 − 4) pF | 12 pF | 2.3 |
| System clock | 8 MHz / 2 × 85 / 2 | 170 MHz | 2.3 |
| Battery at the pin | 13.5 × 10 / 130 | 1.038 V, 1289 counts | 4.6 |
| Ratiometric gain | 16 / 26 | 0.615: 4.5 V → 2.77 V | 4.7 |
| Coolant at 90 °C | NTC with 2.49 kΩ, then × 0.615 | 0.444 V, 0.273 V, 339 counts | 6.6 |
| Rail at 1000 bar | sensor 2.722 V × 0.615 | 1.675 V, 2079 counts | 6.5 |
| Oil at 300 kPa | 1.70 V × ½ | 0.85 V, 1055 counts; J1939 75 | 6.8 |
| Boost-rail monitor | 24.9 k / (2 × 499 k + 24.9 k) | 0.0243: 2.43 V at 100 V | 4.11 |
| Switch debounce | (10 k ∥ 4.7 k) × 4.7 µF | 15 ms | 4.8 |
| Crank tooth at 1500 rpm | 40 ms per turn / 60 | 666.7 µs; gap 2000 µs | 6.2, 9.1 |
| Injection spacing | 720° / 3 = 240° at 1500 rpm | 26.67 ms | 9.1 |
| Metering PWM | 170 MHz / 3 / 56 666 | 1000.01 Hz | 7.2 |
| Valve closed, 14 V | 1.8 A × 3.75 Ω / 14 V | duty 0.482; CCR4 27 313; CCR1 13 656 | 7.2 |
| Injector peak threshold | 18 A × 0.1 V/A / 3.30 V × 4095 | 2234 counts | 7.1 |
| CAN bit, J1939 | 17 / 170 MHz × 40 tq | 4.0 µs; sample point 35/40 = 87.5 % | 8.2 |
| EEC1 at 1500 rpm | 1500 / 0.125 | 12 000 = 0x2EE0 | 8.4 |
| Bus load of EEC1 | 128 bits × 50 / 250 000 | 2.6 % | 8.4 |
| Tick budget | 170 MHz × 1 ms; production 80 MHz × 1 ms | 170 000 cycles; 80 000; target under 40 000 | 9.3 |
| Stack room | 0x20018000 − 0x2000C394 | 47.1 KiB | 14.1 |
| Float step at 1500 | 2⁻¹³ | 0.000122 rpm | 14.5 |

### F. Flowchart: one crank tooth

The power-up and loop flowchart is section 11.5. This is the path of one
tooth, the most time-critical code above the injector stage **[V]** `ecu.c`
`ecu_crank_edge`, `app_main.c`, `inj_hw.c`:

```
 falling edge on PD4 -> TIM2 captures the us count -> TIM2_IRQHandler (priority 2)
   |
 ecu_crank_edge(t):
   engine marked "turning"
   OFF? ------------------------------------------> return
   WAIT? -> CRANK
   crank_edge: period, gap search; a period under half the last one is dropped
   a new tooth fault while RUN? -> trip: SHUTDOWN (this edge's rpm is not used)
   a tooth fault while CRANK? -> resynchronise
   rpm; synced?
   check: overspeed (1650 rpm), ignition, stop switch -> trip if any
   CRANK, and the mode logic accepts (phased, speed)? -> RUN, governor reset at 30 mg
   CRANK or RUN, and phased? -> next injection: start angle, duration, new sequence number
   |
 inj_hw_sync: changed commands copied to the injector stage, interrupts off for a few cycles
   |
 TIM5 compare (priority 0): gates on -> ADC1 sees 18 A -> hold 9-11 A -> end time -> gates off
```

### G. Communication

| Link | Pins | Rate | Carries | Section |
|---|---|---|---|---|
| FDCAN1, J1939 | 55 / 77 | 250 kbit/s, 29-bit | address claim; EEC1 20 ms; EFL/P1 500 ms; ET1, IC1, DM1 1 s; HOURS 10 s; DM2, DM4 on request | 8.4 |
| FDCAN2, service | 87 / 86 | 1 Mbit/s, 11-bit | UDS on 0x7E0/0x7E8: faults, clear, identification, reset, reprogramming | 8.5 |
| USB CDC | USB-C J302 | full speed | the same service protocol (prototype only) | 8.5 |

### H. Test procedure, in order

1. **At the desk:** `./verify.sh --boards --matlab` (every check in
   section 12.1), and `prototype/mcu_pin_table.py --check`.
2. **Bring-up steps 1–7** (`prototype/docs/bring-up.md`), in order, with
   the expected readings of section 12.2. Stop at any reading out of range.
3. **The extra checks** of section 12.3: option bytes, VDDA and the ADC
   against a meter, PWM frequency and sample point, CAN bit time, the
   stack, the crystal fallback; and PA0 in step 3.3.
4. **Record** `tick_max_cycles` on both builds and the start-up time.
5. **Before the engine** (bring-up's last section): conformal coating,
   heat, and **an independent overspeed stop confirmed**. On the engine,
   once: the crank edge's direction (section 4.9) and the EGR's (step 4).
6. **Record** every reading in `docs/status.md` with the date and the
   board's serial number.

### I. Observations and issues

The full list, with sources, is section 13.2. In order of what they could
cost:

1. **An independent overspeed stop** must exist before the first start:
   the DSE4522 has no speed pickup of its own (section 10.1).
2. **The prototype's MCU is an 85 °C part** (section 2.1).
3. **Nothing is saved if DBANK is clear:** read the option bytes (2.5, 11.1).
4. **No injector diagnosis reaches the operator** (7.1).
5. **The return-wire drop** on the two INA592 channels is no longer
   rejected (4.7).
6. **The bring-up checks PB12 where the firmware reads PA0** (4.6).
7. **Unmeasured:** `tick_max_cycles`, the stack, the start-up time, the
   STM32's input thresholds (9.3, 14.2, 9.6, 13.2).
8. **The chip build may fuse multiply-adds** where the proof does not (13.2, item 8).
9. **Undefined functions:** the buzzer, sync, diagnosis request, two
   inputs (3.3).

### J. Twenty technical questions

**1. Why a zero-crossing comparator for the crank sensor, not a threshold?**
The sensor's voltage grows with speed: about 0.5 V at 150 rpm and 45 V at
1500 rpm. A fixed threshold that works at speed misses cranking. The zero
crossing does not depend on amplitude and is where the signal is
steepest, so the timing jitter is smallest. With ±198 mV hysteresis it
works from 58 rpm (4.9).

**2. Why 32-bit timers for crank and injection?**
At 1 µs per count a 16-bit counter wraps every 65.5 ms, shorter than a
slow cranking tooth. TIM2 and TIM5 are 32-bit: they wrap after 71.6
minutes, and every difference is taken as `(int32_t)(a - b)`, which is
right across the wrap (2.2, 14.4).

**3. How is the injector's peak phase ended?**
ADC1 converts the bank's shunt continuously; analog watchdog 1 is set at
2234 counts (18 A at 3.30 V). Its interrupt, at priority 0, switches the
gates from the boost high side to the battery high side by one register
write per port. If 18 A is not reached in 60 µs, the injection ends (7.1).

**4. Why are the injector thresholds recalculated every second?**
An ADC count is a fraction of VDDA. VDDA is measured from VREFINT
(3.0 V × VREFINT_CAL / reading), so the counts for 18, 9, 11 and 26 A are
recomputed from it once a second, between injections (6.1, 7.1).

**5. Why is the metering current sampled in the middle of the on-time?**
The shunt sits in Q501's source and carries current only while Q501 is
on. During that time the current ramps linearly, so its middle value is
its average. TIM20's CC1 at half of CCR4 sends TRGO to start ADC2's
injected conversion there (4.12, 9.4).

**6. Why does the ECU drive 1.8 A into the metering valve when the engine is stopped?**
The valve is normally open: no current means full flow. 1.8 A closes it,
so with the ignition on and the engine stopped no fuel is let into the
rail. Outside CRANK and RUN the command is `METER_CLOSED` (4.12, 10.2).

**7. The interrupts still run but the main loop has hung. What happens?**
The watchdog pin toggles only if `ecu_background` ran within the last
50 ms. Without it the kicks stop, the TPS3850 resets the MCU and raises
GATE_KILL, and every protected gate turns off (9.5).

**8. How is injection stopped if the MCU is dead?**
In hardware. RESET low turns Q301 off, the 47 kΩ pulls GATE_KILL to the
12 V zener, and the kill FETs short every injector, metering and EGR gate
to its source in about 23 ns. No firmware is in that path (4.4).

**9. Why 4.7 µF on the switch inputs?**
With 10 kΩ ∥ 4.7 kΩ it gives a 15 ms time constant, longer than contact
bounce, so one press is one edge. The first 100 nF design let a bounce
through as two edges in simulation (4.8).

**10. Why do the active-high inputs read inverted?**
The input drives an NPN transistor whose collector, pulled up to 3.3 V,
is the pad. Input high turns it on and pulls the pad low, so the firmware
reads `!pin_get` (4.8).

**11. What is the ratiometric correction?**
The sensors' outputs are proportional to their 5 V supply. The firmware
multiplies each reading by 5 / v_5v, where v_5v is measured on PB1. The
trackers follow 5V_MAIN within 4 mV, so one measurement serves all three
groups. A v_5v outside 4.5–5.5 V is ignored and 5 V is used (4.3, 6.1).

**12. How does the firmware know VDDA?**
From VREFINT, whose factory reading `VREFINT_CAL` was taken at 3.000 V:
VDDA = 3.0 × VREFINT_CAL / raw. A result outside 3.1–3.5 V is treated as
a bad reading and 3.30 V is used (`adc.c`).

**13. How are faults saved without stopping the engine code?**
The data lives in flash bank 2 and the code runs from bank 1, so a write
does not stall the CPU. The main loop advances the write one step at a
time; there are two slots and two end-of-line copies, each with a CRC.
This needs the dual-bank mode (DBANK) (2.5, 11.2).

**14. Why is the J1939 sample point 87.5 %?**
J1939-11 asks for it: late in the bit, after the bus has settled on a
long cable. 40 quanta of 100 ns, the sample after 35 (8.2).

**15. How are the tick and the crank interrupt kept from corrupting each other's data?**
Both run at priority 2, so neither interrupts the other. Injection
commands carry a sequence number and are copied to the injector stage
with interrupts off for a few cycles. The main loop's work on shared data
runs with BASEPRI raised to level 2 (14.4).

**16. What happens after a watchdog reset?**
The bootloader runs first on the 16 MHz HSI, checks the application's
header and CRC (about 40 ms) and jumps. `main` brings everything up in
order, `reset_cause` returns 1 (a pin reset, because the TPS3850 resets
through NRST) and the core counts it in the stored record (2.4, 11.1).

**17. Why does the ECU hold its own relay after the ignition is off?**
To finish the after-run: the engine must stop and the fault memory must
be written before the board loses power. The relay is released when both
are done, or after 60 s at most (7.4).

**18. Why is the boost converter stopped in SHUTDOWN?**
A stopped engine should not carry 100 V on its board. The same output,
BOOST_DIS, also stops the converter and shuts the engine down if the
rail stays above 106 V for 20 ms (4.11, 7.4).

**19. What limits the PWM frequency?**
The feed filters stay stable only with the PWM at or below 25 kHz. At
1 kHz the valve coil (about 3 ms time constant) carries a 0.19 A ripple
and follows the average; at 100 Hz the valve would follow the pulses
(4.2, 4.12).

**20. What does the firmware do with a broken sensor wire?**
The pin voltage leaves 0.2–4.8 V (coolant 0.1 V). After 100 ms the
reading is replaced by a safe default (coolant 90 °C, oil 300 kPa, rail
1000 bar) and a range fault is raised; coolant and oil sensor faults stop
the set after 2 s, rail after 0.5 s (6.1, 10.1).

### K. Fifteen interview questions

General answers, each tied to an example in this ECU.

**1. Microcontroller or microprocessor?** A microcontroller has its
memory and peripherals on the chip and runs one program from its own
flash; a microprocessor needs external memory and usually an operating
system. Here a single STM32G474 reads the sensors, times the injections
and talks CAN, with no operating system.

**2. What do BASEPRI and PRIMASK do?** PRIMASK blocks every maskable
interrupt; BASEPRI blocks only those at or below a priority. This ECU uses
BASEPRI for long sections (the main loop's work, at level 2, so injection
still runs) and PRIMASK only for a few cycles (14.3).

**3. What does `volatile` mean?** That a variable can change outside the
code the compiler sees, so every access must really read or write memory.
`ms` and `tick_max_cycles` in `app_main.c` are volatile because the SysTick
interrupt writes them.

**4. What is a windowed watchdog?** One that resets the chip if it is
kicked too late **or too early**, so a program stuck in a fast loop that
still kicks is caught. Here the external TPS3850 expects a falling edge
every 5–20 ms and gets one every 10 ms (9.5).

**5. How do you debounce a switch?** In hardware with an RC longer than
the bounce, in software by requiring a stable level for a time, or both.
Here a 15 ms RC on every input, and the firmware waits 2 s more for water
in fuel and 500 ms for ignition off (4.8).

**6. How do you measure worst-case execution time?** With a cycle
counter around the code, keeping the maximum. The tick here records its
longest run in `tick_max_cycles` from the DWT counter, read with a
debugger (9.3).

**7. Why use DMA with an ADC?** So the conversions land in memory without
the CPU. ADC2 scans 12 channels and ADC3 three into RAM continuously; the
tick only reads the latest values (1.1).

**8. How does CAN arbitration work?** Every node sends its identifier
bit by bit; a dominant 0 overwrites a recessive 1, and a node that reads
back a 0 it did not send stops. The lowest identifier wins without a
collision. EEC1 (priority 3, `0CF00400`) wins over our priority-6 frames
(`18...`).

**9. What are PGN, SPN and FMI?** In J1939 a PGN names a message (EEC1 is
61444), an SPN names a value (engine speed is 190) and an FMI says how a
value failed (2: erratic). A DTC is an SPN with its FMI (8.4).

**10. Floating point on a Cortex-M4F: what to watch?** The FPU does only
single precision; a `double` runs in slow software, so constants need the
`f` suffix and generated code is checked for `double`. Fused multiply-add
can change the last bit: here the proof uses `-ffp-contract=off` and the
chip build should too (14.5, 13.2).

**11. How do you make flash storage survive a power cut?** Two copies,
each with a CRC and a sequence number, written alternately; on start,
take the valid copy with the higher number (`nvm.c` `nvm_pick`).
Here an ECC error while reading blanks that copy so its CRC fails (11.1,
14.8).

**12. What does a bootloader decide at reset?** Whether a valid
application is present (header, length, CRC) and whether it was asked to
stay. Here it then jumps, or serves the service link for reprogramming
(11.1).

**13. How do you test firmware without hardware?** Unit tests on a PC,
software-in-the-loop against a simulated engine, and back-to-back tests
of generated code against a reference. All three run here (12.1).

**14. What is a safe state?** The output state in which the machine is
safe whatever else fails, reached by several independent paths. Here: no
injection, by firmware, by the fault handler and by GATE_KILL (10.2).

**15. How do you choose a pin for a function?** From the chip's
alternate-function table: timers, CAN and USB sit on fixed pins, ADC
channels on fixed pins per ADC. Here every choice is checked against ST's
own pin data by script (2.7, 13.1).

### L. Presentation text

**1. The ECU's microcontroller.** A replacement for the Bosch MD1CS162 on
a KOEL 25 kVA genset. Prototype on an STM32G474VET6: Cortex-M4F at
170 MHz, 512 KiB flash, five ADCs; two of its CAN controllers are used.

**2. What it must do.** Time each crank tooth to the microsecond; fire
three injectors at 18 A peaks from a 100 V rail; hold the rail pressure
with a 1 kHz valve; talk J1939 to the DSE4522.

**3. The electrical side.** A battery input whose spikes are clamped at 73.3 V; 5 V and
3.3 V rails; three tracked 5 V sensor supplies; front ends that survive
40 V on any wire.

**4. Safety without software.** The TPS3850 supervisor and GATE_KILL turn
every injector, valve and EGR gate off in 23 ns if the MCU stops.

**5. The firmware.** A chip layer, an engine core and 27 Simulink-generated
models, joined by one structure, `ecu_io`. Injection at priority 0; the
1 ms tick, the crank tooth and CAN at priority 2; USB at 3.

**6. Measuring well.** VDDA from VREFINT, ratiometric correction, 16×
oversampling, the valve current sampled mid-pulse.

**7. The genset link.** EEC1 every 20 ms; temperatures and pressures; DM1
faults; a UDS service link for KOEL's tester.

**8. How it is proven.** Pins checked against ST's data; 46 I/O checks
against the schematic; unit tests, engine scenarios and back-to-back
tests of the generated code.

**9. What is still open.** The board is not built. Execution time, stack
depth, temperature grade, the option bytes, an injector DTC and an
independent overspeed stop are the open items.

**10. Next.** Build and bring up the prototype; then the S32K148 port for
production.

### M. Glossary

| Term | Meaning |
|---|---|
| AF | Alternate function: which peripheral a pin connects to (AF9 = FDCAN here) |
| ADC | Analog-to-digital converter: 0–3.3 V to 0–4095 |
| AWD | ADC analog watchdog: an interrupt when a conversion crosses a threshold |
| b2b | Back-to-back test: generated code against its hand-written reference |
| BAM | Broadcast announce message: J1939's way to send more than 8 bytes |
| BASEPRI | Cortex-M register that masks interrupts at or below a priority |
| CCR | Capture/compare register of a timer: sets a PWM's on-time |
| CDC | USB communications device class: a serial port |
| DBANK | Option bit that splits the flash into two banks |
| DM1 | J1939 message of active faults |
| DMA | Direct memory access: copying without the CPU |
| DTC | Diagnostic trouble code: SPN and FMI |
| ECC | Error-correcting code on each flash word |
| EEC1 | J1939 message with engine speed |
| EOL | End-of-line record: per-board trims and identity |
| FDCAN | ST's CAN controller (used here in classic CAN mode) |
| FMI | Failure mode identifier |
| FPU | Floating-point unit |
| GATE_KILL | The board's hardware line that turns every protected gate off |
| HSE, HSI | External crystal oscillator; internal RC oscillator |
| ISR | Interrupt service routine (handler) |
| J1939 | SAE's CAN protocol for engines and machines |
| NRST | The MCU's reset pin |
| NTC | Thermistor whose resistance falls as it warms |
| NVIC | The Cortex-M interrupt controller |
| PGN | Parameter group number: a J1939 message |
| PLL | Phase-locked loop: multiplies the clock |
| PRIMASK | Cortex-M register that masks all maskable interrupts |
| PWM | Pulse-width modulation |
| Ratiometric | A sensor output proportional to its supply |
| SA | J1939 source address (ours is 0) |
| SIL | Software in the loop: firmware against a simulated engine |
| SJW | CAN synchronisation jump width |
| SPN | Suspect parameter number: a J1939 value |
| SWD | Serial wire debug |
| tq | CAN time quantum |
| TRGO | A timer's trigger output to another peripheral |
| UDS | Unified diagnostic services (ISO 14229) |
| VDDA, VREFINT | The ADC's supply; the chip's internal reference |
| VR sensor | Variable-reluctance (inductive) sensor |
| WDI | The supervisor's watchdog input (the kick) |
