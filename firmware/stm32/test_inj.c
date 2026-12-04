/* The injector sequencing (inj_logic.c) against a coil model, on the PC.
 * Coil: 200 uH, 0.5 ohm (injector_boost.cir). Rails: 100 V boost, 13.5 V
 * battery, 0.7 V diodes. The ADC samples every 0.45 us (ADC1 at 6.5
 * cycles) and the watchdog fires on the first sample past the level.
 * Cases 17-18 replace the ideal 100 V with the real reservoir (reservoir()).
 *
 *   zig cc -std=c99 -Wall -Wextra -Werror -Ifirmware/stm32 \
 *       firmware/stm32/test_inj.c firmware/stm32/inj_logic.c -o t && ./t */
#include <stdio.h>
#include <string.h>
#include "inj_logic.h"
#include "board.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    double i;                         /* coil current, A */
    double i_max, hold_min, hold_max; /* over the hold window */
    double t_peak;                    /* first time at the peak level, us */
    uint32_t t_off;                   /* when every gate went off, us */
    int broken_sense, stuck_high;
    int bank_seen;                    /* the high side that fired: 0 A, 1 B */
    double r;                         /* coil resistance, ohm (0 = the nominal 0.5) */
    double dead_after;                /* the sense reads 0 from this time, us (0 = never) */
    double short_after;               /* the injector path shorts from this time, us: 50 mohm, 2 uH of harness */
    double boost_us;                  /* time with a boost high side on and the coil driven, us */
    /* the boost reservoir; rail_c 0 = an ideal 100 V rail */
    double rail_c;                    /* F */
    double conv_a, v_set;             /* the converter: this much while under its setpoint */
    double mon_gain;                  /* the monitor's reading over the truth */
    double vb, vmon;                  /* the rail, and BOOST_MON's filtered view of it, V */
} coil_t;

/* 41 uF (C401 + C420). On it stand 17.6 mA at 100 V (run_sim.py
 * `standing`: the 22k bleed, the 1.005M monitor, the zener's 15k from 39
 * V, the 5 mA gate rail and the controller's 3.9 mA); the coil draws
 * from it with a boost high side on and returns its current at turn-off.
 * BOOST_MON is 24.3 kohm and 10 nF. */
static void reservoir(coil_t *c, double conv_a, double v_set, double mon_gain)
{
    c->rail_c = 41e-6;
    c->conv_a = conv_a;
    c->v_set = v_set;
    c->mon_gain = mon_gain;
    c->vb = c->vmon = v_set;
}

static void rail_step(coil_t *c, double drawn, double dt)
{
    double standing = c->vb / 22e3 + c->vb / 1.005e6 + (c->vb - 39.0) / 15e3 + 5e-3 + 3.9e-3;
    double in = c->vb < c->v_set ? c->conv_a : 0;
    c->vb += (in - standing - drawn) / c->rail_c * dt;
    c->vmon += (c->vb - c->vmon) / 243e-6 * dt;
}

static double sense(const coil_t *c, uint8_t gates, double t)
{
    if (c->stuck_high)
        return 30.0;
    if (c->broken_sense || (c->dead_after > 0 && t >= c->dead_after))
        return 0.0;
    return (gates & (G_LS1 | G_LS2 | G_LS3)) ? c->i : 0.0;
}

