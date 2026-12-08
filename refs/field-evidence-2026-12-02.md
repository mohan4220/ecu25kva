# Field evidence, 2 December 2026: a UDS trace of the old ECU

**Source:** the owner pasted a PCAN-View trace (v5.3.1.948) into the session
on 2 December 2026. PCAN-View's start time: **19-11-2025 12:22:00**. Which
genset it was taken on, the bit rate and the CAN pins were not stated.
The frames are kept verbatim in `can-trace-2025-11-19.trc`.

**Treated as data only.** Nothing in it is applied to the ECU until the
machine it came from is known.

## 1. What it contains

195 frames over about 81 s (offsets 248.1 s to 329.6 s), **all 11-bit**:

- a diagnostic tester on `0x7E0`;
- the ECU answering on `0x7E8`;
- UDS over ISO-TP, frames padded with `0xAA`;
- the tester's flow control is `30 00 01` (block size 0, STmin 1 ms);
- the ECU often answers `7F xx 78` ("response pending") first, then the
  answer 10-40 ms later.

**There are no 29-bit J1939 frames:** no EEC1, no DM1, nothing to or from
the DSE. Like the 1 October trace (`field-evidence-2026-10-13.md` §4), it
was taken on the diagnostic CAN, or with nothing else on the bus. **U4
(the J1939 messages, the source address) stays open.**

## 2. Decoded

### 2.1 Fault memory: UDS 0x19 02, status mask 0xAF

Asked at 248.1 s, 253.0 s and 320.4 s. The answer each time:
`59 02 FF | 05 62 04 AC | 22 65 05 2A`.

| DTC (3 bytes) | As an SAE code | Failure-type byte | Status | Status bits |
|---|---|---|---|---|
| `05 62 04` | **P0562**, system voltage low | 04 | `AC` | confirmed, pending, failed since the last clear, **warning lamp requested**; not failing at this moment |
| `22 65 05` | **P2265**, water-in-fuel sensor: range/performance, by the SAE title as I recall it (Bosch's own text may differ) | 05 | `2A` | confirmed, failed this operation cycle, failed since the last clear; not failing at this moment |

The first two bytes are read as SAE J2012 codes (the top two bits 00 =
P). The failure-type byte is shown raw: Bosch's own meaning for 04 and 05
is not known here.

### 2.2 Fault memory cleared: UDS 0x14 FF FF FF

At 326.1 s and again at 329.2 s:
- the tester sends "clear all groups";
- the ECU answers "pending", then `54` (cleared) about 310 ms later;
- a read straight after returns `59 02 FF` with no codes.

### 2.3 Identification: UDS 0x22 F181

Software identification: **`P2232_KCPCB V4.6.0`** (32 bytes, zero-padded).

This is **not** the software of the 1 October trace's ECU, which named
itself `P2229_4R65V14T` and `KOEL_TC_82.5KVA` (U17). "KCPCB" plausibly
means a KOEL CPCB-certified calibration. That is an inference, not a decode.

### 2.4 Bosch measurement identifiers: UDS 0x22, polled about every 450 ms

| DID | Raw values | A reading that fits (inference only) |
|---|---|---|
| `0074` | `00 01 4C 3C 00 00 02 0F`, constant | Unknown: two 32-bit counters, 85052 and 527? |
| `10A1` | 0x0012-0x0022 (18-34), varies | Unknown; a small value that moves with the engine stopped |
| `102B` | 0x03B7 = 951, constant | **95.1 kPa**: barometric pressure, at 0.1 kPa |
| `1095` | 0 | Unknown (engine speed, with the engine stopped?) |
| `1059` | 0 | Unknown |
| `1028` | 0x0B85 = 2949, constant | **294.9 K = 21.8 °C**: a temperature on a cold engine, at 0.1 K |
| `100D` | 0x025A = 602, constant | **12.04 V**: battery, at 20 mV per bit. A normal reading: P0562 (system voltage low) was stored from an earlier dip, perhaps cranking or the reflash, and its status says it was not failing then |

The meanings are guesses from plausible scalings. They are recorded so a
later trace (engine running, the values moving) can confirm or reject
them.

## 3. Which machine?

**Cannot tell from the trace.** It carries no set name (F190 was not
requested) and no engine hours.

- The software ID differs from the 82.5 kVA ECU's, so it is not that unit
  with the same software.
- Nothing in it ties it to the 25 kVA 3-cylinder `3GK550ETA4SR1`.
- Status: **unconfirmed**. To settle it: the owner's note of where it was
  recorded, or a read of F190 / F182 on the 25 kVA set.

## 4. What it means for our ECU

1. **A gap in our service link:** our ECU answers UDS `0x10`, `0x11`,
   `0x22`, `0x27`, `0x2E`, `0x31` and `0x3E`. It does **not** answer:
   - `0x19` (read fault memory);
   - `0x14` (clear fault memory).

   KOEL's tester uses both. A technician with that tester could neither
   read nor clear our ECU's faults: our ECU would answer "service not
   supported". Our fault memory exists (`ecu.c`, DM1/DM2), so answering
   `0x19 02` and `0x14` from it is possible.
2. **Identification:** our ECU does not serve `F181` or `F190`. KOEL's
   tester reads `F181`.
3. **Bosch's own measurement DIDs** (`0074`, `10xx`) are Bosch-specific.
   Copying them needs their meanings, which this trace does not give.
4. **Diagnostic interface confirmed again:** `0x7E0` / `0x7E8`, 11-bit,
   ISO-TP, `0xAA` padding, the same as our service link
   (`docs/firmware.md`). The bit rate is not in the file.
5. **Nothing for J1939:** gap 1 (source address 234 or 0) and gap 3 (what
   the DSE sends) stay open until a trace from the DSE's CAN (pins 55/77,
   250 kbit/s, 29-bit frames) or the code sheet arrives.

