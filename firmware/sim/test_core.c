/* Unit tests for firmware/core. `make test` builds and runs them. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "ecu.h"
#include "crank.h"
#include "sensors.h"
#include "govern.h"
#include "rail.h"
#include "inject.h"
#include "safety.h"
#include "j1939.h"
#include "nvm.h"
#include "log.h"
#include "isotp.h"
#include "link.h"
#include "eol.h"
#include "service.h"
#include "mode.h"
#include "actuate.h"
#include "diag.h"
#include "dtc_code.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; \
    printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* A 60-2 wheel turning at `rpm`. *tooth counts 0..115 over one 720 deg
 * cycle: edge n = tooth % 58 sits at n*6 deg of its revolution, and the
 * gap (two missing teeth) precedes edge 0. Advances *t to the next edge
 * and returns 1 when that edge is the cam's (cycle angle 660). */
static double t_frac;
static int next_edge(float rpm, uint32_t *t, int *tooth)
{
    double slot = 1e6 / rpm;                 /* us per 6 deg */
    *tooth = (*tooth + 1) % 116;
    t_frac += (*tooth % 58 == 0) ? 3 * slot : slot;
    uint32_t whole = (uint32_t)t_frac;
    *t += whole;
    t_frac -= whole;
    return *tooth == 58 + 50;
}

/* A cam wheel other than the one-segment default: the teeth (0..115 of
 * the 116-edge cycle) whose edge a cam edge comes just before. */
static const int *wheel;
static int wheel_n;
static int wheel_cam(int tooth)
{
    for (int i = 0; i < wheel_n; i++)
        if (wheel[i] == tooth)
            return 1;
    return 0;
}

static void spin(crank_t *c, float rpm, int edges, uint32_t *t, int *tooth)
{
    for (int i = 0; i < edges; i++) {
        int cam = next_edge(rpm, t, tooth);
        if (wheel)
            cam = wheel_cam(*tooth);
        if (cam)
            crank_cam(c, *t - 10);
        crank_edge(c, *t);
    }
}

static int near(float a, float b, float rel) { return fabsf(a - b) <= rel * fabsf(b); }

static void test_crank_sync(void)
{
    for (int start = 0; start < 58; start += 7) {
        crank_t c; crank_reset(&c);
        uint32_t t = 1000; int tooth = start, n = 0;
        while (!crank_synced(&c) && n < 200) { spin(&c, 600, 1, &t, &tooth); n++; }
        CHECK(n <= 118);      /* 2 revs + the 2 edges before any period ratio exists */
        CHECK(near(crank_rpm(&c), 600, 0.005f));
    }
}

static void test_crank_rpm_gap(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 1500, 120, &t, &tooth);
    for (int i = 0; i < 116; i++) {
        spin(&c, 1500, 1, &t, &tooth);
        CHECK(near(crank_rpm(&c), 1500, 0.005f));
    }
}

static void test_crank_phase(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 600, 116, &t, &tooth);          /* synced; cam seen at tooth 108 */
    spin(&c, 600, 116, &t, &tooth);          /* a second whole rev teaches the wheel */
    CHECK(crank_phased(&c));
    CHECK(crank_angle(&c) == 0.0f);
    spin(&c, 600, 15, &t, &tooth);
    CHECK(crank_angle(&c) == 90.0f);
    spin(&c, 600, 57 - 15, &t, &tooth);       /* edge 57, next is past the gap */
    CHECK(crank_angle(&c) == 342.0f);
    CHECK(crank_next_angle(&c) == 360.0f);
}

static void test_crank_bad_gap(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 600, 150, &t, &tooth);
    CHECK(crank_fault(&c) == CRANK_F_NONE);
    while (tooth % 58 != 20) spin(&c, 600, 1, &t, &tooth);
    next_edge(600, &t, &tooth);               /* this edge goes missing */
    spin(&c, 600, 1, &t, &tooth);
    CHECK(crank_fault(&c) == CRANK_F_GAP);
}

static void test_crank_timeout(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 600, 150, &t, &tooth);
    crank_poll(&c, t + 49000);
    CHECK(crank_fault(&c) == CRANK_F_NONE);
    crank_poll(&c, t + 51000);
    CHECK(crank_fault(&c) == CRANK_F_TIMEOUT);
}

static void test_crank_wrap(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0xFFFFFFFFu - 20000; int tooth = 0;
    for (int i = 0; i < 200; i++) {
        spin(&c, 1500, 1, &t, &tooth);
        crank_poll(&c, t + 500);
        if (i > 120) CHECK(near(crank_rpm(&c), 1500, 0.005f));
    }
    CHECK(t < 0x80000000u);                   /* really did wrap */
    CHECK(crank_fault(&c) == CRANK_F_NONE);
}

static void all_volts(float v[S_N], float x) { for (int i = 0; i < S_N; i++) v[i] = x; }

static void test_sens_convert(void)
{
    CHECK(fabsf(sens_convert(S_CLT, 2.5f) - 20.1f) <= 0.5f);
    /* Bosch's NTC table (0 281 002 209, decisions log 32): its own points,
     * through the 2490 ohm pull-up, read back within 0.1 degC -- at the
     * DSE's 100 degC warning and 104 degC stop, and at the ends */
    {
        static const float t[] = { -40, 0, 80, 100, 150 }, r[] = { 45313, 5896, 323, 187, 57 };
        /* with the 100k + 160k divider across the NTC (decisions log 33) */
#define NTC_V(r) (5.0f * ((r) * 260e3f / ((r) + 260e3f)) / ((r) * 260e3f / ((r) + 260e3f) + 2490.0f))
        for (int i = 0; i < 5; i++)
            CHECK(fabsf(sens_convert(S_CLT, NTC_V(r[i])) - t[i]) <= 0.1f);
        float r104 = expf(logf(187.0f) + 0.4f * (logf(144.0f) - logf(187.0f)));
        CHECK(fabsf(sens_convert(S_CLT, NTC_V(r104)) - 104.0f) <= 0.1f);
        /* the 4.8 V open limit lies between the coldest sensor and none */
        CHECK(NTC_V(45313.0f * 1.06f) < SENS_V_HI && 5.0f * 260e3f / (260e3f + 2490.0f) > SENS_V_HI);
        CHECK(sens_convert(S_CLT, 4.79f) == -40.0f);          /* colder than the table */
        CHECK(sens_convert(S_CLT, 0.105f) == 150.0f);         /* hotter */
    }
    CHECK(fabsf(sens_convert(S_OIL, 2.5f) - 500.0f) <= 0.5f);
    CHECK(fabsf(sens_convert(S_RAIL, 4.5f) - 1800.0f) <= 0.5f);
    CHECK(fabsf(sens_convert(S_BOOST, 0.5f) - 50.0f) <= 0.5f);
    CHECK(fabsf(sens_convert(S_EGR, 2.5f) - 50.0f) <= 0.5f);
}

static void test_sens_ratiometric(void)
{
    sens_t a, b; float v[S_N];
    sens_reset(&a); sens_reset(&b);
    all_volts(v, 2.25f); sens_step_1ms(&a, v, 4.5f);
    all_volts(v, 2.5f);  sens_step_1ms(&b, v, 5.0f);
    CHECK(fabsf(a.val[S_RAIL] - b.val[S_RAIL]) < 0.01f);
}

static void test_sens_open(void)
{
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f); v[S_CLT] = 4.95f;
    for (int i = 0; i < 99; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_CLT] == 0);
    sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_CLT] == 3);
    CHECK(s.val[S_CLT] == 90.0f);
}

static void test_sens_low(void)
{
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f); v[S_OIL] = 0.1f;
    for (int i = 0; i < 100; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_OIL] == 4);
}

/* The oil sensor is a Honeywell PX3AN2BF010BSDAX (owner, 22 Nov 2026;
 * decisions log 31): 0-10 bar sealed gauge, 0.5-4.5 V ratiometric, with
 * diagnostics on. A fault inside it rails the output at 2.5 % or 97.5 %
 * of the supply; both must read as a sensor fault, and full scale as
 * 1000 kPa. */
static void test_sens_oil_px3(void)
{
    CHECK(fabsf(sens_convert(S_OIL, 0.5f) - 0.0f) <= 0.5f);
    CHECK(fabsf(sens_convert(S_OIL, 4.5f) - 1000.0f) <= 0.5f);
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f); v[S_OIL] = 0.025f * 5.0f;     /* lower rail */
    for (int i = 0; i < 100; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_OIL] == 4);
    sens_reset(&s); all_volts(v, 2.5f); v[S_OIL] = 0.975f * 5.0f;     /* upper rail */
    for (int i = 0; i < 100; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_OIL] == 3);
    sens_reset(&s); all_volts(v, 2.5f); v[S_OIL] = 4.5f;              /* 10 bar: in range */
    for (int i = 0; i < 100; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_OIL] == 0);
}

/* Pin 79, charge-air temperature (decisions log 33): the coolant's table,
 * its own fault, SPN 105, and IC1 to the DSE. */
static void test_sens_aux_bts(void)
{
    sens_aux_t a; sens_aux_reset(&a);
    for (int i = 0; i < 100; i++) sens_aux_step_1ms(&a, NTC_V(1175.0f), 5.0f);   /* 40 degC */
    CHECK(a.fmi == 0 && fabsf(a.val - 40.0f) <= 0.1f);
    for (int i = 0; i < 100; i++) sens_aux_step_1ms(&a, NTC_V(323.0f), 5.0f);    /* 80 degC */
    CHECK(fabsf(a.val - 80.0f) <= 0.1f);
    for (int i = 0; i < 100; i++) sens_aux_step_1ms(&a, 4.95f, 5.0f);            /* open */
    CHECK(a.fmi == 3 && a.val == SENS_AUX_DEFAULT);
    ecu_can f;
    j1939_ic1(&f, 55.0f, 1);
    CHECK(((f.id >> 8) & 0xFFFF) == 65270 && f.data[2] == 95 && f.data[0] == 0xFF);
    j1939_ic1(&f, 55.0f, 0);
    CHECK(f.data[2] == 0xFE);                    /* a failed sensor: "error", J1939-73 App. A */
}

static void test_sens_5v_short(void)
{
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f);
    for (int i = 0; i < 200; i++) sens_step_1ms(&s, v, 0.0f);
    for (int i = 0; i < S_N; i++) {
        CHECK(isfinite(s.val[i]));
        CHECK(s.fmi[i] == 0);
    }
}

static void test_gov(void)
{
    gov_t g; gov_reset(&g, 10, 1500);
    for (int i = 0; i < 1000; i++) gov_step(&g, 1400, 0, 0, 0.001f);
    CHECK(g.fuel == FUEL_MAX_MG);
    for (int i = 0; i < 1000; i++) gov_step(&g, 1600, 0, 0, 0.001f);
    CHECK(g.fuel == 0.0f);
    CHECK(g.integ >= 0.0f);
    CHECK(fabsf(gov_setpoint(34, 1) - 1440.0f) <= 0.1f);
    CHECK(gov_setpoint(34, 0) == 1500.0f);
}

static void test_rail(void)
{
    rail_t r; rail_reset(&r);
    float d = 0;
    for (int i = 0; i < 500; i++)              /* high first: move off the end stop */
        d = rail_step(&r, 1000, 1100, 0.001f);
    float d0 = d;
    for (int i = 0; i < 1000; i++) {
        d = rail_step(&r, 1000, 900, 0.001f);
        CHECK(d >= 0.0f && d <= 1.0f);
    }
    CHECK(METER_NC ? d > d0 : d < d0);        /* low pressure: open the valve further */
    for (int i = 0; i < 2000; i++) d = rail_step(&r, 1000, 1500, 0.001f);
    CHECK(d == METER_CLOSED);                 /* high pressure: valve shut */
    /* The old ECU's recording: current falls as pressure rises, and rises
     * to stop the engine. A normally-open valve: full duty closes it. */
    CHECK(METER_NC == 0 && METER_CLOSED == 1.0f);
}

/* Rail setpoint and start of injection follow fuel, as the old ECU's
 * own tables do at 1500 rpm (field evidence 2026-10-14). */
static void test_cal_tables(void)
{
    CHECK(fabsf(rail_set_bar(6.5f) - 827.0f) <= 1.0f);
    CHECK(fabsf(rail_set_bar(12.0f) - 994.0f) <= 1.0f);
    CHECK(fabsf(rail_set_bar(0.0f) - 827.0f) <= 1.0f);   /* held below the data */
    CHECK(fabsf(rail_set_bar(45.0f) - 1171.0f) <= 1.0f); /* and above it */
    CHECK(rail_set_bar(9.0f) > rail_set_bar(8.5f) && rail_set_bar(9.0f) < rail_set_bar(9.5f));
    CHECK(fabsf(inject_soi_btdc(6.5f) - 11.5f) <= 0.05f);
    CHECK(fabsf(inject_soi_btdc(17.0f) - 15.9f) <= 0.05f);
    CHECK(fabsf(inject_soi_btdc(45.0f) - 14.2f) <= 0.05f);
}

static void test_inject_dur(void)
{
    /* measured on the old ECU: energising time at fuel and rail pressure */
    CHECK(fabsf((float)inject_dur_us(11.4f, 941) - 513.5f) <= 6.0f);
    CHECK(fabsf((float)inject_dur_us(15.2f, 1039) - 567.1f) <= 6.0f);
    CHECK(fabsf((float)inject_dur_us(6.7f, 827) - 446.7f) <= 6.0f);
    CHECK(inject_dur_us(10, 0) == inject_dur_us(10, 100));
    CHECK(inject_dur_us(0, 1000) == 0);
}

/* Spin to phase, then run 2 cycles calling inject_edge on every edge. */
static void test_inject_once_per_cycle(void)
{
    crank_t c; crank_reset(&c);
    ecu_inj inj[ECU_NCYL]; memset(inj, 0, sizeof inj);
    uint32_t t = 0, t84 = 0; int tooth = 0, checked = 0;
    spin(&c, 1500, 232, &t, &tooth);         /* two whole revs teach the wheel */
    CHECK(crank_phased(&c));
    for (int i = 0; i < 232; i++) {
        inject_edge(&c, 20, 1000, inj);
        if (tooth == 12 && !checked) {         /* edge at 72 deg, SOI 90 - table(20 mg) */
            t84 = t;
            float ahead = 90.0f - inject_soi_btdc(20) - 72.0f;
            CHECK(fabsf((float)(inj[0].start_us - t84) - ahead * 1e6f / 9000.0f) <= 5.0f);
            checked = 1;
        }
        spin(&c, 1500, 1, &t, &tooth);
    }
    CHECK(checked);
    for (int k = 0; k < ECU_NCYL; k++)
        CHECK(inj[k].seq == 2);
}

static void test_inject_soi_in_gap(void)
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0, due = 0;
    spin(&c, 1500, 116, &t, &tooth);
    while (tooth != 0) spin(&c, 1500, 1, &t, &tooth);
    for (int i = 0; i < 232; i++) {
        due += inject_due(&c, 350.0f);
        due += inject_due(&c, 2.0f) * 100;    /* across the 720 wrap */
        spin(&c, 1500, 1, &t, &tooth);
    }
    CHECK(due == 2 + 200);
}

static void test_safety(void)
{
    CHECK(safety_check(1651, CRANK_F_NONE, 1, 1) == TRIP_OVERSPEED);
    CHECK(safety_check(1649, CRANK_F_NONE, 1, 1) == TRIP_NONE);
    CHECK(safety_check(1500, CRANK_F_GAP, 1, 0) == TRIP_NONE);
    CHECK(safety_check(1500, CRANK_F_GAP, 1, 1) == TRIP_SYNC);
    CHECK(safety_check(1500, CRANK_F_NONE, 0, 1) == TRIP_IGN);
    CHECK(safety_check(1700, CRANK_F_NONE, 0, 1) == TRIP_OVERSPEED);
}

static void test_faults(void)
{
    faults_t t; memset(&t, 0, sizeof t);
    faults_set(&t, 110, 3);
    faults_set(&t, 110, 3);
    CHECK(t.n == 1);
    for (uint32_t i = 0; i < FAULTS_MAX + 1; i++) faults_set(&t, 200 + i, 4);
    CHECK(t.n == FAULTS_MAX);
    faults_clear(&t, 110, 3);
    CHECK(t.n == FAULTS_MAX - 1);
    for (int i = 0; i < t.n; i++) CHECK(t.f[i].spn == 200u + i && t.f[i].fmi == 4);
}

static void test_j1939_id(void)
{
    CHECK(j1939_id(3, 61444, 234) == 0x0CF004EAu);
}

static void test_eec1(void)
{
    ecu_can f; j1939_eec1(&f, 1500);
    CHECK(f.id == 0x0CF00400u && f.len == 8);
    CHECK(f.data[3] == 0xE0 && f.data[4] == 0x2E);
    CHECK(f.data[0] == 0xFF && f.data[7] == 0xFF);
}

static void test_et1(void)
{
    ecu_can f;
    j1939_et1(&f, 90, 1);
    CHECK(f.id == 0x18FEEE00u && f.data[0] == 130);
    j1939_et1(&f, 90, 0);
    CHECK(f.data[0] == 0xFE);                    /* a failed sensor: "error", J1939-73 App. A */
    j1939_eflp1(&f, 400, 1, 0);                  /* level OK: SPN 111 at 100 % */
    CHECK(f.id == 0x18FEEF00u && f.data[3] == 100 && f.data[7] == 250);
    j1939_eflp1(&f, 400, 1, 1);                  /* level low: 0 % */
    CHECK(f.data[7] == 0);
    j1939_eflp1(&f, 400, 0, 0);                  /* oil sensor failed */
    CHECK(f.data[3] == 0xFE && f.data[0] == 0xFF);
}

static void test_dm1_single(void)
{
    faults_t t; memset(&t, 0, sizeof t);
    ecu_can f[4];
    CHECK(j1939_dm1(f, 4, &t, 0) == 1);
    CHECK(f[0].id == 0x18FECA00u && f[0].data[2] == 0 && f[0].data[5] == 0 && f[0].data[6] == 0xFF);
    faults_set(&t, 110, 3);
    CHECK(j1939_dm1(f, 4, &t, LAMP_AMBER) == 1);
    CHECK(f[0].len == 8 && f[0].data[0] == LAMP_AMBER && f[0].data[1] == 0xFF);
    CHECK(f[0].data[2] == 0x6E && f[0].data[3] == 0x00 && f[0].data[4] == 0x03 && f[0].data[5] == 0x01);
}

static void test_dm1_bam(void)
{
    faults_t t; memset(&t, 0, sizeof t);
    ecu_can f[4];
    faults_set(&t, 110, 3); faults_set(&t, 100, 4); faults_set(&t, 190, 0);
    CHECK(j1939_dm1(f, 4, &t, LAMP_RED) == 3);
    CHECK(f[0].id == j1939_id(7, 0xECFF, 0));
    CHECK(f[0].data[0] == 32 && f[0].data[1] == 14 && f[0].data[2] == 0 && f[0].data[3] == 2);
    CHECK(f[0].data[5] == 0xCA && f[0].data[6] == 0xFE && f[0].data[7] == 0x00);
    CHECK(f[1].id == j1939_id(7, 0xEBFF, 0) && f[1].data[0] == 1 && f[2].data[0] == 2);
    CHECK(f[1].data[1] == LAMP_RED && f[1].data[3] == 0x6E);
    CHECK(j1939_dm1(f, 2, &t, 0) == 0);       /* would not fit */
    faults_set(&t, 102, 4);                   /* 18 bytes: 3 packets, last one padded */
    CHECK(j1939_dm1(f, 4, &t, 0) == 4);
    CHECK(f[3].data[0] == 3 && f[3].data[4] == 0x01 && f[3].data[5] == 0xFF && f[3].data[7] == 0xFF);
}

static void test_dm1_spn_high(void)
{
    faults_t t; memset(&t, 0, sizeof t);
    ecu_can f[1];
    faults_set(&t, 520192, 5);
    j1939_dm1(f, 1, &t, 0);
    CHECK(f[0].data[2] == 0x00 && f[0].data[3] == 0xF0 && f[0].data[4] == (0xE0 | 5));
}

/* ---- whole-ECU tests through the four entry points ---- */

