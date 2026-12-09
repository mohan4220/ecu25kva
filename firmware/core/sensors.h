/* Sensor volts -> engineering units, with range faults.
 * All transfer functions are placeholders (assumed) until each real
 * front-end is characterised; sens_convert is the one place to change. */
#ifndef SENSORS_H
#define SENSORS_H

#include <stdint.h>

enum { S_CLT, S_OIL, S_RAIL, S_BOOST, S_EGR, S_N };

extern const float sens_v_lo[S_N];  /* below: FMI 4 (CLT lower: 0.2 V is still a real 129 degC) */
#define SENS_V_HI 4.8f              /* above: FMI 3 */
#define SENS_FAULT_MS 100           /* out of range this long to set, in range to clear */
/* A failed coolant or oil sensor stops the set (red + Protect, decisions
 * log 59), so its DTC waits this much longer: 2 s out of range in all, as
 * in KOEL's DSM sheet. Its substitute value still takes over at
 * SENS_FAULT_MS; back in range, the DTC drops at once. */
#define SENS_STOP_MS 1900

typedef struct {
    float val[S_N];                 /* degC, kPa, bar, kPa abs, % */
    uint16_t bad_ms[S_N];
    uint8_t fmi[S_N];               /* 0 ok, 3 high, 4 low */
} sens_t;

extern const uint32_t sens_spn[S_N];
extern const float sens_default[S_N];

void  sens_reset(sens_t *s);
void  sens_step_1ms(sens_t *s, const float v[S_N], float v_5v);

/* Pin 79, charge-air temperature (decisions log 33): one NTC channel on
 * its own, so the end-of-line record keeps its S_N + 1 trims. */
#define SENS_AUX_SPN 105u           /* J1939 intake manifold 1 temperature */
#define SENS_AUX_DEFAULT 40.0f      /* degC while faulted */
typedef struct { float val; uint16_t bad_ms; uint8_t fmi; } sens_aux_t;
void  sens_aux_reset(sens_aux_t *a);
void  sens_aux_step_1ms(sens_aux_t *a, float v, float v_5v);
float sens_convert(int ch, float v_ratiometric);
/* End-of-line trims, v * gain + offset before conversion: S_N inputs,
 * then the 5 V reference. Kept across sens_reset. */
void  sens_trim(const float gain[S_N + 1], const float offset[S_N + 1]);

#endif