**Closed, 8 December 2026 (decisions log §57):** gaps 1 and 2.
- Our ECU answers `19 02 <mask>` as the old one does: `59 02 AF`, then
  each fault's 3 bytes and status. It answers `14 FF FF FF` with `54`, and
  `22 F181` with its own software identification.
- The four codes seen here keep Bosch's bytes: P0562-04, P2265-05,
  P0487-05 and P0406-00.
- The measurement identifiers of point 3 are still not served, and `F190`
  is not served either.

---

## 5. Second trace: the same ECU, engine running (19-11-2025 12:52:11)

Kept verbatim in `can-trace-2025-11-19b.trc`. It has 116 frames over
about 11 s, again only `0x7E0` / `0x7E8` UDS, with no J1939. It starts
about 25 minutes after the first trace ended.

- **The same ECU:** the same software, `P2232_KCPCB V4.6.0`.
- **The engine is running:** the values that were 0 or near 0 in the
  first trace now move.

### 5.1 The measurement identifiers, stopped and running

| DID | Stopped (trace 1) | Running (trace 2) | A reading that fits (inference only) |
|---|---|---|---|
| `1059` | 0 | 3001-3003 | **Engine speed, 0.5 rpm per bit: 1500.5-1501.5 rpm** |
| `10A1` | 18-34 | 8458-8518 | **Rail pressure, 0.1 bar per bit: 1.8-3.4 bar stopped, 846-852 bar running** |
| `1095` | 0 | 6495-6552 | Unknown. 0 when stopped, about 6500 when running. At 0.001 mg per bit it would be 6.5 mg per stroke, the lowest fuel point in the old ECU's 14 Oct recording. Not confirmed |
| `100D` | 602 | 691-705 | **Battery, 20 mV per bit: 12.04 V stopped, 13.82-14.10 V running (charging)** |
| `1028` | 2949 | 2992-3004 | A temperature, 0.1 K per bit: 21.8 °C stopped, 26.1-27.3 °C and rising about 1 minute after a start (coolant, intake air or fuel) |
| `102B` | 951 | 951 | Barometric pressure, 95.1 kPa |
| `0074` | 85052 / 527 | 85119 to 85127 / 594 to 602 | **Two running-time counters in seconds.** Both rise about 1 per second while running and not while stopped. Between the traces they rose by 67, so the engine had been running about 67 s when trace 2 began. The first reads **85127 s = 23.6 hours** |

These scalings fit how a Bosch ECU usually stores such values, and they
make physical sense together:
- 1500 rpm on a genset;
- a rail near the old ECU's lowest setpoint (827-838 bar);
- 14 V with the alternator charging;
- 12 V stopped.