static uint32_t tick_t;
static int host_dead;                /* storage that never completes a write */
static int seals;                    /* saves the host has been asked for */

static void host_tick(ecu_io *io)
{
    ecu_tick_1ms(io, tick_t);
    ecu_background(io);
    if (io->nvm_save && !host_dead) { seals++; io->nvm_save = 0; }
}

static void ecu_up(ecu_io *io)
{
    memset(io, 0, sizeof *io);
    ecu_init(io);
    io->ignition = 1;
    io->v_clt = io->v_rail = io->v_boost = io->v_bts = 2.5f;
    /* at rest: no oil pressure, the EGR valve shut (0.5 V is the bottom of
     * a 0.5-4.5 V span). Mid-scale here would be an engine stopped with
     * 500 kPa of oil and a coasting valve half open: real faults (diag.h) */
    io->v_oil = io->v_egr = 0.5f;
    io->v_5v = 5.0f;
    io->v_bat = 13.5f;                     /* 12 V system (refs/field-evidence-2026-10-14.md) */
    ecu_nvm_load(io, NULL, NULL, 0);
    eol_record r;
    eol_default(&r);
    r.passed = 1;
    eol_seal(&r);
    ecu_eol_load(io, &r, &r);              /* a unit that passed the line */
    tick_t = 0;
    t_frac = 0;                          /* each test starts its edge clock clean */
    host_dead = 0;
    seals = 0;
}

static void ticks(ecu_io *io, int n, int drain)
{
    for (int i = 0; i < n; i++) {
        tick_t += 1000;
        host_tick(io);
        if (drain) io->can_n = 0;
    }
}

/* A failed oil or coolant sensor stops the set, so, as in KOEL's DSM sheet,
 * its fault is reported 2 s after the reading leaves its range (decisions
 * log 59); any other sensor's after SENS_FAULT_MS. A wait for either: */
#define SENS_STOP_TOTAL_MS 2000
#define SENS_SET_MS (SENS_STOP_TOTAL_MS + 50)

/* Edges at `rpm`, with 1 ms ticks interleaved when with_ticks. The last
 * DM1's lamp byte seen while spinning is kept in spin_lamps. */
static uint8_t spin_lamps;
static uint32_t spin_spn;            /* the last DM1 seen while spinning: its first DTC */
static uint8_t spin_fmi;
static uint8_t spin_bam_lamps;      /* the lamp byte of the last multi-frame DM1 */
static void ecu_spin(ecu_io *io, float rpm, int edges, uint32_t *t, int *tooth, int with_ticks)
{
    for (int i = 0; i < edges; i++) {
        int cam = next_edge(rpm, t, tooth);
        while (with_ticks && tick_t + 1000 <= *t) {
            tick_t += 1000;
            host_tick(io);
            for (int k = 0; k < io->can_n; k++)
                if (io->can[k].id == 0x18FECA00u) {
                    const uint8_t *d = io->can[k].data;
                    spin_lamps = d[0];
                    spin_spn = d[2] | d[3] << 8 | (uint32_t)(d[4] & 0xE0) << 11;
                    spin_fmi = d[4] & 0x1F;
                } else if ((io->can[k].id & 0x00FFFF00u) == 0x00EBFF00u && io->can[k].data[0] == 1)
                    spin_bam_lamps = io->can[k].data[1];   /* a BAM DM1's first packet */
            io->can_n = 0;
        }
        if (cam) ecu_cam_edge(io, *t - 10);
        ecu_crank_edge(io, *t);
    }
}

static void ecu_running(ecu_io *io, uint32_t *t, int *tooth)
{
    ecu_up(io);
    *t = 0; *tooth = 0;
    ecu_spin(io, 300, 174, t, tooth, 1);
    for (float rpm = 300; rpm < 1500; rpm *= 1.02f)    /* a real engine ramps */
        ecu_spin(io, rpm, 1, t, tooth, 1);
    ecu_spin(io, 1500, 116, t, tooth, 1);
}

/* Tick until the next DM1 and report whether its first DTC is `spn`
 * (0 = the empty "no fault" DTC). Its lamp byte is left in dm1_lamps. */
static uint8_t dm1_lamps, dm1_fmi;
static int dm1_first_spn(ecu_io *io, uint32_t spn)
{
    for (int i = 0; i < 1000; i++) {
        tick_t += 1000;
        host_tick(io);
        for (int k = 0; k < io->can_n; k++) {
            ecu_can *f = &io->can[k];
            if (f->id == 0x18FECA00u) {
                uint32_t got = f->data[2] | f->data[3] << 8 | (uint32_t)(f->data[4] & 0xE0) << 11;
                dm1_lamps = f->data[0];
                dm1_fmi = f->data[4] & 0x1F;
                io->can_n = 0;
                return got == spn;
            }
        }
        io->can_n = 0;
    }
    return 0;
}

/* Edges at `rpm`, ticks interleaved, for `dur` ms of simulated time. */
static void ecu_hold(ecu_io *io, float rpm, uint32_t dur, uint32_t *t, int *tooth)
{
    uint32_t end = tick_t + dur * 1000u;         /* tick_t is in us */
    while (tick_t < end)
        ecu_spin(io, rpm, 1, t, tooth, 1);
}

static int dtc_active(uint32_t spn, uint8_t fmi);

static void test_underspeed(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, 3000, &t, &tooth);          /* the setpoint ramp is over */
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1340, 3900, &t, &tooth);          /* 4 s, the sheet's speed rows */
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1340, 200, &t, &tooth);
    CHECK(io.fault_n == 1);
    CHECK(io.state == ECU_RUN);                      /* a warning, never a shutdown */
    ecu_hold(&io, 1410, 900, &t, &tooth);
    CHECK(io.fault_n == 1);
    ecu_hold(&io, 1410, 200, &t, &tooth);
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1340, 5200, &t, &tooth);           /* and one DM1 after it rose */
    const nvm_dtc *d = log_dtc_find(ecu_nvm_live(), SPN_SPEED, FMI_LOW_MODERATE);
    CHECK(d && (d->status & DTC_ACTIVE));
    CHECK(spin_lamps == LAMP_AMBER);                 /* the warning: not Protect */
}

/* Underspeed also stops the set, as the sheet's 190/1 (decisions log 60):
 * at or below 1310 rpm, the 25 kVA DSE's own underspeed stop, for the
 * sheet's 4 s, red + Protect, with the warning (190/18) beside it. 1320
 * rpm: the warning alone. Armed as the warning is. */
static void test_underspeed_stop(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, 3000, &t, &tooth);
    ecu_hold(&io, 1320, 4500, &t, &tooth);
    CHECK(dtc_active(SPN_SPEED, FMI_LOW_MODERATE) && !dtc_active(SPN_SPEED, 1));
    ecu_hold(&io, 1300, 3900, &t, &tooth);
    CHECK(!dtc_active(SPN_SPEED, 1));
    ecu_hold(&io, 1300, 200, &t, &tooth);
    CHECK(dtc_active(SPN_SPEED, 1) && io.state == ECU_RUN);    /* the DSE stops it, not us */
    ecu_hold(&io, 1300, 1000, &t, &tooth);
    CHECK((spin_bam_lamps & (LAMP_RED | LAMP_PROTECT)) == (LAMP_RED | LAMP_PROTECT));
    ecu_hold(&io, 1320, 20, &t, &tooth);
    CHECK(!dtc_active(SPN_SPEED, 1));                           /* heals at once */
}

/* ---- service link framing ---- */
static uint8_t msg_a[ISOTP_MAX], msg_b[ISOTP_MAX];

/* Send `n` bytes from one end to the other, frame by frame, the flow
 * control going back. `drop` = index of a consecutive frame to lose (0 none;
 * negative: that frame arrives twice).
 * Returns the length delivered, -1 if nothing arrived. */
static int isotp_pass(isotp_t *tx, isotp_t *rx, const uint8_t *m, uint16_t n, int drop)
{
    uint16_t got = 0;
    int delivered = -1, cf = 0;
    CHECK(isotp_send(tx, m, n) == 0);
    for (int guard = 0; guard < 2000; guard++) {
        ecu_can f;
        int moved = 0;
        if (isotp_next(tx, &f)) {
            moved = 1;
            CHECK(f.id == tx->tx_id && f.len == 8);
            if ((f.data[0] >> 4) == 2 && ++cf == drop)
                continue;                               /* lost on the bus */
            if (isotp_rx(rx, &f, msg_b, &got))
                delivered = got;
            if (cf == -drop && (f.data[0] >> 4) == 2 && isotp_rx(rx, &f, msg_b, &got))
                delivered = got;                        /* repeated on the bus */
        }
        if (isotp_next(rx, &f)) {                       /* flow control back */
            moved = 1;
            isotp_rx(tx, &f, msg_a, &got);
        }
        if (!moved)
            break;
    }
    return delivered;
}

static void test_isotp_roundtrip(void)
{
    static isotp_t a, b;
    isotp_init(&a, 0x7E0);
    isotp_init(&b, 0x7E8);
    static uint8_t m[ISOTP_MAX];
    for (int i = 0; i < ISOTP_MAX; i++) m[i] = (uint8_t)(i * 7 + 3);
    const uint16_t lens[] = { 1, 7, 8, ISOTP_MAX };
    for (int k = 0; k < 4; k++) {
        memset(msg_b, 0, sizeof msg_b);
        CHECK(isotp_pass(&a, &b, m, lens[k], 0) == lens[k]);
        CHECK(memcmp(msg_b, m, lens[k]) == 0);
    }
    CHECK(isotp_send(&a, m, ISOTP_MAX + 1) == -1);
    CHECK(isotp_send(&a, m, 0) == -1);
}

static void test_isotp_lost_cf(void)
{
    static isotp_t a, b;
    isotp_init(&a, 0x7E0);
    isotp_init(&b, 0x7E8);
    uint8_t m[100];
    for (int i = 0; i < 100; i++) m[i] = (uint8_t)i;
    CHECK(isotp_pass(&a, &b, m, 100, 3) == -1);       /* never a corrupted message */
    CHECK(isotp_pass(&a, &b, m, 100, -3) == -1);      /* nor a repeated frame's */
    m[0] = 0x5A;
    CHECK(isotp_pass(&a, &b, m, 100, 0) == 100);      /* the next one still arrives */
    CHECK(memcmp(msg_b, m, 100) == 0);
}

static void test_link_roundtrip(void)
{
    CHECK(crc16_ccitt((const uint8_t *)"123456789", 9) == 0x29B1);   /* CRC-16/CCITT-FALSE */
    static link_rx_t r;
    memset(&r, 0, sizeof r);
    uint8_t m[300], fr[310];
    for (int i = 0; i < 300; i++) m[i] = (uint8_t)(255 - i);
    uint16_t n = link_frame(m, 300, fr), len = 0;
    CHECK(n == 305 && fr[0] == 0x55);
    int whole = 0;
    for (uint16_t i = 0; i < n; i++)
        whole += link_feed(&r, fr[i], msg_b, &len);
    CHECK(whole == 1 && len == 300 && memcmp(msg_b, m, 300) == 0);
}

static void test_link_bad_crc(void)
{
    static link_rx_t r;
    memset(&r, 0, sizeof r);
    uint8_t m[10] = { 0x22, 0xF1, 0x8C }, fr[40];
    uint16_t len = 0;
    uint16_t n = link_frame(m, 3, fr);
    fr[n - 1] ^= 0x01;                                  /* corrupted on the wire */
    n += link_frame(m, 10, fr + n);
    int whole = 0;
    for (uint16_t i = 0; i < n; i++)
        whole += link_feed(&r, fr[i], msg_b, &len);
    CHECK(whole == 1 && len == 10);                      /* only the good one */
    uint8_t big[] = { 0x55, 0xFF, 0x0F };                /* 4095 + 1 would follow: too long */
    big[1] = 0x00; big[2] = 0x10;
    for (int i = 0; i < 3; i++) whole += link_feed(&r, big[i], msg_b, &len);
    n = link_frame(m, 3, fr);
    for (uint16_t i = 0; i < n; i++) whole += link_feed(&r, fr[i], msg_b, &len);
    CHECK(whole == 2 && len == 3);                       /* resynchronised on the next 0x55 */
}

/* ---- service core ---- */
static uint8_t rsp[600];

/* One UDS request over the USB link; returns the response length (0 none). */
static uint16_t uds(ecu_io *io, const uint8_t *req, uint16_t n)
{
    static link_rx_t r;
    uint8_t fr[80];
    uint16_t m = link_frame(req, n, fr), len = 0, got = 0;
    for (uint16_t i = 0; i < m; i += 64) {
        io->usb_in_n = (uint8_t)(m - i < 64 ? m - i : 64);
        memcpy(io->usb_in, fr + i, io->usb_in_n);
        tick_t += 1000;
        host_tick(io);
        io->can_n = 0;
    }
    for (uint16_t i = 0; i < io->usb_out_n; i++)
        if (link_feed(&r, io->usb_out[i], rsp, &len))
            got = len;
    io->usb_out_n = 0;
    return got;
}

#define UDS(io, ...) uds(io, (const uint8_t[]){ __VA_ARGS__ }, sizeof((const uint8_t[]){ __VA_ARGS__ }))

static void unlock(ecu_io *io)
{
    CHECK(UDS(io, 0x10, 0x03) >= 2 && rsp[0] == 0x50);
    CHECK(UDS(io, 0x27, 0x01) == 6 && rsp[0] == 0x67);
    uint32_t seed = rsp[2] | rsp[3] << 8 | rsp[4] << 16 | (uint32_t)rsp[5] << 24;
    uint32_t k = svc_key(seed);
    CHECK(UDS(io, 0x27, 0x02, (uint8_t)k, (uint8_t)(k >> 8), (uint8_t)(k >> 16),
              (uint8_t)(k >> 24)) == 2 && rsp[0] == 0x67);
}

static int nrc(uint16_t n, uint8_t sid, uint8_t code)
{
    return n == 3 && rsp[0] == 0x7F && rsp[1] == sid && rsp[2] == code;
}

static uint16_t direct(svc_t *s, const uint8_t *req, uint16_t n, uint32_t ms)
{
    return svc_handle(s, req, n, rsp, ms, ms * 1000u + 17, 1, NULL);
}
#define DIRECT(s, ms, ...) direct(s, (const uint8_t[]){ __VA_ARGS__ }, \
    sizeof((const uint8_t[]){ __VA_ARGS__ }), ms)

static uint32_t seed_of(void) { return rsp[2] | rsp[3] << 8 | rsp[4] << 16 | (uint32_t)rsp[5] << 24; }

static uint16_t key_req(svc_t *s, uint32_t k, uint32_t ms)
{
    const uint8_t q[] = { 0x27, 0x02, (uint8_t)k, (uint8_t)(k >> 8), (uint8_t)(k >> 16), (uint8_t)(k >> 24) };
    return direct(s, q, 6, ms);
}

static void test_svc_seed_key(void)
{
    static svc_t s;
    svc_init(&s, 0);
    CHECK(nrc(DIRECT(&s, 10, 0x27, 0x01), 0x27, 0x7F));      /* not in the default session */
    CHECK(DIRECT(&s, 10, 0x10, 0x03) == 6 && rsp[0] == 0x50 && rsp[1] == 0x03);
    CHECK(svc_handle(&s, (const uint8_t[]){ 0x27, 0x01 }, 2, rsp, 10, 0, 1, NULL) == 6
          && seed_of() != 0);                                  /* us 0: still not 0 */
    CHECK(nrc(key_req(&s, 0, 20), 0x27, 0x35));                /* a seed is out: wrong key 1 */
    for (int i = 0; i < 2; i++) {
        CHECK(DIRECT(&s, 30 + 20 * i, 0x27, 0x01) == 6);
        CHECK(nrc(key_req(&s, svc_key(seed_of()) + 1, 40 + 20 * i), 0x27, i == 0 ? 0x35 : 0x36));
    }
    CHECK(!svc_unlocked(&s));
    CHECK(DIRECT(&s, 4000, 0x3E, 0x00) == 2 && rsp[0] == 0x7E);
    CHECK(DIRECT(&s, 8000, 0x3E, 0x00) == 2);
    CHECK(nrc(DIRECT(&s, 10059, 0x27, 0x01), 0x27, 0x36));     /* locked out for 10 s */
    CHECK(DIRECT(&s, 10061, 0x27, 0x01) == 6);
    CHECK(key_req(&s, svc_key(seed_of()), 10062) == 2 && rsp[0] == 0x67 && rsp[1] == 0x02);
    CHECK(svc_unlocked(&s));
    CHECK(nrc(key_req(&s, 1, 10063), 0x27, 0x24));             /* no seed out */
    CHECK(DIRECT(&s, 10064, 0x3E, 0x80) == 0);                 /* suppressed response */
}

static void test_svc_timeout(void)
{
    static svc_t s;
    svc_init(&s, 0);
    CHECK(DIRECT(&s, 100, 0x10, 0x03) == 6);
    CHECK(DIRECT(&s, 100, 0x27, 0x01) == 6);
    CHECK(key_req(&s, svc_key(seed_of()), 100) == 2 && svc_unlocked(&s));
    svc_tick(&s, 5100, 1);
    CHECK(svc_session(&s) == 3 && svc_unlocked(&s));
    svc_tick(&s, 5101 + 1, 1);
    CHECK(svc_session(&s) == 1 && !svc_unlocked(&s));
}

static void test_svc_engine_turning(void)
{
    ecu_io io; uint32_t t = 0; int tooth = 0;
    ecu_up(&io);
    ticks(&io, 1, 1);
    ecu_spin(&io, 300, 174, &t, &tooth, 1);
    CHECK(io.state == ECU_CRANK);
    CHECK(nrc(UDS(&io, 0x10, 0x03), 0x10, 0x22));
    CHECK(nrc(UDS(&io, 0x10, 0x02), 0x10, 0x22));
    ecu_up(&io);
    t = 0; tooth = 0;
    ticks(&io, 1100, 1);                                       /* WAIT, no tooth for 1 s */
    CHECK(UDS(&io, 0x10, 0x03) == 6 && io.session == 3);
    tick_t = 1100000; t = tick_t;
    ecu_spin(&io, 300, 40, &t, &tooth, 1);                     /* someone cranks it */
    CHECK(io.session == 1);
}

static void eol_write_ok(ecu_io *io, const uint8_t *q, uint16_t n)
{
    io->eol_save = 0;
    CHECK(uds(io, q, n) == 3 && rsp[0] == 0x6E && rsp[1] == q[1] && rsp[2] == q[2]);
    CHECK(io->eol_save == 1);
}

static void test_eol_write_lock(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    unlock(&io);
    const uint8_t sn[] = { 0x2E, 0xF1, 0x8C, 'S', 'N', '0', '0', '0', '1' };
    eol_write_ok(&io, sn, sizeof sn);
    uint8_t tr[3 + 48] = { 0x2E, 0x01, 0x00 };
    float g[12] = { 1.01f, 1, 1, 1, 1, 0.99f, 0.02f, 0, 0, 0, 0, -0.01f };
    memcpy(tr + 3, g, 48);
    eol_write_ok(&io, tr, sizeof tr);
    CHECK(UDS(&io, 0x22, 0xF1, 0x8C) == 19 && rsp[0] == 0x62 && memcmp(rsp + 3, "SN0001\0", 7) == 0);
    CHECK(UDS(&io, 0x22, 0x01, 0x00) == 51 && memcmp(rsp + 3, g, 48) == 0);
    uint32_t len;
    const eol_record *img = ecu_eol_image(&len);
    CHECK(len == sizeof(eol_record) && eol_valid(img) && img->gain[0] == 1.01f);
    io.eol_save = 0;
    CHECK(UDS(&io, 0x31, 0x01, 0xF0, 0x00) == 4 && rsp[0] == 0x71 && io.eol_save == 1);
    CHECK(img->locked == 1);
    CHECK(nrc(uds(&io, sn, sizeof sn), 0x2E, 0x22));          /* locked */
    CHECK(UDS(&io, 0x22, 0x01, 0x01) == 6 && rsp[5] == 1);
    io.eol_save = 0;                                            /* the host saved it */
    CHECK(UDS(&io, 0x31, 0x01, 0xF0, 0x01) == 4 && img->locked == 0);
    eol_write_ok(&io, sn, sizeof sn);
}