/* run from t0 to t1 us; the timer runs on whole microseconds */
static void run(inj_t *s, coil_t *c, uint32_t t0, uint32_t t1, uint32_t hold_from, uint32_t hold_to)
{
    const double L = 200e-6, R = c->r > 0 ? c->r : 0.5, dt = 0.05e-6;
    double t = t0, next_adc = t0;
    uint32_t us = t0;
    uint8_t prev = 0;
    while (t < t1) {
        if (t >= us) {
            if (c->rail_c > 0 && us % 1000u == 0)       /* the 1 ms tick's reading */
                inj_set_rail(s, (float)(c->vmon * c->mon_gain));
            uint32_t nt;
            if (inj_next(s, &nt) && (int32_t)(us - nt) >= 0)
                inj_timer(s, us);
            us++;
        }
        uint8_t g = s->gates;
        if (g & (G_HS_A | G_HS_A_BAT))
            c->bank_seen = 0;
        if (g & (G_HS_B | G_HS_B_BAT))
            c->bank_seen = 1;
        if (prev && !g)
            c->t_off = (uint32_t)t;
        prev = g;
        int ls = (g & (G_LS1 | G_LS2 | G_LS3)) != 0;
        if (ls && (g & (G_HS_A | G_HS_B)))
            c->boost_us += dt * 1e6;
        double vb = c->rail_c > 0 ? c->vb : 100.0, v, drawn = 0;
        if (!ls) {
            v = c->i > 0 ? -(vb + 0.7) : 0;            /* recirculation into the boost rail */
            drawn = -c->i;
        } else if (g & (G_HS_A | G_HS_B)) {
            v = vb;
            drawn = c->i;
        } else if (g & (G_HS_A_BAT | G_HS_B_BAT))
            v = 13.5;
        else
            v = c->i > 0 ? -0.7 : 0;                   /* D_fw */
        int shorted = c->short_after > 0 && t >= c->short_after;
        c->i += (v - c->i * (shorted ? 0.05 : R)) / (shorted ? 2e-6 : L) * dt;
        if (c->i < 0)
            c->i = 0;
        if (c->rail_c > 0)
            rail_step(c, drawn, dt);
        if (c->i > c->i_max)
            c->i_max = c->i;
        if (c->t_peak == 0 && c->i >= INJ_PEAK_A)
            c->t_peak = t - t0;
        if (t >= hold_from && t < hold_to) {
            if (c->i < c->hold_min) c->hold_min = c->i;
            if (c->i > c->hold_max) c->hold_max = c->i;
        }
        if (t >= next_adc) {
            next_adc += 0.45;
            if (s->watch != W_OFF) {                   /* ADC1 is stopped while nothing is watched (inj_hw.c apply) */
                double a = sense(c, g, t);
                uint16_t cnt = (uint16_t)(a / A_PER_V_INJ / VDDA_NOM * 4095.0);
                if (s->active >= 0 && cnt >= s->c_over)
                    inj_over(s);
                else if (s->watch == W_ABOVE && cnt > s->lvl)
                    inj_cross(s, us);
                else if (s->watch == W_BELOW && cnt < s->lvl)
                    inj_cross(s, us);
            }
        }
        t += dt * 1e6;
    }
}

static void fresh(inj_t *s, coil_t *c)
{
    inj_init(s);
    inj_set_rail(s, 100.0f);
    memset(c, 0, sizeof *c);
    c->hold_min = 1e9;
}

/* n injections at 1500 rpm, the cylinders in turn, each commanded 5 ms
 * before its start */
static void engine(inj_t *s, coil_t *c, int n, uint32_t dur)
{
    uint32_t t = 0;
    for (int k = 0; k < n; k++) {
        uint32_t start = 5000u + 26667u * (uint32_t)k;
        inj_command(s, k % INJ_NCYL, start, dur);
        run(s, c, t, start + 21667u, 0, 0);
        t = start + 21667u;
    }
}