They are still inferences. Bosch's documentation of these identifiers
would confirm them.

### 5.2 Fault memory while running: UDS 0x19 02, at 2.1 s, 7.8 s and 10.9 s

`59 02 FF | 04 87 05 AF | 04 06 00 AF`

| DTC | As an SAE code | Failure-type byte | Status `AF` |
|---|---|---|---|
| `04 87 05` | **P0487**, EGR throttle control circuit by the SAE title: not necessarily the EGR valve itself | 05 | **failing now**, failed this cycle, pending, confirmed, warning lamp requested |
| `04 06 00` | **P0406**, EGR position sensor A circuit high | 00 | the same: **failing now** |

The two codes in trace 1 (P0562, P2265) were cleared at 12:27 and did not
return. **Both EGR codes are active while the engine runs:**
- "position sensor high" is what an EGR position potentiometer that is
  disconnected or open reads;
- the control-circuit code goes with it.

Was the EGR valve, or its connector, disconnected on this set on 19
November 2025?

### 5.3 What it gives us, if it is our set

1. **The running battery voltage: about 13.8-14.1 V**, not the 13.5 V
   assumed. That is the owner's question of 26 Nov, answered for this
   set, once the set is confirmed. **Correction, 4 Dec:** the old ECU's
   own recording on the 25 kVA set (`field-evidence-2026-10-14.md` §1)
   had already measured 14.52-14.62 V running. It was missed when 13.5 V
   was called unmeasured (decisions log 46).
2. **Engine hours: about 23.6 h** on 19 Nov 2025. If the 25 kVA set's DSE
   showed about 24 hours then (or the same number plus its hours since),
   this trace is the 25 kVA set's ECU. That is the check the owner can
   make.
3. **Rail at no load, 1500 rpm: about 846-852 bar.** Our rail table gives
   827 bar at 6.5 mg. Close; within the rail loop's deviation band.
4. **The old ECU raises EGR faults as P-codes over UDS**, the same kind
   our 2791/x diagnoses describe in J1939.

### 5.4 Still not answered

J1939. Neither trace has a 29-bit frame, so the source address (234 or 0)
and what the DSE sends remain open. These traces were taken on the
diagnostic CAN. For J1939 the tool must be on the DSE's CAN (pins 55/77)
at 250 kbit/s.

---

## 6. Third trace: the old ECU being reprogrammed (19-11-2025 11:56:29)

Pasted by the owner on 2 December. It is **not kept verbatim** here
(749 frames of mostly zeros). The owner's original `.trc` can be copied
into `refs/` if the raw frames are wanted.

It starts about 26 minutes before trace 1. Its window runs from offset
192460 ms to 192646 ms, so it covers about 0.19 s, and it begins in the
middle of a transfer.

### 6.1 What it is

A **flash download** to the old ECU, UDS **0x36 TransferData**:

| Frames | Meaning |
|---|---|
| `07E0  1F FD 36 37 ...` | First frame, length **0xFFD = 4093 bytes**: TransferData, block counter 0x37 |
| `07E8  30 00 00` | The ECU's flow control: block size 0, STmin 0 (send everything, no gap) |
| `07E0  21 ... 2F, 20 ...` | 584 consecutive frames carrying the block |
| `07E8  02 76 36` / `02 76 37` | The ECU's positive answer to blocks 0x36 and 0x37, about 1.5 ms after each block's last frame |
| `07E0  1F FD 36 38 ...` | The next block, 0x38, about 49 ms later |

So on 19 Nov 2025, at about 11:59:41, a tester was **writing software or
calibration into the ECU**. **Confirmed by the owner (2 Dec 2026): this
trace is the ECU being flashed.** 26 minutes later (trace 1) the tester:
- read the software ID (`P2232_KCPCB V4.6.0`);
- read the fault memory;
- cleared it.

Then the engine was run (trace 2). The likely reading: a reflash, then a
check and a test run. This is an inference from the order and the times.

### 6.2 What it shows about the bus

- The tester sends one 8-byte frame about every **0.12-0.15 ms**. A
  standard-ID 8-byte frame is about 110-130 bits, so that spacing needs
  **1 Mbit/s**; at 500 kbit/s one frame alone takes about 0.25 ms. The
  diagnostic CAN these three traces were taken on therefore runs at
  **1 Mbit/s**.