static void test_eol_trim_range(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    unlock(&io);
    uint8_t tr[3 + 48] = { 0x2E, 0x01, 0x00 };
    float g[12] = { 1.2f, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0 };
    memcpy(tr + 3, g, 48);
    CHECK(nrc(uds(&io, tr, sizeof tr), 0x2E, 0x31));
    g[0] = 1; g[6] = 0.2f;
    memcpy(tr + 3, g, 48);
    CHECK(nrc(uds(&io, tr, sizeof tr), 0x2E, 0x31));
    CHECK(nrc(UDS(&io, 0x2E, 0x01, 0x00, 1, 2), 0x2E, 0x13));   /* wrong length */
}

static void test_eol_missing_raises_628(void)
{
    ecu_io io;
    ecu_up(&io);
    static eol_record blank;
    memset(&blank, 0, sizeof blank);
    ecu_eol_load(&io, &blank, &blank);
    ticks(&io, 10, 1);
    const nvm_dtc *d = log_dtc_find(ecu_nvm_live(), 628, 13);
    CHECK(d && (d->status & DTC_ACTIVE));
    CHECK(near(io.clt_c, sens_convert(S_CLT, 2.5f), 1e-4f));     /* gain 1, offset 0 */
}

static void test_trim_applied(void)
{
    ecu_io io;
    ecu_up(&io);
    eol_record r;
    eol_default(&r);
    r.gain[S_CLT] = 1.05f;
    r.passed = 1;
    eol_seal(&r);
    ecu_eol_load(&io, &r, &r);
    ticks(&io, 10, 1);
    CHECK(near(io.clt_c, sens_convert(S_CLT, 2.5f * 1.05f), 1e-4f));
    CHECK(io.fault_n == 0);
}

static void test_boot_request(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    CHECK(UDS(&io, 0x10, 0x03) == 6);
    CHECK(nrc(UDS(&io, 0x10, 0x02), 0x10, 0x33));              /* not unlocked */
    CHECK(io.boot_req == 0);
    unlock(&io);
    CHECK(UDS(&io, 0x10, 0x02) == 6 && rsp[0] == 0x50 && rsp[1] == 0x02);
    CHECK(io.boot_req == 1);
    CHECK(UDS(&io, 0x11, 0x01) == 2 && rsp[0] == 0x51 && io.reset_req == 1);
}

static void test_reset_refused_running(void)          /* final review C1 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    CHECK(nrc(UDS(&io, 0x11, 0x01), 0x11, 0x22));
    CHECK(io.reset_req == 0);
}

static void test_can2_lost_fc(void)                   /* final review I2 */
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    ecu_can f = { 0x7E0, 8, { 0x03, 0x22, 0xF1, 0x8C, 0xAA, 0xAA, 0xAA, 0xAA } };
    ecu_can2_rx(&io, &f);                                       /* a 19-byte answer: first frame */
    ticks(&io, 5, 1);
    io.can2_n = 0;                                              /* its flow control never comes */
    ticks(&io, 2000, 1);
    ecu_can tp = { 0x7E0, 8, { 0x02, 0x3E, 0x00, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA } };
    ecu_can2_rx(&io, &tp);                                      /* the tester starts again */
    ticks(&io, 2, 1);
    CHECK(io.can2_n >= 1 && io.can2[0].data[0] == 0x02 && io.can2[0].data[1] == 0x7E);
}

/* ---- the fault memory for KOEL's tester: UDS 0x19 / 0x14 / F181, as the
 * old Bosch ECU answers them (refs/field-evidence-2026-12-02.md;
 * decisions log 57) ---- */
static void test_dtc_code_table(void)
{
    /* the four codes the old ECU was seen to send keep Bosch's bytes */
    CHECK(dtc_code(168, 18) == 0x056204u);          /* P0562, battery low */
    CHECK(dtc_code(97, 31) == 0x226505u);           /* P2265, water in fuel */
    CHECK(dtc_code(2791, 5) == 0x048705u);          /* P0487, EGR open load */
    CHECK(dtc_code(27, 3) == 0x040600u);            /* P0406, EGR position high */
    /* the rest: SAE J2012 codes, the J1939 FMI as the failure-type byte */
    static const struct { uint32_t spn; uint8_t fmi; uint32_t code; } t[] = {
        { 110, 3, 0x011803 }, { 110, 4, 0x011704 }, { 110, 16, 0x021710 }, { 110, 0, 0x021700 },
        { 100, 3, 0x052303 }, { 100, 4, 0x052204 }, { 100, 2, 0x052102 },
        { 157, 3, 0x019303 }, { 157, 4, 0x019204 }, { 157, 7, 0x008907 },
        { 102, 3, 0x023803 }, { 102, 4, 0x023704 }, { 27, 4, 0x040504 },
        { 105, 3, 0x011303 }, { 105, 4, 0x011204 },
        { 190, 0, 0x021900 }, { 190, 16, 0x021910 }, { 190, 8, 0x033508 }, { 190, 18, 0x050612 },
        { 636, 2, 0x033602 }, { 168, 16, 0x056310 }, { 111, 18, 0x256012 },
        { 1347, 5, 0x000105 }, { 1347, 6, 0x000406 },
        { 2791, 0, 0x040400 }, { 2791, 7, 0x040407 }, { 2791, 6, 0x049006 },
        { 520192, 0, 0x214800 }, { 520192, 16, 0x214810 }, { 520192, 18, 0x214712 },
        { 628, 13, 0x06020D },
        /* the sheet's stops taken on 9 Dec (decisions log 60): the code of
         * the warning beside them, told apart by the failure-type byte */
        { 190, 1, 0x050601 }, { 158, 0, 0x056300 }, { 158, 1, 0x056201 },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        CHECK(dtc_code(t[i].spn, t[i].fmi) == t[i].code);
    CHECK(dtc_code(9999, 1) == 0x1FFF01u);          /* unmapped: P1FFF, never hidden */
    CHECK(dtc_code(970, 31) == 0x1FFF1Fu);          /* the stop switch: no SAE J2012 code */
}

static void test_uds_read_dtcs_empty(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 10, 1);
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 3 && rsp[0] == 0x59 && rsp[1] == 0x02 && rsp[2] == 0xAF);
}

static void test_uds_read_dtcs_status(void)
{
    ecu_io io;
    ecu_up(&io);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);        /* 110/3 failing */
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 7 && rsp[0] == 0x59 && rsp[2] == 0xAF);
    CHECK(rsp[3] == 0x01 && rsp[4] == 0x18 && rsp[5] == 0x03);   /* P0118, FMI 3 */
    CHECK(rsp[6] == 0xAF);      /* now, this cycle, pending, confirmed, since the clear, lamp */
    io.v_clt = 2.5f; ticks(&io, 150, 1);                 /* healed, the same ignition cycle */
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 7 && rsp[6] == 0x2E);
    CHECK(UDS(&io, 0x19, 0x02, 0x01) == 3);              /* "failing now" only: none */
    io.ignition = 0; ticks(&io, IGN_OFF_MS + 100, 1);    /* the cycle ends, never ran */
    io.ignition = 1; ticks(&io, 10, 1);
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 7 && rsp[6] == 0x28);   /* stored, nothing recent */
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);        /* failing again ... */
    io.ignition = 0; ticks(&io, IGN_OFF_MS + 100, 1);    /* ... when the cycle ends */
    io.ignition = 1; ticks(&io, 10, 1);                  /* not yet seen again */
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 7 && rsp[6] == 0x2C);   /* carried: pending */
}

static void test_uds_read_dtcs_nrc(void)
{
    ecu_io io;
    ecu_up(&io);
    CHECK(nrc(UDS(&io, 0x19), 0x19, 0x13));
    CHECK(nrc(UDS(&io, 0x19, 0x01, 0xAF), 0x19, 0x12));  /* only 02, the tester's */
    CHECK(nrc(UDS(&io, 0x19, 0x02), 0x19, 0x13));
}

static void test_uds_read_dtcs_on_can(void)           /* the tester's own frame */
{
    ecu_io io;
    ecu_up(&io);
    io.v_egr = 4.95f; ticks(&io, 150, 1);                /* 27/3: Bosch's P0406 */
    io.can2_n = 0;
    ecu_can f = { 0x7E0, 8, { 0x03, 0x19, 0x02, 0xAF, 0x00, 0x00, 0x00, 0x00 } };
    ecu_can2_rx(&io, &f);
    CHECK(io.can2_n == 1 && io.can2[0].id == 0x7E8);
    const uint8_t want[8] = { 0x07, 0x59, 0x02, 0xAF, 0x04, 0x06, 0x00, 0xAF };
    CHECK(memcmp(io.can2[0].data, want, 8) == 0);
}

static void test_uds_clear_dtcs(void)
{
    ecu_io io;
    ecu_up(&io);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);
    io.v_clt = 2.5f; ticks(&io, 150, 1);                 /* 110/3: stored, healed */
    io.v_egr = 4.95f; ticks(&io, 150, 1);                /* 27/3: still failing */
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 11);
    ticks(&io, SAVE_GAP_S * 1000 + 1000, 1);             /* the faults' own saves done */
    int saved = seals;
    ticks(&io, SAVE_GAP_S * 1000 + 1000, 1);
    CHECK(seals == saved);                               /* nothing else waiting to save */
    CHECK(UDS(&io, 0x14, 0xFF, 0xFF, 0xFF) == 1 && rsp[0] == 0x54);
    CHECK(log_event_at(ecu_nvm_live(), 0) && log_event_at(ecu_nvm_live(), 0)->code == EV_UDS_CLEAR);
    ticks(&io, SAVE_GAP_S * 1000 + 1000, 1);
    CHECK(seals > saved);              /* on flash within the fault memory's rate limit */
    CHECK(UDS(&io, 0x19, 0x02, 0xAF) == 7 && rsp[3] == 0x04 && rsp[4] == 0x06);   /* the one failing */
    CHECK(nrc(UDS(&io, 0x14, 0xFF, 0xFF), 0x14, 0x13));
    CHECK(nrc(UDS(&io, 0x14, 0x01, 0x18, 0x03), 0x14, 0x31));   /* one DTC: all or nothing */
}

static void test_uds_software_id(void)
{
    ecu_io io;
    ecu_up(&io);
    CHECK(UDS(&io, 0x22, 0xF1, 0x81) == 35 && rsp[0] == 0x62 && rsp[1] == 0xF1 && rsp[2] == 0x81);
#ifdef ECU_MODEL
    const char *want = "ECU25KVA V1.00 MODEL";      /* the build generated from the models */
#else
    const char *want = "ECU25KVA V1.00 REF";        /* the hand-written reference build */
#endif
    CHECK(memcmp(rsp + 3, want, strlen(want)) == 0);
    int zeros = 1;
    for (size_t i = 3 + strlen(want); i < 35; i++)
        zeros &= rsp[i] == 0;
    CHECK(zeros);                                   /* zero-padded to 32, as Bosch's */
}

static void test_stopped_after_long_rest(void)         /* final review I3 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.ignition = 0;                                            /* stopped, and stays off */
    ticks(&io, 2000, 1);
    CHECK(io.state == ECU_SHUTDOWN);
    for (int min = 1; min <= 40; min++) {
        ticks(&io, 60000, 1);
        if (min == 30 || min == 37 || min == 40)
            CHECK(UDS(&io, 0x10, 0x03) == 6 && UDS(&io, 0x10, 0x01) == 6);
    }
}

static int dtc_active(uint32_t spn, uint8_t fmi)
{
    const nvm_dtc *d = log_dtc_find(ecu_nvm_live(), spn, fmi);
    return d && (d->status & DTC_ACTIVE);
}

static void test_eol_partial_keeps_628(void)            /* final review I4 */
{
    ecu_io io;
    ecu_up(&io);
    static eol_record blank;
    memset(&blank, 0, sizeof blank);
    ecu_eol_load(&io, &blank, &blank);
    ticks(&io, 1100, 1);
    unlock(&io);
    const uint8_t sn[] = { 0x2E, 0xF1, 0x8C, 'S', 'N', '7' };
    eol_write_ok(&io, sn, sizeof sn);                           /* the station stops here */
    ticks(&io, 2, 1);
    CHECK(dtc_active(628, 13));                                 /* not through the line */
    const uint8_t pass[] = { 0x2E, 0x01, 0x01, 4, 1 };
    eol_write_ok(&io, pass, sizeof pass);
    ticks(&io, 2, 1);
    CHECK(!dtc_active(628, 13));
}

/* USB requests change state the interrupts share (the service core, the
 * fault table): they are served at tick priority, never from the
 * preemptible background. */
static void test_usb_served_in_tick(void)              /* final review I5 */
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    uint8_t fr[16];
    io.usb_in_n = (uint8_t)link_frame((const uint8_t[]){ 0x3E, 0x00 }, 2, fr);
    memcpy(io.usb_in, fr, io.usb_in_n);
    ecu_background(&io);
    CHECK(io.usb_out_n == 0 && io.usb_in_n != 0);
    tick_t += 1000;
    ecu_tick_1ms(&io, tick_t);
    CHECK(io.usb_out_n == 7 && io.usb_in_n == 0);
}

/* A write landing while the host is still saving: the image being saved
 * does not change under it, and the new one is asked for once it is done. */
static void test_eol_save_handshake(void)              /* final review I6 */
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    unlock(&io);
    io.eol_save = 0;
    CHECK(UDS(&io, 0x2E, 0xF1, 0x8C, 'A') == 3 && io.eol_save == 1);
    uint32_t len;
    const eol_record *img = ecu_eol_image(&len);
    eol_record saving = *img;                                   /* the host is writing this */
    CHECK(UDS(&io, 0x2E, 0xF1, 0x8C, 'B') == 3);                /* meanwhile, on CAN2 or USB */
    CHECK(memcmp(img, &saving, sizeof saving) == 0);            /* stable while it writes */
    io.eol_save = 0;                                            /* copies a and b done */
    ticks(&io, 1, 1);
    CHECK(io.eol_save == 1 && img->serial[0] == 'B' && eol_valid(img));
}

/* CRC-32 is affine: one sniffed seed and key gave the key for any seed,
 * without the secret. The key is now SipHash-2-4 under SEC_SECRET. */
static void test_siphash_key(void)                     /* final review I7 */
{
    uint8_t k[16], m[15];
    for (int i = 0; i < 16; i++) k[i] = (uint8_t)i;
    for (int i = 0; i < 15; i++) m[i] = (uint8_t)i;
    CHECK(siphash24(k, m, 15) == 0xa129ca6149be45e5ull);        /* the SipHash paper's example */
    CHECK(siphash24(k, m, 0) == 0x726fdb47dd0e0e31ull);         /* reference vector 0 */
    const uint8_t sec[16] = SEC_SECRET;
    const uint8_t seed[4] = { 0x78, 0x56, 0x34, 0x12 };
    CHECK(svc_key(0x12345678u) == (uint32_t)siphash24(sec, seed, 4));
    /* the affine relation that broke the CRC key no longer holds */
    uint32_t s1 = 0x1111u, s2 = 0x2222u;
    uint8_t z[20] = { 0 }, d[20] = { 0 };
    d[0] = (uint8_t)(s1 ^ s2); d[1] = (uint8_t)((s1 ^ s2) >> 8);
    CHECK((svc_key(s1) ^ nvm_crc32(d, 20) ^ nvm_crc32(z, 20)) != svc_key(s2));
}

static void test_can2_read(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 1100, 1);
    static isotp_t tester;
    isotp_init(&tester, 0x7E0);
    ecu_can f;
    CHECK(isotp_send(&tester, (const uint8_t[]){ 0x22, 0xF1, 0x8C }, 3) == 0);
    CHECK(isotp_next(&tester, &f));
    ecu_can other = f;
    other.id = 0x7E1;
    ecu_can2_rx(&io, &other);                                   /* not ours */
    ecu_can2_rx(&io, &f);
    uint16_t len = 0;
    int got = 0;
    for (int ms = 0; ms < 20 && !got; ms++) {
        ticks(&io, 1, 1);
        for (int k = 0; k < io.can2_n; k++) {
            CHECK(io.can2[k].id == 0x7E8);
            got |= isotp_rx(&tester, &io.can2[k], rsp, &len);
        }
        io.can2_n = 0;
        if (isotp_next(&tester, &f))                            /* flow control */
            ecu_can2_rx(&io, &f);
    }
    CHECK(got && len == 19 && rsp[0] == 0x62);
}

static void test_ecu_start(void)
{
    ecu_io io; uint32_t t = 0; int tooth = 0;
    ecu_up(&io);
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_WAIT);
    ecu_spin(&io, 300, 232, &t, &tooth, 1);  /* the cam wheel is learned at edge 174 */
    CHECK(io.state == ECU_CRANK);
    CHECK(io.synced);
    CHECK(io.inj[0].seq + io.inj[1].seq + io.inj[2].seq > 0);
    ecu_spin(&io, 600, 116, &t, &tooth, 1);
    CHECK(io.state == ECU_RUN);
}

static void test_ecu_overspeed_edge(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    CHECK(io.state == ECU_RUN);
    float rpm = 1500; int tripped = 0;
    while (rpm < 1700 && !tripped) {
        ecu_spin(&io, rpm, 1, &t, &tooth, 0);
        if (io.rpm > OVERSPEED_RPM) {
            CHECK(io.state == ECU_SHUTDOWN);
            tripped = 1;
        } else {
            CHECK(io.state == ECU_RUN);
        }
        rpm += 1;
    }
    CHECK(tripped);
    uint32_t seq[ECU_NCYL];
    for (int k = 0; k < ECU_NCYL; k++) { CHECK(io.inj[k].dur_us == 0); seq[k] = io.inj[k].seq; }
    ecu_spin(&io, 1700, 116, &t, &tooth, 0);
    for (int k = 0; k < ECU_NCYL; k++) CHECK(io.inj[k].seq == seq[k]);
    tick_t = t;
    CHECK(dm1_first_spn(&io, SPN_SPEED));
    CHECK(dm1_lamps == (LAMP_RED | LAMP_PROTECT));   /* the DSE shuts down on Protect */
}

static void test_ecu_ignition(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.ignition = 0;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_SHUTDOWN);
    CHECK(io.fault_n == 0);
    CHECK(dm1_first_spn(&io, 0));
    ticks(&io, IGN_OFF_MS, 1);
    io.ignition = 1;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_WAIT);
}

static void test_ecu_shutdown_valve_closed(void)      /* final review C1 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.ignition = 0;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_SHUTDOWN && near(io.meter_duty, mu_ff(METER_CLOSED, io.v_bat), 1e-6f));
}

static void test_ecu_tick_before_edge(void)           /* final review I1 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    float fuel = io.fuel_mg;
    ecu_tick_1ms(&io, t - 5);                 /* tick stamped just before the last edge */
    CHECK(io.rpm > 1400.0f);
    CHECK(fabsf(io.fuel_mg - fuel) < 2.0f);
}

static void test_crank_after_pause(void)              /* final review I2 */
{
    crank_t c; crank_reset(&c);
    crank_edge(&c, 1000);                     /* stray edge while waiting */
    crank_edge(&c, 2000);
    uint32_t t = 30000000; int tooth = 0, n = 0;
    while (!crank_synced(&c) && n < 300) { spin(&c, 150, 1, &t, &tooth); n++; }
    CHECK(n <= 118);
}

static void test_ecu_ignition_dip_keeps_latch(void)   /* final review I3 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    io.ignition = 0;
    ecu_spin(&io, 1400, 2, &t, &tooth, 1);     /* still turning */
    io.ignition = 1;
    ecu_spin(&io, 1400, 116, &t, &tooth, 1);
    CHECK(io.state == ECU_SHUTDOWN);
    uint32_t seq0 = io.inj[0].seq;
    ecu_spin(&io, 1400, 116, &t, &tooth, 1);
    CHECK(io.inj[0].seq == seq0);
    /* stopped, and the ignition held off long enough: the latch clears */
    io.ignition = 0;
    tick_t = t;
    ticks(&io, IGN_OFF_MS + 60, 1);
    io.ignition = 1;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_WAIT);
}

