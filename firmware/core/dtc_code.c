/* The 3-byte DTC KOEL's service tester reads (UDS 0x19) for each fault
 * this ECU raises (decisions log 57).
 *
 * Four were seen from the old Bosch ECU (refs/field-evidence-2026-12-02.md)
 * and keep Bosch's bytes, its own failure-type byte included. The rest are
 * SAE J2012 codes chosen by their titles, with the J1939 FMI as the
 * failure-type byte, so a code can be matched with its DM1 entry. A fault
 * not listed reads P1FFF with its FMI: never hidden. */
#include "dtc_code.h"

#define FMI_FTB 0xFFu      /* the failure-type byte is the J1939 FMI */

static const struct { uint32_t spn; uint8_t fmi; uint16_t p; uint8_t ftb; } map[] = {
    /* seen from the old ECU: Bosch's code and its failure-type byte */
    { 168, 18, 0x0562, 0x04 },      /* system voltage low: the battery low while running */
    {  97, 31, 0x2265, 0x05 },      /* water in fuel sensor: water in fuel */
    { 2791, 5, 0x0487, 0x05 },      /* EGR throttle position control circuit: open load */
    {  27,  3, 0x0406, 0x00 },      /* EGR sensor A circuit high */
    /* SAE J2012, by title */
    { 110,  3, 0x0118, FMI_FTB },   /* engine coolant temperature sensor 1 circuit high */
    { 110,  4, 0x0117, FMI_FTB },   /* ... circuit low */
    { 110, 16, 0x0217, FMI_FTB },   /* engine coolant over temperature: the warning */
    { 110,  0, 0x0217, FMI_FTB },   /* ... the stop */
    { 111, 18, 0x2560, FMI_FTB },   /* engine coolant level low */
    { 100,  3, 0x0523, FMI_FTB },   /* engine oil pressure sensor A circuit high */
    { 100,  4, 0x0522, FMI_FTB },   /* ... circuit low */
    { 100,  2, 0x0521, FMI_FTB },   /* ... range/performance: pressure at rest */
    { 157,  3, 0x0193, FMI_FTB },   /* fuel rail pressure sensor A circuit high */
    { 157,  4, 0x0192, FMI_FTB },   /* ... circuit low */
    { 157,  7, 0x0089, FMI_FTB },   /* fuel pressure regulator 1 performance */
    { 102,  3, 0x0238, FMI_FTB },   /* turbocharger boost sensor A circuit high */
    { 102,  4, 0x0237, FMI_FTB },   /* ... circuit low */
    {  27,  4, 0x0405, FMI_FTB },   /* EGR sensor A circuit low */
    { 105,  3, 0x0113, FMI_FTB },   /* intake air temperature sensor 1 circuit high */
    { 105,  4, 0x0112, FMI_FTB },   /* ... circuit low */
    { 190,  0, 0x0219, FMI_FTB },   /* engine overspeed condition: the trip */
    { 190, 16, 0x0219, FMI_FTB },   /* ... the warning below it */
    { 190,  8, 0x0335, FMI_FTB },   /* crankshaft position sensor A circuit: no teeth */
    { 190, 18, 0x0506, FMI_FTB },   /* idle control rpm lower than expected: underspeed */
    { 190,  1, 0x0506, FMI_FTB },   /* ... the underspeed stop (decisions log 60) */
    { 636,  2, 0x0336, FMI_FTB },   /* crankshaft position sensor A range/performance */
    { 168, 16, 0x0563, FMI_FTB },   /* system voltage high */
    { 158,  0, 0x0563, FMI_FTB },   /* ... ECU voltage high: the stop (log 60) */
    { 158,  1, 0x0562, FMI_FTB },   /* system voltage low: ECU voltage, the stop (log 60);
                                     * Bosch's own byte, 04, stays 168/18's */
    { 1347, 5, 0x0001, FMI_FTB },   /* fuel volume regulator control circuit/open */
    { 1347, 6, 0x0004, FMI_FTB },   /* ... control circuit high: over current */
    { 2791, 0, 0x0404, FMI_FTB },   /* EGR A control circuit range/performance: stuck open */
    { 2791, 7, 0x0404, FMI_FTB },   /* ... stuck shut */
    { 2791, 6, 0x0490, FMI_FTB },   /* EGR A control circuit high: stalled */
    { 520192, 0, 0x2148, FMI_FTB }, /* fuel injector group A supply voltage high: the boost rail */
    { 520192, 16, 0x2148, FMI_FTB },/* ... the warning */
    { 520192, 18, 0x2147, FMI_FTB },/* ... supply voltage low */
    { 628, 13, 0x0602, FMI_FTB },   /* control module programming error: no end-of-line record */
};

uint32_t dtc_code(uint32_t spn, uint8_t fmi)
{
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (map[i].spn == spn && map[i].fmi == fmi)
            return (uint32_t)map[i].p << 8 | (map[i].ftb == FMI_FTB ? fmi : map[i].ftb);
    return 0x1FFF00u | fmi;
}