- That is what our service link already assumes for Bosch's second CAN,
  pins 87/86 (`docs/firmware.md`: CAN channel 2, `0x7E0` / `0x7E8`,
  1000 kbit/s). It is also why there is no J1939 in these traces: J1939
  is the other bus (pins 55/77, 250 kbit/s, to the DSE).
- **Reprogramming:** 4093-byte TransferData blocks, block size 0, STmin 0.
  The request download (0x34) and transfer exit (0x37) are outside this
  window.

### 6.3 The data being written

Most of the window is zeros. The non-zero parts look like **calibration
tables**:
- two 20-point axes that **start at 0**, one after the other under a
  header `00 14 00 14` (20 and 20): 0, 600, 1800 ... 11600 and 0, 50,
  150 ... 1200. Most likely the two axes of **one 20 × 20 map**, which
  appears twice (corrected 7 December, re-decoded from the paste);
- a count, then a rising axis: 32 points, 600 ... 1070; 20 points,
  750 ... 1050;
- curves of 20 or 32 values, mostly **0x2000** (8192): 1.0 in a common
  fixed-point format, so neutral correction factors. **Not all:** one
  falls from 1.5 (0x3000) to 0, in steps of 0.25;
- **temperature axes in 0.1 K**: 2431 = −30 °C, 2531 = −20 °C, ...,
  3631-3651 = 90-92 °C, and a 20-point axis from −30 °C to +135 °C.

Which maps these are (names, units, what they feed) is not in the data,
so none of it is used. It is Bosch's or KOEL's calibration, and it
belongs to them.

### 6.4 Which machine

No identifier is inside this window. The same day and the order of the
three traces suggest the same ECU as traces 1 and 2. Not confirmed.

## 7. The three traces together

| | Trace 3 (traffic at 11:59:41) | Trace 1 (12:26:08) | Trace 2 (12:52:11) |
|---|---|---|---|
| Engine | Stopped | Stopped | **Running, 1500 rpm** |
| What happens | Reflash (0x36) | Read IDs and faults; clear faults | Read values; faults read |
| Faults | — | P0562, P2265 (stored), then cleared | **P0487, P0406 (EGR), active** |
| Bus | Diagnostic CAN, 1 Mbit/s, 11-bit | same | same |

**Settled by them:**
- the old ECU's diagnostic and reprogramming interface (`0x7E0` /
  `0x7E8`, ISO-TP, 1 Mbit/s, `0xAA` padding, 0x19 / 0x14 / 0x22 / 0x36);
- and, if they are the 25 kVA set:
  - the running battery (13.8-14.1 V);
  - the no-load rail (about 850 bar);
  - the engine hours then (23.6 h).

**Not settled:**
- J1939: the source address and what the DSE sends;
- which machine;
- why the EGR codes were active.

## 8. Owner's confirmation (2 December 2026)

The owner: "The last one i have uploaded is the Flashed state to the ecu."

- **Trace 3 is the old ECU being flashed.** The order is now established:
  1. flash (trace 3);
  2. check the software and the fault memory, clear the faults (trace 1);
  3. run the engine (trace 2).
- **Traces 1 and 2 therefore show the ECU after the flash.** That
  software is `P2232_KCPCB V4.6.0`.
- **The EGR codes (P0487, P0406) first appear after the flash** and the
  clear. Two explanations fit, and the traces cannot tell them apart:
  - the new software or calibration diagnoses the EGR, where the old one
    did not, or did so differently;
  - the EGR valve or its connector was disconnected on that run.

  Worth asking whoever did the flash.
- **Still open:**
  - which genset this was (the engine hours, 23.6 h then, can confirm
    it);
  - the J1939 bus.

## 9. The diagnostic bus, confirmed (2 December 2026)

The owner: "pin 87,86 baudrate 1000kbps, used for flashing and UDS
services".

- **Pins 87/86, 1 Mbit/s, are the old ECU's flashing and UDS bus.** This
  confirms the 1 Mbit/s measured from the frame spacing (§6.2). It also
  confirms the bus as pins 87/86, which §6.2 could only infer. The three
  traces were taken on it.