static void test_ecu_crank_loss(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    ticks(&io, 49, 1);
    CHECK(io.state == ECU_RUN);
    ticks(&io, 2, 1);
    CHECK(io.state == ECU_SHUTDOWN);
    CHECK(dm1_first_spn(&io, SPN_POS));
    CHECK(dm1_lamps == (LAMP_RED | LAMP_PROTECT));
}

/* A failed oil or coolant sensor stops the set, as in KOEL's DSM sheet
 * (decisions log 59): its DTC 2 s after the reading leaves its range, with
 * red + Protect, on which the DSE shuts down. A shorter glitch reports
 * nothing; back in range, the DTC drops at once. Any other sensor's fault
 * is still a warning, at once. */
static void test_ecu_oil_clt_sensor_stop(void)
{
    ecu_io io; ecu_up(&io);
    struct { float *v; float bad; uint32_t spn; uint8_t fmi; } k[] = {
        { &io.v_clt, 4.95f, 110, 3 }, { &io.v_clt, 0.0f, 110, 4 },
        { &io.v_oil, 4.95f, 100, 3 }, { &io.v_oil, 0.0f, 100, 4 },
    };
    for (int i = 0; i < 4; i++) {
        float good = *k[i].v;
        *k[i].v = k[i].bad; ticks(&io, SENS_STOP_TOTAL_MS - 500, 1);
        CHECK(log_dtc_find(ecu_nvm_live(), k[i].spn, k[i].fmi) == NULL);   /* 1.5 s: nothing */
        *k[i].v = good;     ticks(&io, 150, 1);
        *k[i].v = k[i].bad; ticks(&io, SENS_STOP_TOTAL_MS - 10, 1);
        CHECK(!dtc_active(k[i].spn, k[i].fmi));                            /* not yet */
        ticks(&io, 20, 1);
        CHECK(dtc_active(k[i].spn, k[i].fmi));
        CHECK(dm1_first_spn(&io, k[i].spn) && dm1_fmi == k[i].fmi);
        CHECK(dm1_lamps == (LAMP_RED | LAMP_PROTECT));     /* the DSE shuts down on Protect */
        CHECK(io.state != ECU_SHUTDOWN);                   /* it stops the set, not us */
        *k[i].v = good;     ticks(&io, 150, 1);
        CHECK(!dtc_active(k[i].spn, k[i].fmi) && io.fault_n == 0);         /* back: dropped */
    }
    io.v_boost = 4.95f; ticks(&io, 150, 1);                /* another sensor: at once, a warning */
    CHECK(dm1_first_spn(&io, 102) && dm1_fmi == 3 && dm1_lamps == LAMP_AMBER);
}

/* The rail pressure sensor stops the set too: the sheet's fuel-rack
 * position (1210/3, /4), 0.5 s (decisions log 60). 157/3 or /4 half a
 * second after the reading leaves its range, red + Protect; a shorter
 * glitch, nothing; back in range, dropped at once. */
static void test_rail_sensor_stop(void)
{
    ecu_io io; ecu_up(&io);
    io.v_rail = 4.95f; ticks(&io, 300, 1);
    io.v_rail = 2.5f;  ticks(&io, 150, 1);
    CHECK(log_dtc_find(ecu_nvm_live(), 157, 3) == NULL);           /* 0.3 s: nothing */
    io.v_rail = 0.0f;  ticks(&io, 490, 1);
    CHECK(!dtc_active(157, 4));
    ticks(&io, 20, 1);
    CHECK(dtc_active(157, 4));
    CHECK(dm1_first_spn(&io, 157) && dm1_fmi == 4 && dm1_lamps == (LAMP_RED | LAMP_PROTECT));
    io.v_rail = 2.5f;  ticks(&io, 150, 1);
    CHECK(!dtc_active(157, 4));
}

/* DM1's lamps follow KOEL's DSM sheet (decisions log 59, 60): each fault
 * the sheet stops the engine on, as this ECU detects it, is red + Protect,
 * on which the DSE shuts down; every other is amber. */
static void test_lamps_sheet_stops(void)
{
    static const struct { uint32_t spn; uint8_t fmi, stop; } k[] = {
        { 190, 0, 1 }, { 190, 1, 1 }, { 190, 8, 1 }, { 190, 16, 0 }, { 190, 18, 0 },
        { 636, 2, 1 }, { 520192, 0, 1 }, { 520192, 16, 0 }, { 520192, 18, 0 },
        { 110, 0, 1 }, { 110, 3, 1 }, { 110, 4, 1 }, { 110, 16, 0 }, { 111, 18, 0 },
        { 100, 2, 1 }, { 100, 3, 1 }, { 100, 4, 1 },
        { 157, 3, 1 }, { 157, 4, 1 }, { 157, 7, 1 }, { 1347, 5, 1 }, { 1347, 6, 1 },
        { 158, 0, 1 }, { 158, 1, 1 }, { 970, 31, 1 },
        { 168, 16, 0 }, { 168, 18, 0 }, { 2791, 0, 0 }, { 2791, 5, 0 }, { 2791, 6, 0 },
        { 2791, 7, 0 }, { 27, 3, 0 }, { 27, 4, 0 }, { 102, 3, 0 }, { 105, 4, 0 },
        { 97, 31, 0 }, { 628, 13, 0 },
    };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        faults_t t; memset(&t, 0, sizeof t);
        faults_set(&t, k[i].spn, k[i].fmi);
        uint8_t want = k[i].stop ? (LAMP_RED | LAMP_PROTECT) : LAMP_AMBER;
        if (fault_lamps(&t) != want)
            printf("   lamps for %lu/%u\n", (unsigned long)k[i].spn, k[i].fmi);
        CHECK(fault_lamps(&t) == want);
    }
}

static void test_ecu_wdg(void)
{
    ecu_io io; ecu_up(&io);
    uint8_t last = io.wdg; int since = 0, bad = 0, changes = 0;
    for (int i = 0; i < 100; i++) {
        ticks(&io, 1, 1);
        since++;
        if (io.wdg != last) { bad += since != 5; since = 0; changes++; last = io.wdg; }
    }
    CHECK(changes == 20);
    CHECK(bad == 0);
}

static void test_ecu_can_rates(void)
{
    ecu_io io; ecu_up(&io);
    int eec1 = 0, et1 = 0, efl = 0, dm1 = 0;
    for (int i = 0; i < 1000; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++) {
            uint32_t pgn = io.can[k].id >> 8 & 0xFFFF;
            eec1 += pgn == 0xF004; et1 += pgn == 0xFEEE; efl += pgn == 0xFEEF; dm1 += pgn == 0xFECA;
        }
        io.can_n = 0;
    }
    CHECK(eec1 == 50 && et1 == 1 && efl == 2 && dm1 == 1);
    CHECK(io.can_drops == 0);
}

static void test_ecu_can_overflow(void)
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 1000, 0);
    CHECK(io.can_n == ECU_CANQ);
    CHECK(io.can_drops > 0);
}

static void test_ecu_sensor_fault_clears(void)
{
    ecu_io io; ecu_up(&io);
    io.v_oil = 0.1f;  ticks(&io, SENS_SET_MS, 1);
    CHECK(io.fault_n == 1);
    io.v_oil = 0.5f;  ticks(&io, 101, 1);     /* at rest (2.5 V, 500 kPa, would be 100/2) */
    CHECK(io.fault_n == 0);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);
    CHECK(io.fault_n == 1);
    io.v_clt = 2.5f;  ticks(&io, 101, 1);
    CHECK(io.fault_n == 0);
    io.v_boost = 4.95f; ticks(&io, 101, 1);              /* any other sensor: at once */
    CHECK(io.fault_n == 1);
    io.v_boost = 2.5f;  ticks(&io, 101, 1);
    CHECK(io.fault_n == 0);
}

/* ---- SME review findings (C = critical, I = important) ---- */

static void test_inject_cancel_visible(void)          /* C1 */
{
    ecu_inj inj[ECU_NCYL] = { { 100, 1500, 4 }, { 0, 0, 2 }, { 0, 0, 0 } };
    inject_cancel(inj);
    CHECK(inj[0].dur_us == 0 && inj[0].seq == 5);      /* a live command: seq moves */
    CHECK(inj[1].seq == 2 && inj[2].seq == 0);         /* nothing pending: unchanged */
    inject_cancel(inj);
    CHECK(inj[0].seq == 5);
}

static void test_crank_poll_before_last(void)         /* C2 */
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 1500, 150, &t, &tooth);
    crank_poll(&c, t - 5);
    CHECK(crank_fault(&c) == CRANK_F_NONE && crank_synced(&c));
}

static void test_crank_stray_cam(void)                /* I1 */
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 600, 232, &t, &tooth);
    spin(&c, 600, 232, &t, &tooth);                    /* a clean cycle confirms the wheel */
    while (tooth != 20) spin(&c, 600, 1, &t, &tooth);  /* rev 0, edge 20 */
    CHECK(crank_phased(&c));
    crank_cam(&c, t + 5);                              /* noise */
    while (tooth != 58) spin(&c, 600, 1, &t, &tooth);  /* past the next gap */
    CHECK(!crank_phased(&c));
    while (tooth != 0) spin(&c, 600, 1, &t, &tooth);   /* real cam, then gap */
    CHECK(crank_phased(&c) && crank_angle(&c) == 0.0f);
}

/* The cam wheel is learned, whatever its segments (decisions log 39). */
static int phase_wheel(const int *w, int n, int revs, crank_t *c, uint32_t *t, int *tooth)
{
    crank_reset(c);
    *t = 0; *tooth = 0;
    wheel = w; wheel_n = n;
    int at = -1;
    for (int i = 0; i < revs * 58; i++) {
        spin(c, 600, 1, t, tooth);
        if (at < 0 && crank_phased(c))
            at = i + 1;
    }
    return at;
}

static void test_cam_three_plus_one(void)
{
    /* three segments in one revolution, one in the other: the marker is the
     * three, so the revolution after it (from tooth 58) is rev 0 */
    static const int w[] = {10, 50, 55, 90};
    crank_t c; uint32_t t; int tooth;
    int at = phase_wheel(w, 4, 3, &c, &t, &tooth);
    CHECK(at == 174);                         /* G1 partial, two whole revs, decided */
    for (int k = 0; k < 4 * 116; k++) {       /* four cycles: always phased, same angle */
        spin(&c, 600, 1, &t, &tooth);
        if (tooth == 58) CHECK(crank_phased(&c) && crank_angle(&c) == 0.0f);
        if (tooth == 0)  CHECK(crank_phased(&c) && crank_angle(&c) == 360.0f);
    }
    wheel = 0;
}

static void test_cam_two_two(void)
{
    /* two and two: the first edges sit 2 teeth apart (alike), the last ones
     * far apart, so the earlier last edge marks the revolution */
    static const int w[] = {10, 15, 70, 108};
    crank_t c; uint32_t t; int tooth;
    int at = phase_wheel(w, 4, 4, &c, &t, &tooth);
    CHECK(at > 0 && at <= 232);
    for (int k = 0; k < 4 * 116; k++) {
        spin(&c, 600, 1, &t, &tooth);
        if (tooth == 58) CHECK(crank_phased(&c) && crank_angle(&c) == 0.0f);
    }
    wheel = 0;
}

static void test_cam_alike_never_phases(void)
{
    /* the same edge in both revolutions: no way to tell them apart, so no
     * phase -- not injecting beats injecting 360 deg out */
    static const int w[] = {20, 78};
    crank_t c; uint32_t t; int tooth;
    CHECK(phase_wheel(w, 2, 12, &c, &t, &tooth) < 0);
    CHECK(crank_synced(&c));
    wheel = 0;
}

static void test_cam_noise_while_learning(void)
{
    /* one-segment wheel; a stray cam edge in the first revolution it learns
     * from makes it learn the wrong revolution. The first miss forgets it
     * (never confirmed), and it relearns from clean revolutions. */
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 600, 116, &t, &tooth);           /* G2: one whole rev, real cam in it */
    while (tooth != 20) spin(&c, 600, 1, &t, &tooth);
    crank_cam(&c, t + 5);                     /* noise in the next one */
    int wrong = 0;
    for (int k = 0; k < 8 * 58; k++) {
        spin(&c, 600, 1, &t, &tooth);
        if (tooth == 0 && crank_phased(&c) && crank_angle(&c) != 0.0f)
            wrong++;
    }
    CHECK(wrong <= 1);                        /* at most one wrong gap, then dropped */
    CHECK(crank_phased(&c));
    for (int k = 0; k < 2 * 116; k++) {
        spin(&c, 600, 1, &t, &tooth);
        if (tooth == 0) CHECK(crank_phased(&c) && crank_angle(&c) == 0.0f);
    }
}

static void test_sens_hold_while_bad(void)            /* I2 */
{
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f);
    for (int i = 0; i < 10; i++) sens_step_1ms(&s, v, 5.0f);
    v[S_CLT] = 5.1f; v[S_RAIL] = 0.0f;
    for (int i = 0; i < 50; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(fabsf(s.val[S_CLT] - 20.1f) <= 0.5f);
    CHECK(fabsf(s.val[S_RAIL] - 900.0f) <= 0.5f);
}

static void test_crank_glitch(void)                   /* I3 */
{
    crank_t c; crank_reset(&c);
    uint32_t t = 0; int tooth = 0;
    spin(&c, 1500, 150, &t, &tooth);
    while (tooth % 58 != 30) spin(&c, 1500, 1, &t, &tooth);
    crank_edge(&c, t + 200);                           /* 30 % into a 667 us tooth */
    CHECK(near(crank_rpm(&c), 1500, 0.005f));
    for (int i = 0; i < 70; i++) {
        spin(&c, 1500, 1, &t, &tooth);
        CHECK(near(crank_rpm(&c), 1500, 0.005f));
    }
    CHECK(crank_fault(&c) == CRANK_F_NONE);
}

static void test_gov_ramp(void)                       /* I4 */
{
    gov_t g; gov_reset(&g, 30, 400);
    CHECK(fabsf(gov_step(&g, 400, 0, 0, 0.001f) - 30.0f) <= 1.0f);   /* bumpless */
    for (int i = 1; i < 1000; i++) gov_step(&g, 400, 0, 0, 0.001f);
    CHECK(fabsf(g.set - (400 + GOV_RAMP_RPM_S)) <= 2.0f);
}

static void test_ecu_rpm_decays(void)                 /* I5 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.ignition = 0;
    ticks(&io, 60, 1);
    CHECK(io.rpm == 0.0f);
}

static void test_sens_clt_hot_not_short(void)         /* I6 */
{
    sens_t s; float v[S_N];
    sens_reset(&s); all_volts(v, 2.5f); v[S_CLT] = 0.15f;
    for (int i = 0; i < 200; i++) sens_step_1ms(&s, v, 5.0f);
    CHECK(s.fmi[S_CLT] == 0 && s.val[S_CLT] > 125.0f);
}

static void test_inject_lead(void)                    /* I7 */
{
    crank_t c; crank_reset(&c);
    ecu_inj inj = { 0, 0, 0 };
    uint32_t t = 0; int tooth = 0;
    spin(&c, 1500, 116, &t, &tooth);
    while (tooth != 0) spin(&c, 1500, 1, &t, &tooth);
    for (int i = 0; i < 116; i++) {
        if (inject_cyl(&c, 84.0f, 20, 1000, &inj))    /* SOI exactly on edge 14 */
            CHECK(inj.start_us - crank_last_us(&c) >= 100);
        spin(&c, 1500, 1, &t, &tooth);
    }
    CHECK(inj.seq == 1);
}

/* ---- production field fixes ---- */

static void test_ecu_lost_tooth(void)                 /* M1 */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    while (tooth % 58 != 20) ecu_spin(&io, 1500, 1, &t, &tooth, 1);
    next_edge(1500, &t, &tooth);              /* this tooth goes missing */
    ecu_spin(&io, 1500, 1, &t, &tooth, 0);
    CHECK(io.state == ECU_SHUTDOWN);
    tick_t = t;
    CHECK(dm1_first_spn(&io, SPN_POS));
}

static void test_ecu_ms_wrap(void)                    /* M2 */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, ECU_MS_WRAP - 100, 1);
    int last_eec1 = -1, last_dm1 = -1, bad = 0, seen = 0;
    for (int i = 0; i < 2000; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++) {
            uint32_t pgn = io.can[k].id >> 8 & 0xFFFF;
            if (pgn == 0xF004) { if (last_eec1 >= 0) bad += i - last_eec1 != 20; last_eec1 = i; seen++; }
            if (pgn == 0xFECA) { if (last_dm1 >= 0) bad += i - last_dm1 != 1000; last_dm1 = i; }
        }
        io.can_n = 0;
    }
    CHECK(seen >= 99 && last_dm1 >= 0);
    CHECK(bad == 0);
}

static void test_ecu_bam_not_split(void)              /* M5 */
{
    ecu_io io; ecu_up(&io);
    io.v_bts = 4.95f; io.v_egr = 0.1f; io.v_boost = 4.95f;    /* reported at once */
    ticks(&io, 150, 1);
    CHECK(io.fault_n == 3);
    ticks(&io, 850, 0);                       /* queue full when DM1 (a BAM) is due */
    CHECK(io.can_drops > 0);
    io.can_n = 0;
    int dt = 0;
    for (int i = 0; i < 300; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++) dt += (io.can[k].id >> 16 & 0xFF) == 0xEB;
        io.can_n = 0;
    }
    CHECK(dt == 0);
}

/* ---- persistent image ---- */

static nvm_image na, nb;

static void test_nvm_size(void) { CHECK(sizeof(nvm_image) <= 4096); }

static void test_crc32(void) { CHECK(nvm_crc32("123456789", 9) == 0xCBF43926u); }

/* The CRC must stay zlib's, bit for bit, whatever makes it fast: every
 * byte value from several running states (each table entry, if there is
 * a table), and a long buffer split at every kind of point (the
 * bootloader carries the CRC across 256-byte reads). */
static uint32_t crc32_bitwise(uint32_t crc, const uint8_t *b, uint32_t len)
{
    uint32_t c = ~crc;
    while (len--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}

static void test_crc32_matches_bitwise(void)
{
    static const uint32_t start[] = { 0, 0xFFFFFFFFu, 0x12345678u, 0xCBF43926u };
    int bad = 0;
    for (unsigned s = 0; s < sizeof start / sizeof start[0]; s++)
        for (int v = 0; v < 256; v++) {
            uint8_t b = (uint8_t)v;
            bad += nvm_crc32_more(start[s], &b, 1) != crc32_bitwise(start[s], &b, 1);
        }
    CHECK(bad == 0);
    static uint8_t buf[65536 + 7];
    uint32_t x = 0x9E3779B9u;
    for (unsigned i = 0; i < sizeof buf; i++) {     /* xorshift: every byte value, no pattern */
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        buf[i] = (uint8_t)(x >> 24);
    }
    uint32_t whole = crc32_bitwise(0, buf, sizeof buf);
    CHECK(nvm_crc32(buf, sizeof buf) == whole);
    static const uint32_t cut[] = { 0, 1, 3, 255, 256, 257, 4093, 65536, 65536 + 7 };
    for (unsigned i = 0; i < sizeof cut / sizeof cut[0]; i++)
        CHECK(nvm_crc32_more(nvm_crc32(buf, cut[i]), buf + cut[i], (uint32_t)sizeof buf - cut[i]) == whole);
    CHECK(nvm_crc32_more(0x5A5A5A5Au, buf, 0) == 0x5A5A5A5Au);   /* nothing to add: unchanged */
}

static void test_nvm_pick(void)
{
    nvm_fresh(&na); nvm_seal(&na);
    nb = na;        nvm_seal(&nb);
    CHECK(na.h.seq == 1 && nb.h.seq == 2);
    CHECK(nvm_pick(&na, &nb, sizeof na) == 1);
    CHECK(nvm_pick(&nb, &na, sizeof na) == 0);
    ((uint8_t *)&nb)[1000] ^= 1;
    CHECK(nvm_pick(&na, &nb, sizeof na) == 0);
    memset(&na, 0, sizeof na); memset(&nb, 0, sizeof nb);
    CHECK(nvm_pick(&na, &nb, sizeof na) == -1);
    nvm_fresh(&na); nvm_seal(&na);
    CHECK(nvm_pick(&na, &na, sizeof na - 1) == -1);   /* wrong length */
}

static void test_nvm_old_version(void)
{
    nvm_fresh(&na);
    na.h.version = 0;
    nvm_seal(&na);                            /* CRC correct for the old layout */
    CHECK(!nvm_valid(&na, sizeof na));
}

static void test_ecu_nvm_load(void)
{
    ecu_io io; ecu_up(&io);
    nvm_fresh(&na); na.c.starts = 7; nvm_seal(&na);
    memset(&nb, 0, sizeof nb);
    ecu_nvm_load(&io, &nb, &na, sizeof na);
    uint32_t len = 0;
    const nvm_image *img = ecu_nvm_image(&len);
    CHECK(len == sizeof(nvm_image));
    CHECK(img->c.starts == 7);                /* blank slot A ignored, slot B taken */
}

/* ---- events, counters, saves, watchdog ---- */

static const nvm_image *live(void) { return ecu_nvm_live(); }

static void test_log_ring(void)
{
    nvm_fresh(&na);
    for (int i = 1; i <= 70; i++) log_event(&na, (uint32_t)i, EV_CRANK, (uint16_t)i, 0);
    CHECK(na.ev_n == 64);
    CHECK(log_event_at(&na, 0)->arg == 70);
    CHECK(log_event_at(&na, 63)->arg == 7);
    CHECK(log_event_at(&na, 64) == NULL);
}

static void test_ecu_wdg_needs_background(void)
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 100, 1);                       /* healthy: WDI toggling */
    uint8_t last = io.wdg; int late_changes = 0, changes = 0;
    for (int i = 0; i < 100; i++) {           /* main loop hung, interrupts alive */
        tick_t += 1000;
        ecu_tick_1ms(&io, tick_t);
        if (io.wdg != last) { changes++; if (i >= 50) late_changes++; last = io.wdg; }
    }
    CHECK(late_changes == 0);
    CHECK(changes <= 10);
    int back = 0;
    for (int i = 0; i < 20; i++) { ticks(&io, 1, 1); back += io.wdg != last; last = io.wdg; }
    CHECK(back == 4);                         /* kicks resume with the loop */
}

