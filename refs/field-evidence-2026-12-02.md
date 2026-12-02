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
| `22 65 05` | **P2265**, water-in-fuel sensor circuit | 05 | `2A` | confirmed, failed this operation cycle, failed since the last clear; not failing at this moment |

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
| `100D` | 0x025A = 602, constant | **12.04 V**: battery, at 20 mV per bit; it fits P0562 |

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
