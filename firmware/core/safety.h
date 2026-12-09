/* Trip decision and the active-fault table that DM1 reports. */
#ifndef SAFETY_H
#define SAFETY_H

#include <stdint.h>

#define OVERSPEED_RPM 1650.0f        /* below the DSE4522's 1680 / 1710 rpm trips */
#define SPN_SPEED 190u
#define SPN_POS 636u
#define SPN_CLT 110u                 /* coolant temperature: 110/0 shuts the set down (log 35) */
#define SPN_OIL 100u                 /* oil pressure: its sensor's 100/3, /4 shut it down (log 59) */
/* KOEL's DSM sheet's other stops (decisions log 60) */
#define SPN_RAIL 157u                /* rail pressure: the sheet's rack position and "stuck" */
#define SPN_METER 1347u              /* the metering valve: the sheet's rack actuator */
#define SPN_ECU_V 158u               /* ECU (keyswitch) voltage */
#define SPN_ESTOP 970u               /* the stop switch, pin 25 */
#define FMI_ANY 0xFFu                /* in the stops table: every FMI */
/* J1939 has no SPN for an injector boost rail: the first of the
 * proprietary range (520192-524287). Red, a shutdown. */
#define SPN_BOOST_RAIL 520192u
#define FMI_HIGH_SEVERE 0u           /* data valid but above normal, most severe */

/* The underspeed warning in DM1 (amber): 1350 rpm is the 25 kVA DSE's 45 Hz
 * pre-alarm, 90 % of 1500 (decisions log 35). The stop below it (190/1,
 * red + Protect) is diag.h's DG_SPD_LOW_STOP_RPM (decisions log 60). */
#define UNDERSPEED_RPM 1350.0f
#define UNDERSPEED_CLEAR_RPM 1400.0f
#define UNDERSPEED_MS 4000           /* the sheet's speed rows: 4 s (decisions log 60) */
#define UNDERSPEED_CLEAR_MS 1000
#define FMI_LOW_MODERATE 18u

/* TRIP_STOP: pin 25, the GCU's stop / emergency switch (Bosch I_S_STST).
 * Appended, so the logged reason codes of the others do not move. */
/* TRIP_BOOST: the injector boost rail over BOOST_OV_V (12 Nov 2026). */
enum { TRIP_NONE, TRIP_OVERSPEED, TRIP_SYNC, TRIP_IGN, TRIP_STOP, TRIP_BOOST };

typedef struct { uint32_t spn; uint8_t fmi, oc; } fault_t;
#define FAULTS_MAX 16                /* active at once; DM1 carries them all (BAM) */
typedef struct { fault_t f[FAULTS_MAX]; uint8_t n; } faults_t;

int  safety_check(float rpm, uint8_t crank_fault, uint8_t ignition, int running);
void faults_set(faults_t *t, uint32_t spn, uint8_t fmi);
/* The occurrence count DM1 reports (J1939-73 5.7.1.12): the fault memory's;
 * FAULT_OC_NA when it holds no entry for it */
#define FAULT_OC_NA 127u
void faults_oc(faults_t *t, uint32_t spn, uint8_t fmi, uint8_t oc);
void faults_clear(faults_t *t, uint32_t spn, uint8_t fmi);
/* DM1's lamps for the active faults (j1939.h LAMP_*): red and Protect for
 * every fault in safety.c's stops table -- KOEL's DSM sheet's red rows as
 * this ECU detects them (decisions log 59, 60) and its own shutdowns
 * (overspeed, crank position lost, the boost rail); amber for any other.
 * The DSE4522 shuts the set down only on Protect (decisions log 35, 41).
 * With ECU_MODEL: model/ecu_lamps.slx. */
uint8_t fault_lamps(const faults_t *t);

#endif