static void test_ecu_power_on_event(void)
{
    ecu_io io; ecu_up(&io);
    io.reset_cause = 1;
    ecu_nvm_load(&io, NULL, NULL, 0);
    const nvm_event *e = log_event_at(live(), 0);
    CHECK(e && e->code == EV_POWER_ON && e->arg == 1);
    CHECK(log_event_at(live(), 1)->code == EV_NVM_RESET);
    CHECK(live()->c.wdg_resets == 1);
}

static void test_ecu_hour(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    CHECK(io.state == ECU_RUN && seals >= 1);  /* the start was saved */
    uint32_t e0 = live()->c.engine_s;
    seals = 0;
    ecu_spin(&io, 1500, (int)(3600.0 * 1500 / 60 * 58), &t, &tooth, 1);
    CHECK(live()->c.engine_s - e0 >= 3599 && live()->c.engine_s - e0 <= 3601);
    CHECK(seals == 1);
    CHECK(live()->c.band_s[0] >= 3599);       /* no load: lowest band */
}

static void test_ecu_save_rate(void)
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 100, 1);
    int when[8], n = 0;
    for (int ms = 0; ms < 15000; ms++) {
        int phase = ms % 600;
        if (ms < 2400) io.ignition = phase < 100 ? 1 : 0;   /* off: SHUTDOWN every 0.6 s */
        else io.ignition = 0;
        int before = seals;
        ticks(&io, 1, 1);
        if (seals != before && n < 8) when[n++] = ms;
    }
    CHECK(n == 2);
    CHECK(n == 2 && when[1] - when[0] >= 10000);
}

static void test_ecu_storage_dead(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    host_dead = 1;
    uint8_t n0 = live()->ev_n;
    io.ignition = 0;
    ecu_spin(&io, 1500, 2000, &t, &tooth, 1);
    io.ignition = 1;
    tick_t = t;
    ticks(&io, 20000, 1);
    CHECK(io.state == ECU_SHUTDOWN);
    CHECK(io.nvm_save == 1);
    CHECK(live()->ev_n > n0);
}

/* ---- DTC memory ---- */

static void test_dtc_first_and_count(void)
{
    nvm_fresh(&na);
    log_snap s1 = { 1000, 0.5f, 17, 1000, 85, 400, 24.0f, ECU_RUN };
    log_snap s2 = s1; s2.rpm = 2000;
    CHECK(log_dtc_set(&na, 110, 3, 5, &s1) == 1);
    CHECK(log_dtc_set(&na, 110, 3, 9, &s2) == 0);   /* still active: the same occurrence */
    const nvm_dtc *d = log_dtc_find(&na, 110, 3);
    CHECK(d && d->oc == 1 && d->rpm == 1000 && d->first_s == 5 && d->last_s == 9);
    CHECK(d && d->load_pct == 50 && d->fuel_q == 68 && d->clt_p40 == 125 && d->oil_q == 100 && d->vbat_q == 120);
    CHECK(d && (d->status & 1) && (d->status >> 4) == ECU_RUN);
    log_dtc_inactive(&na, 110, 3);
    d = log_dtc_find(&na, 110, 3);
    CHECK(d && !(d->status & 1));
    log_dtc_set(&na, 110, 3, 12, &s2);           /* back after being seen healthy: the second */
    CHECK(d && d->oc == 2);
}

static void test_dtc_full(void)
{
    nvm_fresh(&na);
    log_snap z = { 0 };
    for (uint32_t i = 1; i <= NVM_DTCS; i++) {
        log_dtc_set(&na, 500 + i, 4, i, &z);
        log_dtc_inactive(&na, 500 + i, 4);
    }
    CHECK(log_dtc_set(&na, 999, 3, 100, &z) == 1);
    CHECK(log_dtc_find(&na, 501, 4) == NULL);          /* oldest last_s replaced */
    CHECK(log_dtc_find(&na, 502, 4) && log_dtc_find(&na, 999, 3));
}

static void test_dm3_clear(void)
{
    nvm_fresh(&na);
    log_snap z = { 0 };
    log_dtc_set(&na, 1, 3, 1, &z); log_dtc_inactive(&na, 1, 3);
    log_dtc_set(&na, 2, 3, 1, &z); log_dtc_inactive(&na, 2, 3);
    log_dtc_set(&na, 3, 3, 1, &z);
    CHECK(log_dm3_clear(&na) == 2);
    CHECK(!log_dtc_find(&na, 1, 3) && !log_dtc_find(&na, 2, 3) && log_dtc_find(&na, 3, 3));
}

static void test_ecu_history_survives_ignition_cycle(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    for (float rpm = 1500; rpm < 1700 && io.state == ECU_RUN; rpm += 1)
        ecu_spin(&io, rpm, 1, &t, &tooth, 0);
    CHECK(io.state == ECU_SHUTDOWN);
    tick_t = t;
    io.ignition = 0;
    ticks(&io, IGN_OFF_MS + 100, 1);          /* engine stopped, ignition held off */
    io.ignition = 1;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_WAIT);
    const nvm_dtc *d = log_dtc_find(live(), SPN_SPEED, 0);
    CHECK(d && !(d->status & 1) && d->oc == 1 && d->rpm >= 1650);
    CHECK(live()->c.trips_overspeed == 1);
}

/* ---- trip recorder ---- */

static rec_sample smp(int i) { rec_sample x = { (uint16_t)i, 0, 0, 0 }; return x; }

static void test_rec_pre_post(void)
{
    rec_t r; rec_reset(&r); nvm_fresh(&na);
    for (int i = 0; i < 300; i++) CHECK(rec_push(&r, &na, smp(i)) == 0);
    rec_trigger(&r, &na, 42, TRIP_OVERSPEED);
    int done = 0;
    for (int i = 300; i < 360; i++) done += rec_push(&r, &na, smp(i));
    CHECK(done == 1);
    const rec_trip *t = &na.rec[0];
    CHECK(t->t_s == 42 && t->reason == TRIP_OVERSPEED);
    CHECK(t->n_pre == 100 && t->s[0].rpm == 200 && t->s[99].rpm == 299);
    CHECK(t->n_post == 50 && t->s[149].rpm == 349);
}

static void test_rec_two_slots(void)
{
    rec_t r; rec_reset(&r); nvm_fresh(&na);
    int used[3];
    for (int k = 0; k < 3; k++) {
        used[k] = na.rec_next;
        rec_trigger(&r, &na, (uint32_t)k, TRIP_SYNC);
        for (int i = 0; i < REC_POST; i++) rec_push(&r, &na, smp(i));
    }
    CHECK(used[0] == 0 && used[1] == 1 && used[2] == 0);
    CHECK(na.rec[0].t_s == 2 && na.rec[1].t_s == 1);
}

static void test_ecu_trip_saves_now(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);             /* the start's save opened the 10 s gap */
    seals = 0;
    for (float rpm = 1500; rpm < 1700 && io.state == ECU_RUN; rpm += 1)
        ecu_spin(&io, rpm, 1, &t, &tooth, 0);
    CHECK(io.state == ECU_SHUTDOWN);
    tick_t = t;
    ticks(&io, 1100, 1);
    CHECK(seals >= 1);
    uint32_t len;
    const nvm_image *o = ecu_nvm_image(&len);
    CHECK(o->rec[0].reason == TRIP_OVERSPEED && o->rec[0].n_post == REC_POST);
}

/* ---- J1939 readout ---- */

static void test_request_parse(void)
{
    ecu_can f = { 0x18EAEA01u, 3, { 0xCB, 0xFE, 0x00 } };
    CHECK(j1939_request_pgn(&f, 234) == 65227);
    f.id = 0x18EAFF01u;
    CHECK(j1939_request_pgn(&f, 234) == 65227);
    f.id = 0x18EA0001u;                       /* addressed to node 0 */
    CHECK(j1939_request_pgn(&f, 234) == 0);
    f.id = 0x18FEEE01u;                       /* not a request */
    CHECK(j1939_request_pgn(&f, 234) == 0);
}

static void test_hours(void)
{
    ecu_can f; j1939_hours(&f, 3600);
    CHECK(f.id == 0x18FEE500u);
    CHECK(f.data[0] == 20 && f.data[1] == 0 && f.data[2] == 0 && f.data[3] == 0);
    CHECK(f.data[4] == 0xFF && f.data[7] == 0xFF);
}

static void test_dm2_empty(void)
{
    nvm_fresh(&na);
    ecu_can f[4];
    CHECK(j1939_dm2(f, 4, &na, LAMP_RED | LAMP_PROTECT) == 1);
    CHECK((f[0].id >> 8 & 0xFFFF) == 0xFECB);
    CHECK(f[0].data[0] == (LAMP_RED | LAMP_PROTECT) && f[0].data[1] == 0xFF);
    CHECK(f[0].data[2] == 0 && f[0].data[3] == 0 && f[0].data[4] == 0 && f[0].data[5] == 0);
}

/* J1939-73 5.7.1.12 in the fault memory itself (decisions log 47) */
static void test_dtc_carried(void)
{
    nvm_fresh(&na);
    log_snap z = { 0 }; z.state = ECU_RUN;
    log_dtc_set(&na, 110, 3, 1, &z);
    log_dtc_cycle_end(&na, 1);                    /* the ignition cycle ended with it active */
    const nvm_dtc *d = log_dtc_find(&na, 110, 3);
    CHECK(d && !(d->status & DTC_ACTIVE) && (d->status & DTC_CARRIED) && log_dtc_carried(&na) == 1);
    CHECK((d->status >> DTC_STATE_SHIFT & DTC_STATE_MASK) == ECU_RUN);
    static ecu_can f[48];
    j1939_dm4(f, 48, &na);
    CHECK(f[0].data[1] == 18 && f[3].data[4] == ECU_RUN);  /* DM4's state byte: not the mark */
    log_dtc_set(&na, 110, 3, 2, &z);              /* seen again first: the same occurrence */
    CHECK(d->oc == 1 && (d->status & DTC_ACTIVE) && !(d->status & DTC_CARRIED));
    log_dtc_cycle_end(&na, 1);
    CHECK(log_dtc_healthy(&na, 110, 3) == 1 && log_dtc_healthy(&na, 110, 3) == 0);
    log_dtc_set(&na, 110, 3, 3, &z);              /* shown healthy first: a new one */
    CHECK(d->oc == 2);
    log_dtc_cycle_end(&na, 0);                    /* carried ... */
    log_dtc_cycle_end(&na, 0);                    /* ... through a cycle the engine never ran */
    CHECK(d->status & DTC_CARRIED);
    log_dtc_cycle_end(&na, 1);                    /* a whole run without it: healthy */
    CHECK(!(d->status & DTC_CARRIED) && log_dtc_carried(&na) == 0);
    log_dtc_set(&na, 110, 3, 4, &z);
    CHECK(d->oc == 3);
    log_dtc_cycle_end(&na, 1);                    /* a normal key-off: carried and saved ... */
    log_dtc_power_up(&na);                        /* ... and the mark survives the power-up */
    CHECK((d->status & DTC_CARRIED) && !(d->status & DTC_ACTIVE));
    log_dtc_set(&na, 100, 4, 5, &z);              /* the power went with 100/4 active */
    log_dtc_power_up(&na);
    CHECK(log_dtc_carried(&na) == 2);
    CHECK(log_dm3_clear(&na) == 2 && log_dtc_carried(&na) == 0);
}

/* A full fault table (FAULTS_MAX DTCs) goes out whole in one DM1 BAM */
static void test_dm1_full_table(void)
{
    faults_t t; memset(&t, 0, sizeof t);
    for (uint32_t i = 0; i < FAULTS_MAX; i++)
        faults_set(&t, 600 + i, 4);
    static ecu_can f[J1939_BAM_MAX];
    int n = j1939_dm1(f, J1939_BAM_MAX, &t, LAMP_AMBER);
    int bytes = 2 + 4 * FAULTS_MAX;
    CHECK(n == 1 + (bytes + 6) / 7 && f[0].data[1] == bytes);
    uint8_t got[2 + 4 * FAULTS_MAX];
    for (int p = 1; p < n; p++)
        for (int k = 0; k < 7 && 7 * (p - 1) + k < bytes; k++)
            got[7 * (p - 1) + k] = f[p].data[1 + k];
    uint32_t last = got[bytes - 4] | (uint32_t)got[bytes - 3] << 8;
    CHECK(last == 600 + FAULTS_MAX - 1 && (got[bytes - 2] & 0x1F) == 4);
}

static void test_dm4_layout(void)
{
    nvm_fresh(&na);
    log_snap s1 = { 1652, 0.8f, 30, 1030, 85, 400, 24.0f, ECU_RUN };
    log_dtc_set(&na, SPN_SPEED, 0, 7, &s1);
    static ecu_can f[48];
    CHECK(j1939_dm4(f, 48, &na) == 4);        /* 18 bytes: TP.CM + 3 TP.DT */
    CHECK(f[0].data[1] == 18 && f[0].data[5] == 0xCD && f[0].data[6] == 0xFE);
    CHECK(f[1].data[1] == 17);                /* freeze frame length */
    CHECK(f[1].data[2] == 190 && f[1].data[5] == 1);   /* SPN low byte, occurrence count */
    CHECK(f[2].data[1] == 0xA0 && f[2].data[2] == 0x33);   /* 1652 / 0.125 = 13216 */
    CHECK(f[2].data[3] == 80 && f[2].data[4] == 125);      /* load %, coolant + 40 */
}

static void test_ecu_dm3_request(void)
{
    ecu_io io; ecu_up(&io);
    io.v_oil = 0.1f;  ticks(&io, SENS_SET_MS, 1);
    io.v_oil = 0.5f;  ticks(&io, 150, 1);     /* 100/4 now previously active */
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);     /* 110/3 active */
    ecu_can r = { 0x18EAFF01u, 3, { 0xCC, 0xFE, 0x00 } };
    ecu_can_rx(&io, &r);
    CHECK(log_dtc_find(live(), 100, 4) == NULL);
    CHECK(log_dtc_find(live(), 110, 3) != NULL);
    CHECK(log_event_at(live(), 0)->code == EV_DM3_CLEAR);
}

static void test_ecu_dm2_waits_for_bam(void)
{
    ecu_io io; ecu_up(&io);
    io.v_oil = 0.1f; io.v_boost = 4.95f; ticks(&io, SENS_SET_MS, 1);
    io.v_oil = 0.5f; io.v_boost = 2.5f;  ticks(&io, 150, 1);   /* two stored: DM2 is a BAM */
    io.v_bts = 4.95f; io.v_egr = 0.1f; io.v_boost = 0.1f;      /* three active: DM1 is a BAM */
    int dm1_cm = -1, dm1_last_dt = -1, dm2_cm = -1, dt_seen = 0, asked = 0;
    for (int i = 0; i < 3000 && dm2_cm < 0; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++) {
            ecu_can *f = &io.can[k];
            int pf = f->id >> 16 & 0xFF;
            if (pf == 0xEC && f->data[5] == 0xCA && dm1_cm < 0) dm1_cm = i;
            if (pf == 0xEC && f->data[5] == 0xCB) dm2_cm = i;
            if (pf == 0xEB && dm1_cm >= 0 && dm2_cm < 0 && ++dt_seen <= 2) dm1_last_dt = i;
        }
        io.can_n = 0;
        if (dm1_cm >= 0 && !asked) {
            ecu_can r = { 0x18EA0001u, 3, { 0xCB, 0xFE, 0x00 } };
            ecu_can_rx(&io, &r);
            asked = 1;
        }
    }
    CHECK(dm1_cm >= 0 && dm2_cm > dm1_last_dt && dm1_last_dt > dm1_cm);
}

static void test_ecu_load_marks_inactive(void)
{
    ecu_io io; ecu_up(&io);
    nvm_fresh(&na);
    log_snap z = { 0 };
    log_dtc_set(&na, SPN_SPEED, 0, 1, &z);    /* saved while active */
    nvm_seal(&na);
    ecu_nvm_load(&io, &na, NULL, sizeof na);
    const nvm_dtc *d = log_dtc_find(live(), SPN_SPEED, 0);
    CHECK(d && !(d->status & DTC_ACTIVE));    /* nothing is active until detected again */
}

/* ---- J1939-73 conformance (decisions log 47) ---- */

/* A request (PGN 59904) from a tool at address 1 to `da`: 0 = us, 0xFF = all */
static ecu_can req_pgn(uint32_t pgn, uint8_t da)
{
    ecu_can r = { 0x18EA0001u | (uint32_t)da << 8, 3,
                  { (uint8_t)pgn, (uint8_t)(pgn >> 8), (uint8_t)(pgn >> 16) } };
    return r;
}

static int acks_seen;                /* acknowledgements (PGN 59392) passed by await_id */

/* Tick until a frame with identifier `id` goes out: its tick (1..n), else 0 */
static int await_id(ecu_io *io, uint32_t id, int n, ecu_can *got)
{
    for (int i = 1; i <= n; i++) {
        ticks(io, 1, 0);
        int hit = -1;
        for (int k = 0; k < io->can_n; k++) {
            acks_seen += io->can[k].id == 0x18E8FF00u && id != 0x18E8FF00u;
            if (hit < 0 && io->can[k].id == id)
                hit = k;
        }
        if (hit >= 0 && got)
            *got = io->can[hit];
        io->can_n = 0;
        if (hit >= 0)
            return i;
    }
    return 0;
}

/* A DM1 going out: a single frame, or a BAM announcing one */
static int is_dm1(const ecu_can *f)
{
    return f->id == 0x18FECA00u
        || (f->id == 0x1CECFF00u && f->data[0] == 32 && f->data[5] == 0xCA && f->data[6] == 0xFE);
}

static void ign_cycle(ecu_io *io)    /* ignition off until the latch clears, then on */
{
    io->ignition = 0;
    ticks(io, ECU_STOPPED_MS + IGN_OFF_MS + 100, 1);
    io->ignition = 1;
    ticks(io, 1, 1);
}

