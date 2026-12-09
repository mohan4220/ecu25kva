#include "safety.h"
#include "j1939.h"

#ifndef ECU_MODEL    /* else generated: model/ecu_safety.slx */
int safety_check(float rpm, uint8_t crank_fault, uint8_t ignition, int running)
{
    if (rpm > OVERSPEED_RPM)
        return TRIP_OVERSPEED;
    if (running && crank_fault)
        return TRIP_SYNC;
    if (!ignition)
        return TRIP_IGN;
    return TRIP_NONE;
}

/* The faults that stop the set: KOEL's DSM sheet's red rows as this ECU
 * detects them (decisions log 59, 60), and this ECU's own shutdowns */
static const struct { uint32_t spn; uint8_t fmi; } stops[] = {
    { SPN_SPEED, 0 }, { SPN_SPEED, 1 }, { SPN_SPEED, 8 },   /* over-, underspeed, speed sensor */
    { SPN_POS, FMI_ANY },                                   /* crank position lost */
    { SPN_BOOST_RAIL, FMI_HIGH_SEVERE },                    /* the injector boost rail */
    { SPN_CLT, 0 }, { SPN_CLT, 3 }, { SPN_CLT, 4 },         /* coolant too hot; its sensor */
    { SPN_OIL, 2 }, { SPN_OIL, 3 }, { SPN_OIL, 4 },         /* oil before cranking; its sensor */
    { SPN_RAIL, 3 }, { SPN_RAIL, 4 }, { SPN_RAIL, 7 },      /* the sheet's rack: the rail ... */
    { SPN_METER, FMI_ANY },                                 /* ... and the metering valve */
    { SPN_ECU_V, 0 }, { SPN_ECU_V, 1 },                     /* ECU voltage */
    { SPN_ESTOP, 31 },                                      /* the stop switch held */
};

uint8_t fault_lamps(const faults_t *t)
{
    uint8_t l = 0;
    for (int i = 0; i < t->n; i++) {
        uint8_t stop = 0;
        for (unsigned k = 0; k < sizeof stops / sizeof stops[0]; k++)
            stop |= t->f[i].spn == stops[k].spn
                    && (stops[k].fmi == FMI_ANY || t->f[i].fmi == stops[k].fmi);
        l |= stop ? LAMP_RED | LAMP_PROTECT     /* a stop: the DSE stops only on Protect */
                  : LAMP_AMBER;
    }
    return l;
}
#endif

static int find(const faults_t *t, uint32_t spn, uint8_t fmi)
{
    for (int i = 0; i < t->n; i++)
        if (t->f[i].spn == spn && t->f[i].fmi == fmi)
            return i;
    return -1;
}

void faults_set(faults_t *t, uint32_t spn, uint8_t fmi)
{
    if (find(t, spn, fmi) >= 0 || t->n >= FAULTS_MAX)
        return;
    t->f[t->n++] = (fault_t){ spn, fmi, 1 };
}

void faults_oc(faults_t *t, uint32_t spn, uint8_t fmi, uint8_t oc)
{
    int i = find(t, spn, fmi);
    if (i >= 0)
        t->f[i].oc = oc;
}

void faults_clear(faults_t *t, uint32_t spn, uint8_t fmi)
{
    int i = find(t, spn, fmi);
    if (i < 0)
        return;
    for (t->n--; i < t->n; i++)
        t->f[i] = t->f[i + 1];
}