- It is what our ECU already does: CAN channel 2 on 87/86 at 1 Mbit/s,
  `0x7E0` / `0x7E8`, for the service tool and the bootloader
  (`docs/firmware.md`). No change.
- The J1939 bus to the DSE is the other pair, **55/77** (Bosch's drawing,
  250 kbit/s). So a J1939 recording has to be taken on 55/77.
- **Still open on this bus:**
  - our ECU does not yet answer UDS `0x19` / `0x14` (read and clear
    faults) or `F181`, which KOEL's tester uses (§4);
  - our bootloader's transfer has not been checked against the old ECU's
    (4093-byte blocks, BS 0, STmin 0, §6.1).

## 10. The J1939 bus, confirmed (2 December 2026)

The owner: "baudrate 250kbps for inter ecu communications and OBD
services".

- **The inter-ECU bus (the ECU and the DSE) runs at 250 kbit/s on pins
  55/77**: confirmed by the owner ("baud rate 250kbps, inter ECU
  communication and OBD services for PIN 55,77"), as Bosch's drawing has it. That is what our ECU does (CAN channel 1,
  J1939, 250 kbit/s). No change.
- **"OBD services" run on the same 250 kbit/s bus.** This is new. Our ECU
  answers there only:
  - it sends EEC1, ET1, EFL/P1, IC1, HOURS and DM1;
  - it answers requests for DM2, DM4 and HOURS;
  - it clears on DM3.

  Not answered today:
  - **OBD over ISO 15765-4** (11-bit `0x7DF` / `0x7E0` → `0x7E8`, OBD
    modes 01-0A);
  - **J1939's OBD messages** beyond DM1-DM4, for example:
    - DM5 (OBD readiness);
    - DM6 (pending codes);
    - DM11 (clear active codes);
    - DM12 (emissions-related active codes);
    - DM19 (calibration ID);
    - DM20 (monitor performance).
  - **a J1939-21 NACK** to a request for something we do not support.
    The standard asks for one when the request is sent to our address.
- **Which OBD the set uses is not stated.** A recording on 55/77 with a
  scan tool connected would show it, as would the code sheet:
  - 29-bit `18EA00xx` requests means J1939;
  - 11-bit `0x7DF` means ISO 15765-4.

### 10.1 The OBD tool is KOEL's iKonnect (4 December 2026)

The owner: "ikonnect tool is connected for obd services".

- **The tool on 55/77 is KOEL's own iKonnect.** Public information is
  thin: KOEL's site lists an "iKonnect Online" portal for diagnosing and
  troubleshooting equipment. No message list is published.
- **What it means for our ECU.** iKonnect will look in ours for whatever
  it reads from Bosch's ECU:
  - the same parameters. Ours sends the six messages above; a parameter
    iKonnect reads that we do not send will show blank;
  - the same fault numbers (SPN/FMI), which it turns into texts. A
    number that differs from Bosch's shows the wrong text, or none;
  - answers to its requests. Ours answers "not supported" to anything it
    does not have (decisions log §47).
- **A plug-in tool** (owner, 4 Dec: "it is a plugged in device"), not
  fitted in every set: a technician connects it for service. So it is
  never on the bus in normal running, but:
  - a J1939 tool may begin by asking every device to identify itself (a
    request for the address claim, PGN 60928). Ours answers it since 7
    Dec (decisions log §52), and claims its address at power-up;
  - if iKonnect recognises the engine ECU by Bosch's identity (its
    NAME), ours will not match. The honest fix is KOEL adding our
    identity to iKonnect, not our ECU copying Bosch's.
- **The source address, settled without a recording (7 Dec, decisions
  log §51), the other way from a note here on 4 Dec.** DSE's own manual
  defines "CAN source address (engine messages)" as the address the DSE
  talks to the ECU *from*, and the J1939 register gives 234 to the
  genset controller. So 234 and 44 are both the DSE's; our ECU now sends
  from 0, Engine #1. The first power-up with the DSE connected tests the
  link directly: it shows our speed, oil and temperature, or ECU Data
  Fail.
- **Still open:**
  - the J1939 messages and fault codes it reads. KOEL's iKonnect team
    should have the list;
  - failing that, the iKonnect page for this genset (its live data and
    its fault list), and a 55/77 recording with iKonnect connected and
    the old ECU running.