static void test_j1939_nack_unsupported(void)          /* J1939-73 5.2.3 */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 10, 1);
    ecu_can a = { 0 }, r = req_pgn(0xFECE, 0);        /* DM5: not supported here */
    ecu_can_rx(&io, &r);
    CHECK(await_id(&io, 0x18E8FF00u, 5, &a) > 0);        /* to all, naming the requester */
    const uint8_t nack[8] = { 1, 0xFF, 0xFF, 0xFF, 0x01, 0xCE, 0xFE, 0x00 };
    CHECK(a.len == 8 && memcmp(a.data, nack, 8) == 0);
    r = req_pgn(0xFECE, 0xFF);                           /* asked of all: never refused */
    ecu_can_rx(&io, &r);
    CHECK(await_id(&io, 0x18E8FF00u, 20, NULL) == 0);
}

static void test_j1939_dm3_acknowledged(void)          /* J1939-73 5.7.3 */
{
    ecu_io io; ecu_up(&io);
    io.v_oil = 0.1f; ticks(&io, SENS_SET_MS, 1);
    io.v_oil = 0.5f; ticks(&io, 150, 1);                 /* 100/4 now previously active */
    ecu_can a = { 0 }, r = req_pgn(0xFECC, 0);
    ecu_can_rx(&io, &r);
    CHECK(log_dtc_find(live(), 100, 4) == NULL);
    CHECK(await_id(&io, 0x18E8FF00u, 5, &a) > 0);
    const uint8_t ack[8] = { 0, 0xFF, 0xFF, 0xFF, 0x01, 0xCC, 0xFE, 0x00 };
    CHECK(memcmp(a.data, ack, 8) == 0);
    r = req_pgn(0xFECC, 0xFF);                           /* asked of all: cleared, not acknowledged */
    ecu_can_rx(&io, &r);
    CHECK(await_id(&io, 0x18E8FF00u, 20, NULL) == 0);
}

static void test_j1939_requests_answered(void)         /* J1939-73 5.2.3, 5.7.1 */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 1001, 1);                                 /* just past the periodic frames */
    acks_seen = 0;
    const uint32_t pg[5] = { 0xFECA, 0xFEEE, 0xFEEF, 0xFEF6, 0xF004 };   /* DM1 ET1 EFL/P1 IC1 EEC1 */
    const uint32_t id[5] = { 0x18FECA00u, 0x18FEEE00u, 0x18FEEF00u, 0x18FEF600u, 0x0CF00400u };
    for (int i = 0; i < 5; i++) {
        ecu_can r = req_pgn(pg[i], 0);
        ecu_can_rx(&io, &r);
        CHECK(await_id(&io, id[i], 2, NULL) > 0);
    }
    CHECK(acks_seen == 0);                               /* answered, none refused */
}

static void test_j1939_dm2_lamps_now(void)             /* J1939-73 5.7.2 */
{
    ecu_io io; ecu_up(&io);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);        /* 110/3 active: red + Protect */
    ecu_can d = { 0 }, r = req_pgn(0xFECB, 0);
    ecu_can_rx(&io, &r);
    CHECK(await_id(&io, 0x18FECB00u, 5, &d) > 0);
    CHECK(d.data[0] == (LAMP_RED | LAMP_PROTECT));
}

/* Our address is 0, Engine #1. 234 is the DSE4522's own: its "CAN source
 * address (engine messages)" is the address the DSE talks to the ECU
 * from (DSE 057-262 p. 94), and the J1939 register gives 234 to the
 * genset controller (decisions log 51). So the DSE's requests to 0 are
 * ours, and anything addressed to 234 is not. */
static void test_j1939_address_is_engine1(void)
{
    ecu_io io; ecu_up(&io);
    CHECK(await_id(&io, 0x0CF00400u, 25, NULL) > 0);     /* EEC1, from address 0 */
    ecu_can r = { 0x18EA00EAu, 3, { 0xCE, 0xFE, 0x00 } }; /* the DSE (234) asks us (0) for DM5 */
    ecu_can_rx(&io, &r);
    ecu_can a = { 0 };
    CHECK(await_id(&io, 0x18E8FF00u, 5, &a) > 0 && a.data[0] == 1 && a.data[4] == 0xEA);   /* NACK, naming the DSE */
    ecu_can q = { 0x18EAEA01u, 3, { 0xCB, 0xFE, 0x00 } }; /* a tool asks the DSE (234) for DM2: not ours */
    ecu_can_rx(&io, &q);
    CHECK(await_id(&io, 0x18FECB00u, 20, NULL) == 0);    /* DM2 goes out only when asked of us */
}

/* ---- J1939 address claim (J1939-81; AUTOSAR J1939Nm 7.3-7.6; decisions log 52) ---- */

/* Tick n times; the frames with identifier `id` (the queue drained each tick) */
static int count_id(ecu_io *io, uint32_t id, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++) {
        ticks(io, 1, 0);
        for (int k = 0; k < io->can_n; k++)
            c += io->can[k].id == id;
        io->can_n = 0;
    }
    return c;
}

/* Another device's address claim, from `sa`, with this NAME */
static ecu_can claim_from(uint8_t sa, uint64_t name)
{
    ecu_can f = { 0x18EEFF00u | sa, 8, { 0 } };
    for (int i = 0; i < 8; i++)
        f.data[i] = (uint8_t)(name >> 8 * i);
    return f;
}

/* Our NAME with the blank serial: identity 0x1B4B55 (21 bits of the CRC-32
 * of the 16 serial bytes), manufacturer 0, function 0 (engine), industry
 * group 5 (gensets), not arbitrary-address capable. Worked out in Python
 * from J1939-81's layout, not from our code. */
static const uint8_t NAME_BLANK[8] = { 0x55, 0x4B, 0x1B, 0x00, 0x00, 0x00, 0x00, 0x50 };

static void test_j1939_claim_first(void)
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 1, 0);
    CHECK(io.can_n >= 1 && io.can[0].id == 0x18EEFF00u && io.can[0].len == 8
          && memcmp(io.can[0].data, NAME_BLANK, 8) == 0);           /* the first frame of all */
    int eec1 = 0;
    for (int k = 1; k < io.can_n; k++)
        eec1 += io.can[k].id == 0x0CF00400u;
    io.can_n = 0;
    CHECK(eec1 || await_id(&io, 0x0CF00400u, 25, NULL) > 0);      /* data at once: address 0 needs
                                                                    * no 250 ms wait (J1939-81) */
    CHECK(count_id(&io, 0x18EEFF00u, 3000) == 0);                  /* never again unasked */
}

static void test_j1939_name_from_serial(void)
{
    ecu_io io; ecu_up(&io);
    eol_record r;
    eol_default(&r);
    memcpy(r.serial, "KOEL25-0001", 11);
    r.passed = 1;
    eol_seal(&r);
    ecu_eol_load(&io, &r, &r);
    ticks(&io, 1, 0);
    const uint8_t want[8] = { 0x6E, 0xBA, 0x15, 0x00, 0x00, 0x00, 0x00, 0x50 };   /* identity 0x15BA6E */
    CHECK(io.can_n >= 1 && io.can[0].id == 0x18EEFF00u && memcmp(io.can[0].data, want, 8) == 0);
}

static void test_j1939_claim_on_request(void)       /* answered, and always to all (J1939Nm 7.6) */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 10, 1);
    acks_seen = 0;
    ecu_can r = req_pgn(0xEE00, 0xFF);               /* "who is there?" */
    ecu_can_rx(&io, &r);
    ecu_can a = { 0 };
    CHECK(await_id(&io, 0x18EEFF00u, 2, &a) > 0 && memcmp(a.data, NAME_BLANK, 8) == 0);
    r = req_pgn(0xEE00, 0);                          /* asked of us */
    ecu_can_rx(&io, &r);
    CHECK(await_id(&io, 0x18EEFF00u, 2, NULL) > 0);
    CHECK(acks_seen == 0);                           /* answered, not refused */
}

static void test_j1939_claim_defended(void)         /* a lower-priority claim on 0: ours again */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 10, 1);
    ecu_can c = claim_from(0, 0xFFFFFFFFFFFFFFFFull);
    ecu_can_rx(&io, &c);
    CHECK(await_id(&io, 0x18EEFF00u, 2, NULL) > 0);
    CHECK(count_id(&io, 0x0CF00400u, 100) >= 4);     /* and carries on */
}

static void test_j1939_claim_lost(void)             /* a higher-priority claim on 0: we yield */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 10, 1);
    ecu_can c = claim_from(0, 1);                    /* NAME 1 outranks ours */
    ecu_can_rx(&io, &c);
    CHECK(log_event_at(live(), 0)->code == EV_J1939_LOST);
    ecu_can a = { 0 };
    int t = await_id(&io, 0x18EEFFFEu, 160, &a);     /* "cannot claim", from the null address */
    CHECK(t > 0 && t <= 154 && memcmp(a.data, NAME_BLANK, 8) == 0);
    int any = 0;
    for (int i = 0; i < 2000; i++) {
        ticks(&io, 1, 0);
        any += io.can_n;
        io.can_n = 0;
    }
    CHECK(any == 0);                                 /* then silent: the DSE sees ECU Data Fail */
    ecu_can r = req_pgn(0xEE00, 0xFF);
    ecu_can_rx(&io, &r);
    t = await_id(&io, 0x18EEFFFEu, 160, NULL);
    CHECK(t > 0 && t <= 154);                        /* asked: "cannot claim" again */
    r = req_pgn(0xFECA, 0xFF);                       /* anything else: no answer */
    ecu_can_rx(&io, &r);
    CHECK(count_id(&io, 0x18FECA00u, 50) == 0);
}

static void test_j1939_dm1_on_change(void)             /* J1939-73 5.7.1 */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 1001, 1);                                 /* just past a periodic DM1 */
    io.v_boost = 4.95f;                                  /* 102/3 after SENS_FAULT_MS */
    int at = 0;
    for (int i = 1; i < 900 && !at; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++)
            if (io.can[k].id == 0x18FECA00u && io.can[k].data[2] == 102 && (io.can[k].data[4] & 0x1F) == 3)
                at = i;
        io.can_n = 0;
    }
    CHECK(at > 0 && at <= SENS_FAULT_MS + 5);            /* with the change, not at the next second */
}

static void test_j1939_dm1_change_limited(void)        /* 5.7.1: at most once per DTC per second */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 1001, 1);
    int dm1 = 0;
    for (int i = 1; i <= 990; i++) {                     /* ends before the next periodic DM1 */
        if (i == 1)   io.v_boost = 4.95f;                /* 102/3 rises at ~100: a DM1 */
        if (i == 300) io.v_boost = 2.5f;                 /* and falls at ~400: in its second, none */
        if (i == 500) io.v_bts = 4.95f;                  /* 105/3 rises at ~600: another DTC, a DM1 */
        if (i == 650) io.v_boost = 4.95f;                /* 102/3 again at ~750: none */
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++)
            dm1 += is_dm1(&io.can[k]);
        io.can_n = 0;
    }
    CHECK(dm1 == 2);
}

static void test_j1939_oc_key_cycle(void)              /* J1939-73 5.7.1.12 */
{
    ecu_io io; ecu_up(&io);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);        /* 110/3: the first occurrence */
    ign_cycle(&io);                                      /* the circuit stays open */
    CHECK(io.state == ECU_WAIT);
    ticks(&io, SENS_SET_MS, 1);                          /* seen again: still the same occurrence */
    const nvm_dtc *d = log_dtc_find(live(), 110, 3);
    CHECK(d && (d->status & DTC_ACTIVE) && d->oc == 1);
}

static void test_j1939_oc_after_heal(void)             /* 5.7.1.12: healthy, then back: 2, in DM1 too */
{
    ecu_io io; ecu_up(&io);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);
    io.v_clt = 2.5f;  ticks(&io, 150, 1);                /* seen healthy: previously active */
    io.v_clt = 4.95f;
    ecu_can d = { 0 };
    int got = 0;
    for (int i = 0; i < SENS_SET_MS + 1000 && !got; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++)
            if (io.can[k].id == 0x18FECA00u && io.can[k].data[2] == 110) {
                d = io.can[k];
                got = 1;
            }
        io.can_n = 0;
    }
    CHECK(got && (d.data[5] & 0x7F) == 2);
    const nvm_dtc *s = log_dtc_find(live(), 110, 3);
    CHECK(s && s->oc == 2);
}

static void test_j1939_oc_power_loss(void)             /* 5.7.1.12: still there after a power loss */
{
    ecu_io io; ecu_up(&io);
    nvm_fresh(&na);
    log_snap z = { 0 };
    log_dtc_set(&na, 110, 3, 1, &z);                     /* active when the power went */
    nvm_seal(&na);
    ecu_nvm_load(&io, &na, NULL, sizeof na);
    io.v_clt = 4.95f; ticks(&io, SENS_SET_MS, 1);        /* still open */
    const nvm_dtc *d = log_dtc_find(live(), 110, 3);
    CHECK(d && d->oc == 1);
}

static void overspeed(ecu_io *io, uint32_t *t, int *tooth)
{
    for (float rpm = 1500; rpm < 1700 && io->state == ECU_RUN; rpm += 1)
        ecu_spin(io, rpm, 1, t, tooth, 0);
    tick_t = *t;
}

static void test_j1939_oc_trip_again(void)            /* 5.7.1.12: a trip after a normal run counts */
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    overspeed(&io, &t, &tooth);
    CHECK(io.state == ECU_SHUTDOWN);
    ign_cycle(&io);
    t = tick_t;                                          /* crank and run up again: RUN is healthy */
    ecu_spin(&io, 300, 174, &t, &tooth, 1);
    for (float rpm = 300; rpm < 1500; rpm *= 1.02f)
        ecu_spin(&io, rpm, 1, &t, &tooth, 1);
    ecu_spin(&io, 1500, 116, &t, &tooth, 1);
    CHECK(io.state == ECU_RUN);
    overspeed(&io, &t, &tooth);
    const nvm_dtc *d = log_dtc_find(live(), SPN_SPEED, 0);
    CHECK(d && d->oc == 2);
}

/* ---- final review: production logging ---- */

static void test_ecu_flapping_sensor_keeps_log(void)   /* I1 */
{
    ecu_io io; ecu_up(&io);
    ticks(&io, 10, 1);
    uint8_t head0 = live()->ev_head, n0 = live()->ev_n;
    for (int k = 0; k < 66; k++) {            /* a loose connector, 3.3 Hz for 20 s */
        io.v_boost = 0.1f; ticks(&io, 150, 1);
        io.v_boost = 2.5f; ticks(&io, 150, 1);
    }
    for (int k = 0; k < 100; k++) {           /* a bouncing ignition contact */
        io.ignition = 0; ticks(&io, 1, 1);
        io.ignition = 1; ticks(&io, 1, 1);
    }
    int added = (live()->ev_head - head0 + NVM_EVENTS) % NVM_EVENTS;
    CHECK(n0 + added <= NVM_EVENTS && added <= 4);
}

static void test_ecu_dm1_not_starved(void)            /* I2 */
{
    ecu_io io; ecu_up(&io);
    io.v_oil = 0.1f; io.v_boost = 4.95f; ticks(&io, SENS_SET_MS, 1);
    io.v_oil = 0.5f; io.v_boost = 2.5f;  ticks(&io, 150, 1);   /* two stored */
    io.v_bts = 4.95f; io.v_egr = 0.1f; io.v_boost = 0.1f;      /* three active: DM1 is a BAM */
    ticks(&io, 200, 1);
    int dm1 = 0;
    for (int i = 0; i < 20000; i++) {
        if (i % 300 == 0) {                   /* a tool polling freeze frames */
            ecu_can r = { 0x18EA0001u, 3, { 0xCD, 0xFE, 0x00 } };
            ecu_can_rx(&io, &r);
        }
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++)
            dm1 += (io.can[k].id >> 16 & 0xFF) == 0xEC && io.can[k].data[5] == 0xCA;
        io.can_n = 0;
    }
    CHECK(dm1 >= 18);
}

static void test_ecu_wdg_reset_saved(void)            /* I3 */
{
    ecu_io io; ecu_up(&io);
    io.reset_cause = 1;
    ecu_nvm_load(&io, NULL, NULL, 0);
    seals = 0;
    ticks(&io, 12000, 1);                     /* waiting, never cranked */
    uint32_t len;
    const nvm_image *o = ecu_nvm_image(&len);
    CHECK(seals >= 1 && o->c.wdg_resets == 1);
}

static void test_ecu_bam_dt_not_dropped(void)         /* review M2, graded Important */
{
    ecu_io io; ecu_up(&io);
    io.v_bts = 4.95f; io.v_egr = 0.1f; io.v_boost = 4.95f;
    ticks(&io, 150, 1);
    while (1) {                               /* to the DM1 TP.CM */
        ticks(&io, 1, 0);
        int cm = 0;
        for (int k = 0; k < io.can_n; k++) cm |= (io.can[k].id >> 16 & 0xFF) == 0xEC;
        if (cm) break;
        io.can_n = 0;
    }
    io.can_n = ECU_CANQ;                      /* queue full when the first TP.DT is due */
    ticks(&io, 60, 0);
    io.can_n = 0;
    int seq[8], n = 0;
    for (int i = 0; i < 300; i++) {
        ticks(&io, 1, 0);
        for (int k = 0; k < io.can_n; k++)
            if ((io.can[k].id >> 16 & 0xFF) == 0xEB && n < 8) seq[n++] = io.can[k].data[0];
        io.can_n = 0;
    }
    CHECK(n == 2 && seq[0] == 1 && seq[1] == 2);
}

static void test_io_size(void)
{
    ecu_io io;
    memset(&io, 0, sizeof io);
    CHECK(ecu_io_size() == sizeof(ecu_io));
    ecu_init(&io);
    CHECK(io.state == ECU_OFF);
}

/* ---- Bosch pinout (decisions log 18): main relay, stop, water in fuel ---- */

static void test_main_relay_held_with_ignition(void)
{
    ecu_io io;
    ecu_up(&io);
    CHECK(io.main_relay == 0);                 /* nothing until the first tick */
    ticks(&io, 1, 1);
    CHECK(io.main_relay == 1 && io.afterrun == 0);
}

/* Ignition off with the engine running: the relay stays closed while the
 * engine runs down, and opens only once it has stopped AND the fault
 * memory is written. */
static void test_afterrun_waits_for_stop_and_save(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, (SAVE_GAP_S + 1) * 1000, &t, &tooth);   /* past the save gap */
    tick_t = t;
    int before = seals;
    io.ignition = 0;
    ecu_hold(&io, 1200, 2000, &t, &tooth);     /* still turning, 2 s */
    CHECK(io.state == ECU_SHUTDOWN);
    CHECK(io.main_relay == 1 && io.afterrun == 1);
    CHECK(seals > before);                     /* the gap had passed: written at once */
    ticks(&io, ECU_STOPPED_MS - 2, 1);         /* stopped, but not yet for long enough */
    CHECK(io.main_relay == 1);
    ticks(&io, 3, 1);
    CHECK(io.main_relay == 0 && io.afterrun == 0);
}

/* Stopped at once after a recent save: the relay waits out the save gap
 * rather than dropping the board with the stop unwritten. */
static void test_afterrun_waits_for_save_gap(void)
{
    ecu_io io;
    ecu_up(&io);
    io.wif = 1;
    ticks(&io, WIF_MS + 5, 1);                 /* a new DTC: saved at once */
    CHECK(seals >= 1);
    int before = seals;
    io.ignition = 0;
    ticks(&io, ECU_STOPPED_MS + 100, 1);       /* stopped, inside the gap */
    CHECK(io.main_relay == 1 && seals == before);
    ticks(&io, SAVE_GAP_S * 1000, 1);
    CHECK(seals == before + 1 && io.main_relay == 0);
}

/* Storage that never completes: the relay still opens at the cap. */
static void test_afterrun_cap(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 5, 1);
    host_dead = 1;
    io.ignition = 0;
    ticks(&io, AFTERRUN_MAX_MS - 2, 1);
    CHECK(io.main_relay == 1);
    ticks(&io, 2, 1);
    CHECK(io.main_relay == 0);
}

static void test_afterrun_cancelled_by_ignition(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 5, 1);
    host_dead = 1;                             /* the after-run cannot finish */
    io.ignition = 0;
    ticks(&io, 200, 1);
    CHECK(io.afterrun == 1);
    io.ignition = 1;
    ticks(&io, 1, 1);
    CHECK(io.main_relay == 1 && io.afterrun == 0);
}