int main(void)
{
    inj_t s;
    coil_t c;

    /* 1. a 1.5 ms injection on cylinder 1 */
    fresh(&s, &c);
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 1400, 2450);
    CHECK(c.t_peak - 1000 > 30 && c.t_peak - 1000 < 50, "peak after %.1f us (38 nominal)",
          c.t_peak - 1000);
    CHECK(c.i_max < INJ_PEAK_A + 1.0, "peak overshoot to %.2f A", c.i_max);
    CHECK(c.hold_min > INJ_HOLD_LO_A - 0.5 && c.hold_max < INJ_HOLD_HI_A + 0.5,
          "hold %.2f..%.2f A", c.hold_min, c.hold_max);
    CHECK(c.t_off >= 2500 && c.t_off <= 2501, "gates off at %u us, want 2500", c.t_off);
    CHECK(s.n_done == 1 && s.active < 0 && s.gates == 0, "done %u", s.n_done);
    CHECK(c.bank_seen == 0, "cylinder 1 on bank A");
    CHECK(c.i < 0.01, "current gone after the end: %.3f A", c.i);

    /* 2. cylinder 2 is bank B */
    fresh(&s, &c);
    inj_command(&s, 1, 500, 800);
    run(&s, &c, 0, 2000, 0, 0);
    CHECK(c.bank_seen == 1 && s.n_done == 1, "cylinder 2 on bank B");

    /* 3. a cancel before the start: nothing happens */
    fresh(&s, &c);
    inj_command(&s, 2, 1000, 1000);
    run(&s, &c, 0, 500, 0, 0);
    inj_command(&s, 2, 0, 0);
    run(&s, &c, 500, 3000, 0, 0);
    CHECK(c.i_max == 0 && s.n_done == 0, "cancelled, yet %.2f A", c.i_max);

    /* 4. a cancel after the start: it runs to its end */
    fresh(&s, &c);
    inj_command(&s, 0, 1000, 1000);
    run(&s, &c, 0, 1200, 0, 0);
    inj_command(&s, 0, 0, 0);
    run(&s, &c, 1200, 3000, 0, 0);
    CHECK(s.n_done == 1 && c.t_off >= 2000 && c.t_off <= 2001, "ran to %u", c.t_off);

    /* 5. two at once: the second is refused */
    fresh(&s, &c);
    inj_command(&s, 0, 1000, 1000);
    inj_command(&s, 1, 1500, 1000);
    run(&s, &c, 0, 4000, 0, 0);
    CHECK(s.n_done == 1 && s.n_overlap == 1, "done %u overlap %u", s.n_done, s.n_overlap);

    /* 6. a dead current sense: ends at the peak timeout, not at 100 V forever */
    fresh(&s, &c);
    c.broken_sense = 1;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    CHECK(s.n_peak_timeout == 1 && c.t_off <= 1000 + INJ_PEAK_MAX_US + 1,
          "timeout %u, off at %u", s.n_peak_timeout, c.t_off);
    CHECK(c.i_max < 0.5 * INJ_PEAK_MAX_US + 1, "dead sense reached %.1f A", c.i_max);

    /* 7. a start found late is skipped */
    fresh(&s, &c);
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 1100, 3000, 0, 0);
    CHECK(s.n_late == 1 && c.i_max == 0, "late %u", s.n_late);

    /* 8. the cap */
    fresh(&s, &c);
    inj_command(&s, 0, 1000, 9000);
    run(&s, &c, 0, 8000, 0, 0);
    CHECK(s.n_capped == 1 && c.t_off >= 1000 + INJ_CAP_US && c.t_off <= 1001 + INJ_CAP_US,
          "capped %u off at %u", s.n_capped, c.t_off);

    /* 9. over-current: off at once */
    fresh(&s, &c);
    c.stuck_high = 1;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    CHECK(s.n_over == 1 && c.t_off <= 1002, "over %u off at %u", s.n_over, c.t_off);

    /* 10. the microsecond clock wraps mid-injection */
    fresh(&s, &c);
    inj_command(&s, 0, 0xFFFFFC00u, 1500);
    run(&s, &c, 0xFFFFF000u, 0xFFFFFFF0u, 0, 0);
    CHECK(s.active == 0, "running across the wrap");
    run(&s, &c, 0, 2000, 0, 0);
    CHECK(s.n_done == 1, "ended after the wrap");

    /* 11. one command per cylinder, a full cycle at 1500 rpm */
    fresh(&s, &c);
    for (int k = 0; k < 3; k++)
        inj_command(&s, k, 1000 + 26667u * (uint32_t)k, 1500);
    run(&s, &c, 0, 82000, 0, 0);
    CHECK(s.n_done == 3 && s.n_overlap == 0 && s.n_late == 0, "cycle done %u", s.n_done);

    CHECK(s.n_hold_short == 0, "hold short %u on the nominal coil", s.n_hold_short);

    /* 12. the owner's rating, 0.2-2.0 ohm (decisions log 38). 0.2 holds;
     * 2.0 at 20 C is 2.83 hot (125 C): it cannot reach 9 A from 13.5 V, and is counted */
    fresh(&s, &c);
    c.r = 0.2;                        /* L/R = 1 ms: the fall from the peak to 9 A */
    inj_command(&s, 0, 1000, 1500);   /* through D_fw takes ~0.55 ms, so the hold */
    run(&s, &c, 0, 3000, 1700, 2450); /* is judged from 1.7 ms */
    CHECK(c.hold_min > INJ_HOLD_LO_A - 0.5 && c.hold_max < INJ_HOLD_HI_A + 0.5 && s.n_hold_short == 0,
          "0.2 ohm hold %.2f..%.2f A, short %u", c.hold_min, c.hold_max, s.n_hold_short);
    CHECK(s.n_assist == 0, "0.2 ohm: no boost in the hold (assist %u)", s.n_assist);

    /* 13. boost-assisted hold (decisions log 44). 2.0 ohm, the top of the
     * owner's rating at 20 C: the battery alone reaches 6.75 A, short of
     * the 9 A band. The first injection finds it out after
     * INJ_HOLD_SHORT_US and switches the bank to assisted hold; the next
     * one holds in the band from the start, inside the boost budget. */
    fresh(&s, &c);
    c.r = 2.0;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    CHECK(s.n_hold_short == 1 && s.n_assist == 1 && s.assist[0] == 1 && s.assist[1] == 0,
          "2.0 ohm: found short %u, assisted %u, bank A %u, bank B %u",
          s.n_hold_short, s.n_assist, s.assist[0], s.assist[1]);
    CHECK(s.n_done == 1 && s.n_over == 0 && s.n_assist_timeout == 0, "2.0 ohm: first ran to its end");
    c.i_max = 0; c.hold_min = 1e9; c.hold_max = 0; c.boost_us = 0;
    uint32_t cap0 = s.n_assist_capped;  /* the first, 1.5 ms long, may use up its budget */
    inj_command(&s, 2, 4000, 800);    /* cylinder 3, bank A too: a no-load pulse */
    run(&s, &c, 3000, 6000, 4150, 4790);
    CHECK(c.hold_min > INJ_HOLD_LO_A - 0.5 && c.hold_max < INJ_HOLD_HI_A + 0.5,
          "2.0 ohm assisted hold %.2f..%.2f A", c.hold_min, c.hold_max);
    CHECK(s.n_hold_short == 1 && s.n_assist == 2 && s.n_assist_capped == cap0,
          "2.0 ohm second: short %u (no new search), assisted %u, capped %u",
          s.n_hold_short, s.n_assist, s.n_assist_capped - cap0);
    CHECK(s.assist_us <= INJ_ASSIST_MAX_US, "2.0 ohm: %u us of boost in the hold", s.assist_us);
    CHECK(c.t_off >= 4800 && c.t_off <= 4801 && c.i < 0.01, "2.0 ohm second: off at %u", c.t_off);

    /* 14. bank B is not assisted because bank A is */
    inj_command(&s, 1, 7000, 800);
    run(&s, &c, 6000, 9000, 0, 0);
    CHECK(s.assist[1] == 1 && s.n_hold_short == 2, "2.0 ohm bank B found on its own (short %u)", s.n_hold_short);

    /* 15. 2.83 ohm (2.0 at 20 C, hot): more than the budget can hold for
     * 1.5 ms. The boost stops at INJ_ASSIST_MAX_US, counted; the
     * injection still ends on time and nothing trips. */
    fresh(&s, &c);
    c.r = 2.83;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    c.boost_us = 0;
    inj_command(&s, 0, 4000, 1500);
    run(&s, &c, 3000, 6000, 0, 0);
    CHECK(s.n_assist_capped >= 1 && s.assist_us >= INJ_ASSIST_MAX_US && s.assist_us <= INJ_ASSIST_MAX_US + 2,
          "2.83 ohm: capped %u at %u us of boost", s.n_assist_capped, s.assist_us);
    CHECK(s.n_done == 2 && s.n_over == 0 && s.n_peak_timeout == 0 && s.n_assist_timeout == 0,
          "2.83 ohm: done %u over %u", s.n_done, s.n_over);
    CHECK(c.boost_us < 60.0 + INJ_ASSIST_MAX_US + 5.0, "2.83 ohm: boost on %.1f us in all (peak + budget)", c.boost_us);
    CHECK(c.t_off >= 5500 && c.t_off <= 5501, "2.83 ohm: off at %u", c.t_off);

    /* 16. the sense dies during an assisted hold: the top-up never sees
     * HI, so it ends at INJ_ASSIST_ON_MAX_US, not with 100 V held on */
    fresh(&s, &c);
    c.r = 2.0;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    c.dead_after = 4120;              /* the first top-up is done by ~4110 */
    c.i_max = 0;
    inj_command(&s, 0, 4000, 1500);
    run(&s, &c, 3000, 6000, 0, 0);
    CHECK(s.n_assist_timeout == 1 && c.t_off <= 4120 + INJ_ASSIST_ON_MAX_US + 2,
          "dead sense in assist: timeout %u, off at %u", s.n_assist_timeout, c.t_off);
    CHECK(c.i_max < INJ_OVER_A, "dead sense in assist reached %.1f A", c.i_max);

    /* 17. the real reservoir (decisions log 48) and the converter's design
     * 50 mA: a 2.0 ohm coil through 20 kW pulses (850 us), the cylinders in
     * turn at 1500 rpm. A full boost budget every time drains the rail
     * faster than 50 mA refills it, until peaks time out; the budget must
     * follow the rail, so no injection is lost and the boost still helps. */
    fresh(&s, &c);
    reservoir(&c, 0.050, 99.7, 1.0);
    c.r = 2.0;
    engine(&s, &c, 30, 850);
    CHECK(s.n_done == 30 && s.n_peak_timeout == 0, "design converter: %u of 30 done, %u peaks lost",
          s.n_done, s.n_peak_timeout);
    CHECK(s.n_assist >= 15, "design converter: the boost helped %u holds of 30", s.n_assist);

    /* 18. and costs nothing when the converter keeps up: 100 mA, on a board
     * whose setpoint (97.7 V) and monitor (2 % low) are both at the bottom
     * of their tolerance. Every start finds the rail full; the last hold
     * uses its whole budget. */
    fresh(&s, &c);
    reservoir(&c, 0.100, 97.7, 0.98);
    c.r = 2.0;
    engine(&s, &c, 12, 850);
    CHECK(s.n_done == 12 && s.n_peak_timeout == 0 && s.n_rail_low == 0,
          "healthy converter: done %u, peaks lost %u, low-rail starts %u", s.n_done, s.n_peak_timeout, s.n_rail_low);
    CHECK(s.assist_us >= INJ_ASSIST_MAX_US, "healthy converter: the last hold had %u of %u us",
          s.assist_us, INJ_ASSIST_MAX_US);

    /* 19. the budget follows the rail at the start: halfway between
     * INJ_ASSIST_NONE_V and _FULL_V, half; at _NONE_V, no boost in the
     * hold at all, the battery alone. Both counted. */
    fresh(&s, &c);
    c.r = 2.0;
    inj_command(&s, 0, 1000, 1500);   /* finds bank A short, on a full rail */
    run(&s, &c, 0, 3000, 0, 0);
    inj_set_rail(&s, 0.5f * (INJ_ASSIST_NONE_V + INJ_ASSIST_FULL_V));
    inj_command(&s, 2, 4000, 1500);   /* cylinder 3, bank A */
    run(&s, &c, 3000, 6000, 0, 0);
    CHECK(s.assist_us + 1 >= INJ_ASSIST_MAX_US / 2 && s.assist_us <= INJ_ASSIST_MAX_US / 2 + 1 && s.n_rail_low == 1,
          "rail halfway: %u us of boost in the hold (want %u), low-rail starts %u",
          s.assist_us, INJ_ASSIST_MAX_US / 2, s.n_rail_low);
    uint32_t assisted0 = s.n_assist;
    c.boost_us = 0; c.hold_max = 0;
    inj_set_rail(&s, INJ_ASSIST_NONE_V);
    inj_command(&s, 2, 7000, 1500);
    run(&s, &c, 6000, 9000, 7300, 8450);
    CHECK(s.n_assist == assisted0 && s.assist_us == 0 && c.boost_us < INJ_PEAK_MAX_US && s.n_rail_low == 2,
          "rail at the bottom: assisted %u more, %u us, boost on %.1f us in all, low-rail starts %u",
          s.n_assist - assisted0, s.assist_us, c.boost_us, s.n_rail_low);
    CHECK(c.hold_max < INJ_HOLD_LO_A && s.n_done == 3 && s.n_peak_timeout == 0,
          "rail at the bottom: the battery alone held %.2f A at most, done %u", c.hold_max, s.n_done);
    inj_set_rail(&s, 0.0f);           /* an open monitor divider reads nothing: none either */
    inj_command(&s, 2, 10000, 1500);
    run(&s, &c, 9000, 12000, 0, 0);
    CHECK(s.assist_us == 0 && s.n_assist == assisted0 && s.n_rail_low == 3 && s.n_done == 4,
          "rail read as 0 V: %u us of boost, low-rail starts %u, done %u", s.assist_us, s.n_rail_low, s.n_done);

    /* 20. over-current is watched in the battery-only hold too: a short
     * there, after a zero budget and after a spent one, is cut at once
     * (AWD2), not left to the injection's end */
    fresh(&s, &c);
    c.r = 2.0;
    inj_command(&s, 0, 1000, 1500);   /* finds bank A short */
    run(&s, &c, 0, 3000, 0, 0);
    inj_set_rail(&s, INJ_ASSIST_NONE_V);
    c.i_max = 0;
    c.short_after = 4700;             /* mid-hold, the battery alone */
    inj_command(&s, 2, 4000, 1500);
    run(&s, &c, 3000, 6000, 0, 0);
    CHECK(s.n_over == 1 && c.t_off <= 4705 && c.i_max < INJ_OVER_A + 6.0,
          "short in a hold given no boost: over %u, off at %u, %.1f A", s.n_over, c.t_off, c.i_max);
    fresh(&s, &c);
    c.r = 2.83;
    inj_command(&s, 0, 1000, 1500);
    run(&s, &c, 0, 3000, 0, 0);
    c.i_max = 0;
    c.short_after = 5000;             /* the 60 us were spent by ~4.5 ms */
    inj_command(&s, 0, 4000, 1500);
    run(&s, &c, 3000, 6000, 0, 0);
    CHECK(s.n_assist_capped >= 1 && s.n_over == 1 && c.t_off <= 5005 && c.i_max < INJ_OVER_A + 6.0,
          "short after the budget was spent: capped %u, over %u, off at %u, %.1f A",
          s.n_assist_capped, s.n_over, c.t_off, c.i_max);

    printf(fails ? "%d FAILED\n" : "inj: 20 cases pass\n", fails);
    return fails != 0;
}
