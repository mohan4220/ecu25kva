/* J1939 frames to the DSE4522 (J1939-71 standard set; the exact set the
 * DSE expects is open item U4). */
#ifndef J1939_H
#define J1939_H

#include "ecu.h"
#include "safety.h"
#include "nvm.h"

/* Our address: 0, Engine #1. Not 234: that is the DSE4522's own, its
 * "CAN source address (engine messages)", from which it talks to the ECU
 * (DSE 057-262 p. 94); the J1939 register gives 234 to the genset
 * controller (decisions log 51). */
#define J1939_SA 0
#define LAMP_RED 0x10                /* DM1 byte 1: red stop lamp on */
#define LAMP_AMBER 0x04              /* DM1 byte 1: amber warning lamp on */
#define LAMP_PROTECT 0x01            /* DM1 byte 1: engine protect lamp on (the DSE shuts down on it) */

uint32_t j1939_id(uint8_t prio, uint32_t pgn, uint8_t sa);
/* A sensor that has failed sends its bytes as "error", 0xFE, not "not
 * available", 0xFF (J1939-73 App. A, FMI 3-6; decisions log 47). */
void j1939_eec1(ecu_can *f, float rpm);
void j1939_et1(ecu_can *f, float clt_c, int valid);
/* EFL/P1: oil pressure (SPN 100, byte 4) and the coolant level (SPN 111,
 * byte 8: 0 % when pin 43 reads low, else 100 %; decisions log 35) */
void j1939_eflp1(ecu_can *f, float oil_kpa, int valid, int clt_low);
void j1939_ic1(ecu_can *f, float intake_c, int valid);   /* PGN 65270, SPN 105 */
int  j1939_dm1(ecu_can *out, int max, const faults_t *t, uint8_t lamps);

#define PGN_EEC1 61444u
#define PGN_ET1 65262u
#define PGN_EFLP1 65263u
#define PGN_IC1 65270u
#define PGN_DM1 65226u
#define PGN_DM2 65227u
#define PGN_DM3 65228u
#define PGN_DM4 65229u
#define PGN_HOURS 65253u
#define J1939_BAM_MAX 48             /* frames: TP.CM + up to 47 TP.DT (DM4 needs 42) */

/* Acknowledgement, PGN 59392 (J1939-21): sent to all (address 255),
 * naming the requester (byte 5) and the PGN asked for (bytes 6-8). */
#define ACK_POSITIVE 0u
#define ACK_NEGATIVE 1u
void j1939_ack(ecu_can *f, uint8_t control, uint8_t requester, uint32_t pgn);

/* Address claim, PGN 60928 (J1939-81; decisions log 52). Our NAME:
 * identity number from the unit's serial (21 bits of its CRC-32);
 * manufacturer code 0, "for experimental or developmental use only" in
 * the J1939 register, until KOEL has its own; function 0, engine, with
 * function and ECU instance 0, the only NAME address 0 may carry;
 * industry group 5, gensets; not arbitrary-address capable: the DSE
 * expects the engine at 0, so no other address would do. "Cannot claim"
 * is the same frame from the null address. */
#define PGN_ADDR_CLAIMED 60928u
#define J1939_NULL_SA 254
#define J1939_MFR 0u
#define J1939_FUNC 0u
#define J1939_IG 5u
uint64_t j1939_name(const char serial[16]);
void j1939_addr_claimed(ecu_can *f, uint8_t sa, uint64_t name);

/* n <= 8: one frame; else a BAM (TP.CM then TP.DT). Returns frames, 0 if > max. */
int  j1939_tp(ecu_can *out, int max, uint8_t prio, uint32_t pgn, const uint8_t *buf, int n);
/* previously active DTCs, under the lamps lit now (J1939-73 5.7.2) */
int  j1939_dm2(ecu_can *out, int max, const nvm_image *m, uint8_t lamps);
int  j1939_dm4(ecu_can *out, int max, const nvm_image *m);   /* freeze frames */
void j1939_hours(ecu_can *f, uint32_t engine_s);
uint32_t j1939_request_pgn(const ecu_can *f, uint8_t sa);    /* 0 unless a request to sa or global */

#endif