/* Pin 25: an operator stop. SHUTDOWN at once, and it holds after the
 * switch is released, until a real ignition cycle. A short press stores no
 * DTC and lights no lamp; held 2.5 s it is 970/31 (test_estop_dtc). */
static void test_stop_switch(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.stop_sw = 1;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_SHUTDOWN && near(io.meter_duty, mu_ff(METER_CLOSED, io.v_bat), 1e-6f));
    CHECK(io.fault_n == 0);
    CHECK(dm1_first_spn(&io, 0));
    CHECK(!(dm1_lamps & (LAMP_RED | LAMP_PROTECT)));
    io.stop_sw = 0;
    ticks(&io, IGN_OFF_MS + 10, 1);
    CHECK(io.state == ECU_SHUTDOWN);           /* released: still latched */
    CHECK(io.main_relay == 1);                 /* ignition on: supply held */
    io.ignition = 0;
    ticks(&io, IGN_OFF_MS, 1);
    io.ignition = 1;
    ticks(&io, 1, 1);
    CHECK(io.state == ECU_WAIT);
}

/* ---- the engine-side diagnoses (diag.h, decisions log 24) ---- */

/* deb_step: CLEAR until the condition holds deb_ms ticks, ACTIVE until it
 * is absent heal_ms ticks; a tick the other way restarts the count. */
static void test_deb(void)
{
    deb_t d; deb_reset(&d);
    CHECK(deb_step(&d, 1, 3, 2) == 0);
    CHECK(deb_step(&d, 1, 3, 2) == 0);
    CHECK(deb_step(&d, 0, 3, 2) == 0);         /* a gap restarts the count */
    CHECK(deb_step(&d, 1, 3, 2) == 0);
    CHECK(deb_step(&d, 1, 3, 2) == 0);
    CHECK(deb_step(&d, 1, 3, 2) == 1);         /* the third in a row */
    CHECK(deb_step(&d, 0, 3, 2) == 1);
    CHECK(deb_step(&d, 1, 3, 2) == 1);         /* back again: the heal restarts */
    CHECK(deb_step(&d, 0, 3, 2) == 1);
    CHECK(deb_step(&d, 0, 3, 2) == 0);         /* two absent in a row: healed */
    deb_reset(&d);
    CHECK(deb_step(&d, 1, 0, 0) == 1);         /* 0: at once, both ways */
    CHECK(deb_step(&d, 0, 0, 0) == 0);
}

static diag_in_t dg_base(void)
{
    diag_in_t in = { .running = 1, .ign_on = 1, .rpm = 1500, .v_bat = 13.8f,
                     .egr_pos_ok = 1, .rail_set = 800, .rail_bar = 800, .rail_ok = 1,
                     .oil_kpa = 400, .oil_ok = 1, .i_egr_f = 1.0f, .i_mu = 1.0f };
    return in;
}

static uint8_t dg1(diag_in_t in, int which)
{
    uint8_t c[DG_N];
    diag_cond(&in, c);
    return c[which];
}

static void test_diag_cond(void)
{
    diag_in_t in = dg_base();
    uint8_t c[DG_N];
    diag_cond(&in, c);
    for (int i = 0; i < DG_N; i++) CHECK(c[i] == 0);   /* a healthy running engine */

    in = dg_base(); in.egr_duty = 0.5f; in.i_egr_f = 0.05f;
    CHECK(dg1(in, DG_EGR_OPEN));
    in.egr_duty = -0.5f; CHECK(dg1(in, DG_EGR_OPEN));    /* either direction */
    in.i_egr_f = 0.5f;   CHECK(!dg1(in, DG_EGR_OPEN));
    in.i_egr_f = 0.05f; in.egr_off = 1; CHECK(!dg1(in, DG_EGR_OPEN));   /* the stall guard has it off */
    in.egr_off = 0; in.v_bat = 9.0f;   CHECK(!dg1(in, DG_EGR_OPEN));    /* battery out of the window */
    in.v_bat = 0;                      CHECK(dg1(in, DG_EGR_OPEN));     /* not measured: diagnosed */

    in = dg_base(); in.egr_duty = 0; in.egr_pos = 50;
    CHECK(dg1(in, DG_EGR_STUCK_OPEN));
    in.egr_pos = 20;     CHECK(!dg1(in, DG_EGR_STUCK_OPEN));
    in.egr_pos = 50; in.egr_pos_ok = 0; CHECK(!dg1(in, DG_EGR_STUCK_OPEN));
    in.egr_pos_ok = 1; in.running = 0;  CHECK(!dg1(in, DG_EGR_STUCK_OPEN));

    in = dg_base(); in.egr_duty = EGR_DUTY_MAX; in.egr_pos = 10;
    CHECK(dg1(in, DG_EGR_STUCK_SHUT));          /* reachable: this bridge tops out at 0.95 */
    in.egr_duty = 0.5f;  CHECK(!dg1(in, DG_EGR_STUCK_SHUT));

    in = dg_base(); in.i_mu_valid = 1; in.mu_duty = 0.5f; in.i_mu = 0.01f;
    CHECK(dg1(in, DG_MU_OPEN));
    in.i_mu_valid = 0;   CHECK(!dg1(in, DG_MU_OPEN));    /* production: no ISNS_MU */
    /* by the current the highest coil would draw (decisions log 34): a cold
     * coil's 15 % at 14.5 V is driven; 10 % on 13.8 V (0.20 A) is not */
    in = dg_base(); in.i_mu_valid = 1; in.i_mu = 0.01f; in.v_bat = 14.5f; in.mu_duty = 0.15f;
    CHECK(dg1(in, DG_MU_OPEN));
    in.v_bat = 13.8f; in.mu_duty = 0.10f; CHECK(!dg1(in, DG_MU_OPEN));
    in = dg_base(); in.i_mu_valid = 1; in.i_mu = 3.2f;
    CHECK(dg1(in, DG_MU_OVERCUR));
    in.i_mu = 1.4f;      CHECK(!dg1(in, DG_MU_OVERCUR));

    in = dg_base(); in.rail_bar = 500;  CHECK(dg1(in, DG_RAIL_DEV));
    in.rail_bar = 700;   CHECK(!dg1(in, DG_RAIL_DEV));   /* 100 bar: inside */
    in.rail_set = 300; in.rail_bar = 140; CHECK(dg1(in, DG_RAIL_DEV));
    in.rail_ok = 0;      CHECK(!dg1(in, DG_RAIL_DEV));   /* the sensor fault says it already */

    in = dg_base(); in.rpm = 1600; CHECK(dg1(in, DG_SPD_HIGH));
    in.rpm = 1580;       CHECK(!dg1(in, DG_SPD_HIGH));

    in = dg_base(); in.running = 0; in.stopped = 1; in.precrank = 1; in.oil_kpa = 300;
    CHECK(dg1(in, DG_SPD_ERRATIC) && !dg1(in, DG_OIL_PLAUS));
    in.oil_kpa = 150;    CHECK(!dg1(in, DG_SPD_ERRATIC) && dg1(in, DG_OIL_PLAUS));
    in.precrank = 0;     CHECK(!dg1(in, DG_OIL_PLAUS));   /* after a stop: the sheet checks before cranking */
    in.precrank = 1;
    in.oil_kpa = 50;     CHECK(!dg1(in, DG_SPD_ERRATIC) && !dg1(in, DG_OIL_PLAUS));
    in.oil_kpa = 300; in.oil_ok = 0; CHECK(!dg1(in, DG_SPD_ERRATIC));
    in.oil_ok = 1; in.stopped = 0;   CHECK(!dg1(in, DG_SPD_ERRATIC));   /* teeth: turning */

    /* the 25 kVA set's DSE levels (decisions log 35), with their returns */
    in = dg_base(); in.v_bat = 15.1f; CHECK(dg1(in, DG_BAT_HIGH));
    in.v_bat = 14.8f;    CHECK(!dg1(in, DG_BAT_HIGH));   /* 20 kVA's limit: not here */
    in.bat_high_act = 1; CHECK(dg1(in, DG_BAT_HIGH));    /* active: holds until 14.5 */
    in.v_bat = 14.4f;    CHECK(!dg1(in, DG_BAT_HIGH));
    in = dg_base(); in.v_bat = 11.0f; CHECK(!dg1(in, DG_BAT_LOW));   /* 20 kVA's 11.9: not here */
    in.v_bat = 9.3f;     CHECK(dg1(in, DG_BAT_LOW));
    in.v_bat = 9.8f;     CHECK(!dg1(in, DG_BAT_LOW));
    in.bat_low_act = 1;  CHECK(dg1(in, DG_BAT_LOW));     /* active: holds until 10.0 */
    in.v_bat = 10.1f;    CHECK(!dg1(in, DG_BAT_LOW));
    in.bat_low_act = 0; in.v_bat = 9.3f;
    in.running = 0;      CHECK(!dg1(in, DG_BAT_LOW));    /* cranking dips are not a fault */
    in.running = 1; in.v_bat = 0; CHECK(!dg1(in, DG_BAT_LOW));   /* not measured */

    /* the sheet's stops taken on 9 Dec (decisions log 60) */
    in = dg_base(); in.spd_armed = 1; in.rpm = 1305; CHECK(dg1(in, DG_SPD_LOW_STOP));
    in.rpm = 1310;       CHECK(dg1(in, DG_SPD_LOW_STOP));   /* at or below, as the sheet's */
    in.rpm = 1320;       CHECK(!dg1(in, DG_SPD_LOW_STOP));
    in.rpm = 1305; in.spd_armed = 0; CHECK(!dg1(in, DG_SPD_LOW_STOP));   /* not armed: starting */
    in = dg_base(); in.v_bat = 15.1f; CHECK(dg1(in, DG_ECU_V_HIGH));
    in.v_bat = 14.9f;    CHECK(!dg1(in, DG_ECU_V_HIGH));
    in.running = 0; in.v_bat = 15.1f; CHECK(dg1(in, DG_ECU_V_HIGH));   /* at any time */
    in = dg_base(); in.v_bat = 9.9f; CHECK(dg1(in, DG_ECU_V_LOW));
    in.v_bat = 10.1f;    CHECK(!dg1(in, DG_ECU_V_LOW));
    in.v_bat = 9.9f; in.running = 0; CHECK(!dg1(in, DG_ECU_V_LOW));    /* cranking: not (doubt 2) */
    in.running = 1; in.v_bat = 0; CHECK(!dg1(in, DG_ECU_V_LOW) && !dg1(in, DG_ECU_V_HIGH));
    in = dg_base(); in.stop_sw = 1; CHECK(dg1(in, DG_ESTOP));
    in.stop_sw = 0;      CHECK(!dg1(in, DG_ESTOP));
    in.estop_act = 1;    CHECK(dg1(in, DG_ESTOP));          /* active: held to the ignition cycle */
    in.ign_on = 0;       CHECK(!dg1(in, DG_ESTOP));
}

/* The valve coasts (target 0) but reads half open: amber after 1 s,
 * the engine keeps running, healed 200 ms after it reads shut. */
static void test_diag_egr_stuck_open(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, 3000, &t, &tooth);
    CHECK(io.fault_n == 0);
    io.v_egr = 2.5f;                                    /* 50 % open */
    ecu_hold(&io, 1500, 900, &t, &tooth);
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1500, 200, &t, &tooth);
    CHECK(io.fault_n == 1 && dtc_active(2791, 0) && io.state == ECU_RUN);
    ecu_hold(&io, 1500, 1000, &t, &tooth);             /* a DM1 broadcast, still turning */
    CHECK(spin_spn == 2791 && spin_fmi == 0 && spin_lamps == LAMP_AMBER);
    io.v_egr = 0.5f;
    ecu_hold(&io, 1500, 250, &t, &tooth);
    CHECK(io.fault_n == 0 && !dtc_active(2791, 0));
}

/* 1600 rpm, under the 1650 trip: the high-speed warning after the sheet's
 * 4 s, AMBER -- the lamp rule used to call every speed fault but
 * underspeed red. */
static void test_diag_speed_high(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, 3000, &t, &tooth);
    ecu_hold(&io, 1600, 3900, &t, &tooth);
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1600, 200, &t, &tooth);
    CHECK(io.fault_n == 1 && dtc_active(SPN_SPEED, 16) && io.state == ECU_RUN);
    ecu_hold(&io, 1600, 1000, &t, &tooth);
    CHECK(spin_spn == SPN_SPEED && spin_fmi == 16 && spin_lamps == LAMP_AMBER);
}

/* Coolant volts at the pin for t degC (90..110), Bosch's table in ln(R) */
static float clt_v(float t)
{
    float f = (t - 90.0f) / 10.0f, lo = 243.0f, hi = 187.0f;
    if (t >= 100.0f) { f = (t - 100.0f) / 10.0f; lo = 187.0f; hi = 144.0f; }
    float r = expf(logf(lo) + f * (logf(hi) - logf(lo)));
    return NTC_V(r);
}

/* Coolant on the 25 kVA set (decisions log 35): the DSE never acts on it,
 * so the ECU warns above 100 degC and asks the DSE to stop above 104 (red +
 * Protect), each back 2 degC lower; pin 43's level switch warns. */
static void test_diag_coolant(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    io.v_clt = clt_v(101.0f);
    ecu_hold(&io, 1500, 2100, &t, &tooth);
    CHECK(dtc_active(SPN_CLT, 16) && !dtc_active(SPN_CLT, 0));
    ecu_hold(&io, 1500, 1000, &t, &tooth);
    CHECK(spin_lamps == LAMP_AMBER);
    io.v_clt = clt_v(105.0f);
    ecu_hold(&io, 1500, 2100, &t, &tooth);
    CHECK(dtc_active(SPN_CLT, 0) && io.state == ECU_RUN);       /* the DSE stops it, not us */
    ecu_hold(&io, 1500, 1000, &t, &tooth);
    CHECK((spin_bam_lamps & (LAMP_RED | LAMP_PROTECT)) == (LAMP_RED | LAMP_PROTECT));   /* two DTCs: a BAM */
    io.v_clt = clt_v(103.0f);                                  /* above the stop's 102 return */
    ecu_hold(&io, 1500, 100, &t, &tooth);
    CHECK(dtc_active(SPN_CLT, 0));
    io.v_clt = clt_v(99.0f);                                   /* stop back; warning holds to 98 */
    ecu_hold(&io, 1500, 100, &t, &tooth);
    CHECK(!dtc_active(SPN_CLT, 0) && dtc_active(SPN_CLT, 16));
    io.v_clt = clt_v(97.0f);
    ecu_hold(&io, 1500, 100, &t, &tooth);
    CHECK(!dtc_active(SPN_CLT, 16));
    io.clt_low = 1;                                            /* the level switch opens */
    ecu_hold(&io, 1500, 4900, &t, &tooth);
    CHECK(!dtc_active(111, 18));
    ecu_hold(&io, 1500, 200, &t, &tooth);
    CHECK(dtc_active(111, 18) && io.state == ECU_RUN);
    io.clt_low = 0;
    ecu_hold(&io, 1500, 1100, &t, &tooth);
    CHECK(!dtc_active(111, 18));
}

/* Charging lost long ago: 9.3 V while running. Below 10 V the sheet stops
 * the set after 5 s (158/1, red + Protect; decisions log 60); the 25 kVA
 * DSE's warning (168/18) follows at 10 s. */
static void test_diag_battery_low(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    ecu_hold(&io, 1500, 3000, &t, &tooth);
    io.v_bat = 9.3f;
    ecu_hold(&io, 1500, 4900, &t, &tooth);
    CHECK(io.fault_n == 0);
    ecu_hold(&io, 1500, 200, &t, &tooth);
    CHECK(io.fault_n == 1 && dtc_active(158, 1) && io.state == ECU_RUN);
    ecu_hold(&io, 1500, 4800, &t, &tooth);
    CHECK(io.fault_n == 1);
    ecu_hold(&io, 1500, 200, &t, &tooth);
    CHECK(io.fault_n == 2 && dtc_active(168, 18));
    ecu_hold(&io, 1500, 1000, &t, &tooth);
    CHECK((spin_bam_lamps & (LAMP_RED | LAMP_PROTECT)) == (LAMP_RED | LAMP_PROTECT));
    io.v_bat = 9.8f;                                    /* under the 10.0 V return: still on */
    ecu_hold(&io, 1500, 10, &t, &tooth);
    CHECK(dtc_active(158, 1) && dtc_active(168, 18));
    io.v_bat = 13.8f;
    ecu_hold(&io, 1500, 10, &t, &tooth);
    CHECK(io.fault_n == 0);                             /* both heal at once */
}

/* ECU voltage high (158/0: the sheet's 15 V, 5 s) stops the set at any
 * time, ahead of the 25 kVA DSE's own warning (168/16, 10 s). Low (158/1)
 * is running only: before cranking 9 V is nothing (decisions log 60). */
static void test_diag_ecu_voltage(void)
{
    ecu_io io;
    ecu_up(&io);
    io.v_bat = 9.0f;  ticks(&io, 6000, 1);
    CHECK(!dtc_active(158, 1));
    io.v_bat = 15.5f; ticks(&io, 4900, 1);
    CHECK(!dtc_active(158, 0));
    ticks(&io, 200, 1);
    CHECK(dtc_active(158, 0) && !dtc_active(168, 16));
    CHECK(dm1_first_spn(&io, 158) && dm1_fmi == 0 && dm1_lamps == (LAMP_RED | LAMP_PROTECT));
    io.v_bat = 13.8f; ticks(&io, 10, 1);
    CHECK(!dtc_active(158, 0));
}

/* Before cranking, ignition on. 150 kPa: the oil sensor reads high, 100/2
 * after the sheet's 0.5 s. 500 kPa: nothing reads that at rest but a
 * turning engine -- the speed sensor is the suspect, 190/8 after the
 * sheet's 4 s. Both stop the set (red + Protect; decisions log 60). */
static void test_diag_oil_at_rest(void)
{
    ecu_io io;
    ecu_up(&io);
    io.v_oil = 0.5f + 4.0f * 0.15f;                     /* 150 kPa */
    ticks(&io, 490, 1);
    CHECK(io.fault_n == 0);
    ticks(&io, 20, 1);
    CHECK(io.fault_n == 1 && dtc_active(100, 2));
    CHECK(dm1_first_spn(&io, 100) && dm1_fmi == 2 && dm1_lamps == (LAMP_RED | LAMP_PROTECT));
    io.v_oil = 2.5f;                                    /* 500 kPa */
    ticks(&io, 3990, 1);
    CHECK(!dtc_active(100, 2) && !dtc_active(SPN_SPEED, 8));
    ticks(&io, 20, 1);
    CHECK(io.fault_n == 1 && dtc_active(SPN_SPEED, 8));
    CHECK(io.state != ECU_SHUTDOWN);
}

/* After our own stop (pin 25), oil still falling through 100-200 kPa is
 * not the pre-crank fault: the sheet checks it before cranking only. */
static void test_diag_oil_after_stop(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.stop_sw = 1; ticks(&io, 1, 1);
    io.stop_sw = 0;
    io.v_oil = 0.5f + 4.0f * 0.15f;                     /* 150 kPa, the engine stopped */
    ticks(&io, 4000, 1);
    CHECK(io.state == ECU_SHUTDOWN && !dtc_active(100, 2));
}

/* The stop switch held 2.5 s: the sheet's 970/31, red + Protect, held until
 * the ignition cycles (decisions log 60). A shorter press stops the engine
 * just the same (§18), without the code. */
static void test_estop_dtc(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    io.stop_sw = 1; ticks(&io, 2400, 1);
    io.stop_sw = 0; ticks(&io, 100, 1);
    CHECK(io.state == ECU_SHUTDOWN && log_dtc_find(ecu_nvm_live(), 970, 31) == NULL);
    ign_cycle(&io);
    io.stop_sw = 1; ticks(&io, 2600, 1);
    CHECK(dtc_active(970, 31));
    CHECK(dm1_first_spn(&io, 970) && dm1_fmi == 31 && dm1_lamps == (LAMP_RED | LAMP_PROTECT));
    io.stop_sw = 0; ticks(&io, 3000, 1);
    CHECK(dtc_active(970, 31));                          /* released: still held */
    ign_cycle(&io);
    CHECK(!dtc_active(970, 31));                         /* the ignition cycled */
}

/* Pin 21: water in fuel. Amber after WIF_MS, never a stop; a blip shorter
 * than WIF_MS does nothing; clears after WIF_MS dry. */
static void test_water_in_fuel(void)
{
    ecu_io io;
    ecu_up(&io);
    io.wif = 1;
    ticks(&io, WIF_MS - 10, 1);
    io.wif = 0;
    ticks(&io, 20, 1);
    CHECK(io.fault_n == 0);                    /* a slosh, not water */
    io.wif = 1;
    ticks(&io, WIF_MS, 1);
    CHECK(io.fault_n == 1 && io.state != ECU_SHUTDOWN);
    CHECK(dm1_first_spn(&io, 97) && dm1_fmi == 31);
    CHECK(dm1_lamps == LAMP_AMBER);
    io.wif = 0;
    ticks(&io, WIF_MS, 1);
    CHECK(io.fault_n == 0);
}

/* BOOST-OVP: over BOOST_OV_V for BOOST_OV_MS the boost stops and the
 * engine shuts down, red; a spike shorter than that does nothing; 0 V
 * (not measured) never trips; the latch clears on an ignition cycle. */
static void test_boost_ovp(void)
{
    ecu_io io;
    ecu_up(&io);
    ticks(&io, 50, 1);
    CHECK(io.boost_dis == 0);                  /* not measured: boost runs */
    io.v_boost_rail = 99.7f;
    ticks(&io, 50, 1);
    CHECK(io.boost_dis == 0 && io.fault_n == 0);
    io.v_boost_rail = BOOST_OV_V + 2.0f;
    ticks(&io, BOOST_OV_MS - 5, 1);
    io.v_boost_rail = 99.7f;
    ticks(&io, 10, 1);
    CHECK(io.boost_dis == 0 && io.state != ECU_SHUTDOWN);   /* a spike */
    io.v_boost_rail = BOOST_OV_V + 2.0f;
    ticks(&io, BOOST_OV_MS, 1);
    CHECK(io.boost_dis == 1 && io.state == ECU_SHUTDOWN);
    CHECK(dm1_first_spn(&io, 520192) && dm1_fmi == 0);
    CHECK(dm1_lamps & LAMP_RED);
    io.v_boost_rail = 99.7f;                   /* back down: still latched */
    ticks(&io, 100, 1);
    CHECK(io.boost_dis == 1 && io.state == ECU_SHUTDOWN);
    io.ignition = 0;
    ticks(&io, IGN_OFF_MS, 1);
    io.ignition = 1;
    ticks(&io, 2, 1);
    CHECK(io.boost_dis == 0 && io.state == ECU_WAIT);
}

/* The rail's warnings (14 Nov): held over BOOST_HIGH_V for BOOST_HIGH_MS
 * is amber FMI 16, never a stop -- the hardware zener clamping at 105 V,
 * below the 106 V trip; it clears after as long below. Under BOOST_LOW_V
 * for BOOST_LOW_MS while running is amber FMI 18, the engine kept going. */
static void test_boost_warnings(void)
{
    ecu_io io;
    ecu_up(&io);
    io.v_boost_rail = 105.0f;                  /* clamped by the zener: no trip */
    ticks(&io, BOOST_HIGH_MS - 10, 1);
    CHECK(io.fault_n == 0);
    ticks(&io, 10, 1);
    CHECK(io.fault_n == 1 && io.state != ECU_SHUTDOWN && io.boost_dis == 0);
    CHECK(dm1_first_spn(&io, 520192) && dm1_fmi == 16);
    CHECK(dm1_lamps == LAMP_AMBER);
    io.v_boost_rail = 99.7f;
    ticks(&io, BOOST_HIGH_MS, 1);
    CHECK(io.fault_n == 0);

    uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    tick_t = t;
    CHECK(io.state == ECU_RUN);
    io.v_boost_rail = 60.0f;                   /* the boost has died */
    ecu_hold(&io, 1500, BOOST_LOW_MS + 20, &t, &tooth);
    CHECK(io.state == ECU_RUN && io.fault_n == 1);
    ecu_hold(&io, 1500, 1100, &t, &tooth);     /* the next DM1, still running */
    CHECK(io.state == ECU_RUN);
    CHECK(spin_spn == 520192 && spin_fmi == 18 && spin_lamps == LAMP_AMBER);
}

/* EGR stall: EGR_STALL_MS over EGR_STALL_A coasts the bridge for
 * EGR_COOL_MS, amber, never a stop; the third stall holds it off until
 * the ignition cycles. A current that dips (PWM) still counts. */
static void test_egr_stall(void)
{
    ecu_io io;
    ecu_up(&io);
    io.i_egr = 2.0f;                           /* moving the valve */
    ticks(&io, EGR_STALL_MS * 2, 1);
    CHECK(io.egr_off == 0 && io.fault_n == 0);
    for (int i = 0; i < EGR_STALL_MS * 2; i++) {       /* 6.4 A for 6 ms in every 9 */
        io.i_egr = i % 3 ? 6.4f : 1.0f;
        ticks(&io, 3, 1);
    }
    CHECK(io.egr_off == 1);
    CHECK(io.state != ECU_SHUTDOWN && dm1_first_spn(&io, 2791) && dm1_fmi == 6);
    CHECK(!(dm1_lamps & LAMP_RED));
    io.i_egr = 0.0f;                           /* coasting: no current */
    ticks(&io, EGR_COOL_MS + 5, 1);
    CHECK(io.egr_off == 0);                    /* tries again */
    for (int n = 1; n < EGR_STALL_TRIES; n++) {
        io.i_egr = 6.4f;
        ticks(&io, EGR_STALL_MS + 5, 1);
        CHECK(io.egr_off == 1);
        io.i_egr = 0.0f;
        ticks(&io, EGR_COOL_MS + 5, 1);
    }
    CHECK(io.egr_off == 1);                    /* third stall: held off */
    io.ignition = 0;
    ticks(&io, IGN_OFF_MS + 1, 1);            /* the first tick latches SHUTDOWN */
    io.ignition = 1;
    ticks(&io, 2, 1);
    CHECK(io.state == ECU_WAIT && io.egr_off == 0);
}

/* ---- the cascades (decisions log 23) ---- */

/* The metering valve's inner loop (decisions log 23, 25). Without a
 * measurement the duty is the command times MU_V_FULL / battery; with
 * one, it holds the commanded current at both corners of the measured
 * coil: 2.5 ohm cold (1.85) and 5 ohm hot (6.91), on 11 to 16 V. */
static float mu_coil(float cmd, float r, float vb, uint8_t valid, float *duty)
{
    mu_t m;
    mu_reset(&m);
    float i = 0, d = 0;
    for (int k = 0; k < 3000; k++) {
        d = mu_step(&m, cmd, i, valid, vb, 0.001f);
        i += (d * vb / r - i) * (0.001f / 0.003f);           /* tau 3 ms */
    }
    if (duty) *duty = d;
    return i;
}

static void test_metering_current_loop(void)
{
    mu_t m;
    mu_reset(&m);
    CHECK(near(mu_step(&m, 0.4f, 0, 0, 13.5f, 0.001f), 0.4f * MU_V_FULL / 13.5f, 1e-6f));
    CHECK(near(mu_step(&m, 0.4f, 0, 0, 0.0f, 0.001f), 0.4f * MU_V_FULL / MU_V_NOM, 1e-6f));  /* no reading */
    CHECK(near(mu_step(&m, 0.4f, 0, 0, 24.0f, 0.001f), 0.4f * MU_V_FULL / MU_V_NOM, 1e-6f)); /* implausible */
    CHECK(near(mu_step(&m, 0.4f, 0, 0, 12.0f, 0.001f), 0.4f * MU_V_FULL / 12.0f, 1e-6f));
    /* feedforward alone into a nominal coil: the commanded current */
    CHECK(near(mu_coil(0.5f, MU_R_NOM, 13.5f, 0, NULL), 0.5f * MU_I_FULL, 0.01f));
    /* closed loop, both corners, half and full command */
    float d;
    CHECK(near(mu_coil(0.5f, 6.91f, 11.0f, 1, &d), 0.5f * MU_I_FULL, 0.01f));
    CHECK(near(mu_coil(1.0f, 6.91f, 13.5f, 1, &d), MU_I_FULL, 0.015f));     /* closes the valve */
    CHECK(d > 0.85f);                                        /* it had to push: 0.92 duty */
    /* on 11 V the hot 5 ohm coil cannot reach 1.8 A: the loop saturates
     * at full duty, 11 / 6.91 = 1.59 A (decisions log 27) */
    CHECK(near(mu_coil(1.0f, 6.91f, 11.0f, 1, &d), 11.0f / 6.91f, 0.02f));
    CHECK(d > 0.99f);
    CHECK(near(mu_coil(0.5f, 1.85f, 16.0f, 1, &d), 0.5f * MU_I_FULL, 0.01f));
    CHECK(near(mu_coil(1.0f, 1.85f, 16.0f, 1, &d), MU_I_FULL, 0.015f));
    CHECK(d < 0.25f);                                        /* and to hold back: 0.21 duty */
    /* feedforward only, the corners miss: the hot high coil short, the
     * cold low one over. Up to idle (1.4 A) the cold low coil stays under
     * the over-current line; at command 1.0 it goes over (3.65 A), and
     * feedforward alone only runs once the measurement is distrusted */
    CHECK(mu_coil(0.5f, 6.91f, 11.0f, 0, NULL) < 0.6f * 0.5f * MU_I_FULL);
    CHECK(mu_coil(1.4f / MU_I_FULL, 1.85f, 13.5f, 0, NULL) < DG_MU_MAX_A);
    CHECK(mu_coil(1.0f, 1.85f, 13.5f, 0, NULL) > DG_MU_MAX_A);
    /* THE FALLBACK (decisions log 34). Never learned: nominal, as before.
     * Learned on the coldest lowest coil: it gets the command, not 3.65 A. */
    CHECK(mu_fallback_cmd(0.6f, MU_R_NOM) == 0.6f);
    CHECK(mu_coil(mu_fallback_cmd(1.0f, MU_R_LO), 1.85f, 16.0f, 0, NULL) <= MU_I_FULL * 1.01f);
    /* learned on a hot 5 ohm coil (6.91), then the reading is lost: the
     * fallback still carries the command, within the learning's 8 % */
    {
        static const float rr[] = { 6.91f, 1.85f };
        for (int c = 0; c < 2; c++) {
            mu_t m; mu_reset(&m);
            float i = 0, d = 0, r = MU_R_LO;
            for (int k = 0; k < 8000; k++) {
                r = mu_r_learn(r, d, 13.5f, i);
                d = mu_step(&m, 0.7f, i, 1, 13.5f, 0.001f);
                i += (d * 13.5f / rr[c] - i) * (0.001f / 0.003f);
            }
            CHECK(fabsf(r - rr[c]) / rr[c] < 0.03f);          /* this model has no diode drop */
            CHECK(fabsf(mu_coil(mu_fallback_cmd(0.7f, r), rr[c], 13.5f, 0, NULL) - 0.7f * MU_I_FULL)
                  < 0.08f * 0.7f * MU_I_FULL);
        }
    }
    /* no learning below MU_R_LEARN_A or with an implausible battery */
    CHECK(mu_r_learn(3.0f, 0.3f, 13.5f, 0.5f) == 3.0f);
    CHECK(mu_r_learn(3.0f, 0.3f, 30.0f, 1.2f) == 3.0f);
}

/* The EGR position loop: it reaches a target on a motor-and-spring valve,
 * coasts at the closed target, and coasts when disabled. */
static void test_egr_position_loop(void)
{
    egrp_t e;
    egrp_reset(&e);
    float pos = 0, vel = 0, duty = 0;
    for (int k = 0; k < 3000; k++) {
        duty = egrp_step(&e, 40.0f, pos, 1, 0.001f);
        float acc = 4000.0f * duty - 20.0f * vel - 30.0f * pos;  /* motor, friction, spring */
        vel += acc * 0.001f;
        pos += vel * 0.001f;
        if (pos < 0) { pos = 0; vel = 0; }
        if (pos > 100) { pos = 100; vel = 0; }
    }
    CHECK(fabsf(pos - 40.0f) < 1.0f);
    CHECK(fabsf(duty) <= EGR_DUTY_MAX);
    CHECK(egrp_step(&e, 0.0f, pos, 1, 0.001f) == 0.0f);          /* closed target: coast */
    CHECK(egrp_step(&e, 40.0f, pos, 0, 0.001f) == 0.0f);         /* disabled: coast */
    CHECK(egr_target_pct(30.0f) == 0.0f);                        /* no EGR until calibrated */
}

/* The speed states: idle for its time, then operating, then steady once
 * within the band long enough; off when the engine stops running. */
static void test_speed_states(void)
{
    uint8_t idle, st;
    spdst_reset();
    spdst_step(0, 0, 1500, 3000, &idle, &st);
    CHECK(st == SPD_OFF && !idle);
    spdst_step(1, 1000, 1500, 3000, &idle, &st);
    CHECK(st == SPD_IDLE && idle);
    for (int k = 0; k < 2999; k++)
        spdst_step(1, 1000, 1500, 3000, &idle, &st);
    CHECK(st == SPD_IDLE);
    spdst_step(1, 1000, 1500, 3000, &idle, &st);
    CHECK(st == SPD_OPERATING && !idle);
    for (int k = 0; k < SPD_STEADY_MS; k++)
        spdst_step(1, 1505, 1500, 3000, &idle, &st);
    CHECK(st == SPD_STEADY);
    spdst_step(1, 1540, 1500, 3000, &idle, &st);                 /* beyond twice the band */
    CHECK(st == SPD_OPERATING);
    spdst_step(0, 1540, 1500, 3000, &idle, &st);
    CHECK(st == SPD_OFF);
    /* no idle time: straight to operating */
    spdst_step(1, 600, 1500, 0, &idle, &st);
    CHECK(st == SPD_OPERATING && !idle);
    /* the governor holds the idle speed while told to */
    gov_t g;
    gov_reset(&g, 10, 700);
    for (int k = 0; k < 2000; k++)
        gov_step(&g, 1000, 0, 1, 0.001f);
    CHECK(g.set == GOV_IDLE_RPM);
    for (int k = 0; k < 2000; k++)
        gov_step(&g, 1000, 0, 0, 0.001f);
    CHECK(g.set == GOV_RPM_SET);                                 /* then on to rated */
}

/* The whole ECU at nominal battery: the scenarios' engine starts and runs
 * with the cascades in, and the speed state reaches STEADY. */
static void test_cascade_in_ecu(void)
{
    ecu_io io; uint32_t t; int tooth;
    ecu_running(&io, &t, &tooth);
    CHECK(io.state == ECU_RUN && io.spd_state == SPD_OPERATING);
    ecu_hold(&io, 1500, 3000, &t, &tooth);
    CHECK(io.spd_state == SPD_STEADY);
    CHECK(io.egr_duty == 0.0f);                                  /* no EGR target yet: coast */
    CHECK(io.meter_duty >= 0.0f && io.meter_duty <= 1.0f);
}

int main(void)
{
    test_io_size();
    test_metering_current_loop();
    test_egr_position_loop();
    test_speed_states();
    test_cascade_in_ecu();
    test_boost_ovp();
    test_boost_warnings();
    test_egr_stall();
    test_crank_sync();
    test_crank_rpm_gap();
    test_crank_phase();
    test_crank_bad_gap();
    test_crank_timeout();
    test_crank_wrap();
    test_sens_convert();
    test_sens_ratiometric();
    test_sens_open();
    test_sens_low();
    test_sens_5v_short();
    test_sens_oil_px3();
    test_sens_aux_bts();
    test_gov();
    test_rail();
    test_inject_dur();
    test_cal_tables();
    test_inject_once_per_cycle();
    test_inject_soi_in_gap();
    test_safety();
    test_faults();
    test_j1939_id();
    test_eec1();
    test_et1();
    test_dm1_single();
    test_dm1_bam();
    test_dm1_spn_high();
    test_ecu_start();
    test_ecu_overspeed_edge();
    test_ecu_ignition();
    test_ecu_crank_loss();
    test_ecu_oil_clt_sensor_stop();
    test_rail_sensor_stop();
    test_lamps_sheet_stops();
    test_ecu_wdg();
    test_ecu_can_rates();
    test_ecu_can_overflow();
    test_ecu_sensor_fault_clears();
    test_inject_cancel_visible();
    test_crank_poll_before_last();
    test_crank_stray_cam();
    test_cam_three_plus_one();
    test_cam_two_two();
    test_cam_alike_never_phases();
    test_cam_noise_while_learning();
    test_sens_hold_while_bad();
    test_crank_glitch();
    test_gov_ramp();
    test_ecu_rpm_decays();
    test_sens_clt_hot_not_short();
    test_inject_lead();
    test_ecu_shutdown_valve_closed();
    test_ecu_tick_before_edge();
    test_crank_after_pause();
    test_ecu_ignition_dip_keeps_latch();
    test_ecu_lost_tooth();
    test_ecu_ms_wrap();
    test_ecu_bam_not_split();
    test_nvm_size();
    test_crc32();
    test_crc32_matches_bitwise();
    test_nvm_pick();
    test_nvm_old_version();
    test_ecu_nvm_load();
    test_log_ring();
    test_ecu_wdg_needs_background();
    test_ecu_power_on_event();
    test_ecu_hour();
    test_ecu_save_rate();
    test_ecu_storage_dead();
    test_dtc_first_and_count();
    test_dtc_full();
    test_dm3_clear();
    test_ecu_history_survives_ignition_cycle();
    test_rec_pre_post();
    test_rec_two_slots();
    test_ecu_trip_saves_now();
    test_request_parse();
    test_hours();
    test_dm2_empty();
    test_dtc_carried();
    test_dm1_full_table();
    test_dm4_layout();
    test_ecu_dm3_request();
    test_ecu_dm2_waits_for_bam();
    test_ecu_load_marks_inactive();
    test_j1939_nack_unsupported();
    test_j1939_dm3_acknowledged();
    test_j1939_requests_answered();
    test_j1939_dm2_lamps_now();
    test_j1939_address_is_engine1();
    test_j1939_claim_first();
    test_j1939_name_from_serial();
    test_j1939_claim_on_request();
    test_j1939_claim_defended();
    test_j1939_claim_lost();
    test_j1939_dm1_on_change();
    test_j1939_dm1_change_limited();
    test_j1939_oc_key_cycle();
    test_j1939_oc_after_heal();
    test_j1939_oc_power_loss();
    test_j1939_oc_trip_again();
    test_ecu_flapping_sensor_keeps_log();
    test_ecu_dm1_not_starved();
    test_ecu_wdg_reset_saved();
    test_ecu_bam_dt_not_dropped();
    test_underspeed();
    test_underspeed_stop();
    test_main_relay_held_with_ignition();
    test_afterrun_waits_for_stop_and_save();
    test_afterrun_waits_for_save_gap();
    test_afterrun_cap();
    test_afterrun_cancelled_by_ignition();
    test_stop_switch();
    test_water_in_fuel();
    test_deb();
    test_diag_cond();
    test_diag_egr_stuck_open();
    test_diag_speed_high();
    test_diag_battery_low();
    test_diag_ecu_voltage();
    test_diag_coolant();
    test_diag_oil_at_rest();
    test_diag_oil_after_stop();
    test_estop_dtc();
    test_isotp_roundtrip();
    test_isotp_lost_cf();
    test_link_roundtrip();
    test_link_bad_crc();
    test_svc_seed_key();
    test_svc_timeout();
    test_svc_engine_turning();
    test_eol_write_lock();
    test_eol_trim_range();
    test_eol_missing_raises_628();
    test_trim_applied();
    test_boot_request();
    test_can2_read();
    test_reset_refused_running();
    test_can2_lost_fc();
    test_dtc_code_table();
    test_uds_read_dtcs_empty();
    test_uds_read_dtcs_status();
    test_uds_read_dtcs_nrc();
    test_uds_read_dtcs_on_can();
    test_uds_clear_dtcs();
    test_uds_software_id();
    test_stopped_after_long_rest();
    test_eol_partial_keeps_628();
    test_usb_served_in_tick();
    test_eol_save_handshake();
    test_siphash_key();
    printf("%s: %d failure(s)\n", fails ? "FAIL" : "ok", fails);
    return fails != 0;
}
