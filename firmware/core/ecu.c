/* State machine and scheduling. Module state lives here, in statics:
 * one ECU per process, re-initialised by ecu_init. */
#include <string.h>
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
#include "eol.h"
#include "service.h"
#include "isotp.h"
#include "link.h"
#include "mode.h"
#include "actuate.h"
#include "diag.h"
#include "dtc_code.h"

#define SPN_PROGRAM 628u             /* program memory */
#define FMI_CALIBRATION 13u          /* out of calibration: no end-of-line record */
#define SPN_WIF 97u                  /* water in fuel indicator (pin 21, Bosch I_S_WFLS) */
#define FMI_WIF 31u                  /* condition exists: amber, never a shutdown */
#define FMI_HIGH_MODERATE 16u        /* above normal, moderately severe: amber */
#define FMI_LOW_MODERATE_B 18u       /* below normal, moderately severe: amber */
#define SPN_EGR 2791u                /* EGR valve control */
#define FMI_CURRENT_HIGH 6u          /* current above normal: a stall */

#define WDG_TOGGLE_MS 5              /* WDI falling edge every 10 ms */
#define BAM_GAP_MS 50                /* J1939-21: 50-200 ms between TP.DT packets */

static crank_t crank;
static sens_t sens;
static sens_aux_t bts;          /* pin 79, charge-air temperature (decisions log 33) */
static mu_sup_t musup = { MU_R_NOM, 0 };   /* the metering coil's learned ohms, and how long ISNS_MU
                                            * has read impossibly (actuate.h, decisions log 34, 41) */
static gov_t gov;
static rail_t rail;
static mu_t mu;                      /* metering valve: the current loop */
static egrp_t egrp;                  /* EGR valve: the position loop */
static deb_t dg[DG_N];               /* one debounce per diagnosis (diag.h) */
/* Each sensor's FMI 3 and 4, in that order: those that stop the set are
 * reported only after sens_stop_ms more (decisions log 59, 60) */
static deb_t sens_stop[S_N][2];
static const uint16_t sens_stop_ms[S_N] = {
    [S_CLT] = SENS_STOP_MS, [S_OIL] = SENS_STOP_MS, [S_RAIL] = SENS_RAIL_STOP_MS,
};
static float egr_i_f;                /* EGR current, filtered over the PWM */
static faults_t faults;
static nvm_image img;                /* live: the tick updates it */
static nvm_image out;                /* sealed copy the host writes */
static uint32_t bg_ms;               /* ms at the last ecu_background */
static uint8_t save_req, save_now, saved_once;
static uint16_t ign_off_ms;          /* ignition low this long: a real ignition-off */
static uint32_t last_save_s;
static rec_t rec;
static uint32_t ms;
static ecu_can bam[J1939_BAM_MAX];   /* TP.DT packets still to send */
static ecu_can tx[J1939_BAM_MAX];    /* scratch for building a response */
static uint8_t pend_dm1, pend_dm2, pend_dm4, pend_hours;
enum { PG_EEC1 = 1, PG_ET1 = 2, PG_EFLP1 = 4, PG_IC1 = 8 };
static uint8_t pend_pg;              /* PG_*: due this ms, by the clock or a request */
/* acknowledgements to send (J1939-73 5.2.3, 5.7.3); a tool waits for each
 * answer before asking again, so a few are plenty */
#define ACKQ_N 4
typedef struct { uint32_t pgn; uint8_t control, to; } ack_t;
static ack_t ackq[ACKQ_N];
static uint8_t ackq_n;
/* the address claim (J1939-81; decisions log 52), once per power-up, so
 * outside reset_all: the claim is due first of all, again when asked or
 * contested; lost to a higher-priority NAME, the ECU says only "cannot
 * claim", after a delay of 0-153 ms from its NAME, until it powers off */
static uint8_t ac_due, ac_lost, ac_cannot;
/* DM1 on a change (J1939-73 5.7.1): the DTCs that last sent one, and when */
#define DM1_CHG_N 8
typedef struct { uint32_t spn, at_ms; uint8_t fmi; } dm1_chg_t;
static dm1_chg_t dm1_chg[DM1_CHG_N];
static uint8_t carried;              /* some DTC carries a mark from the last cycle (log.h) */
static uint8_t ran;                  /* the engine reached RUN this ignition cycle */
static uint8_t bam_n, bam_i;
static uint8_t bam_wait;             /* ms to the next TP.DT */
/* the service link: one UDS core behind USB framing and CAN channel 2 */
static svc_t svc;
static eol_record eol;               /* the working record */
static eol_record eol_out;           /* the sealed copy the host is writing; ecu_eol_image's */
static uint8_t eol_dirty;            /* changed since the host was last asked to save */
static uint8_t eol_ok;               /* a good record, stamped "passed", was loaded or written */
static isotp_t can2;
static link_rx_t usb_rx;
static uint8_t svc_req[ISOTP_MAX], svc_rsp[SVC_RESP_MAX];
static uint8_t stopped;              /* engine stopped, as the service link means it */
static uint16_t tooth_ms;            /* ms since the last crank tooth, saturating */
static uint32_t now_us;              /* the last tick's time */

static void event(ecu_io *io, uint8_t code, uint16_t arg)
{
    log_event(&img, img.c.ecu_s, code, arg, (uint16_t)io->rpm);
}

static int fault_active(uint32_t spn, uint8_t fmi)
{
    for (int i = 0; i < faults.n; i++)
        if (faults.f[i].spn == spn && faults.f[i].fmi == fmi)
            return 1;
    return 0;
}

/* A DTC changed state: DM1 goes out now as well as every second, but at
 * most once a second for any one DTC (J1939-73 5.7.1) -- a change inside
 * that second waits for the periodic DM1, so a flapping fault cannot
 * flood the bus. */
static void dm1_changed(uint32_t spn, uint8_t fmi)
{
    int slot = -1;
    for (int i = 0; i < DM1_CHG_N; i++) {
        int recent = dm1_chg[i].spn && (ms + ECU_MS_WRAP - dm1_chg[i].at_ms) % ECU_MS_WRAP < 1000;
        if (recent && dm1_chg[i].spn == spn && dm1_chg[i].fmi == fmi)
            return;
        if (!recent && slot < 0)
            slot = i;
    }
    if (slot >= 0)
        dm1_chg[slot] = (dm1_chg_t){ spn, ms, fmi };
    pend_dm1 = 1;
}

/* The fault's monitor has just shown it healthy: a mark it carried from
 * the last ignition cycle ends, so its next detection is a new occurrence.
 * Not "fault_drop was called": a debounce that has not decided yet, or a
 * diagnosis whose conditions are not met, also reads "no fault". */
static void seen_healthy(uint32_t spn, uint8_t fmi)
{
    if (carried && log_dtc_healthy(&img, spn, fmi))
        carried = log_dtc_carried(&img) > 0;
}

/* Every fault goes through these two: the active table (DM1) and the
 * stored history (DTC memory) never disagree. */
static void fault_raise(ecu_io *io, uint32_t spn, uint8_t fmi)
{
    if (fault_active(spn, fmi))
        return;
    log_snap s = { io->rpm, io->fuel_mg / FUEL_RATED_MG, io->fuel_mg, sens.val[S_RAIL],
                   sens.val[S_CLT], sens.val[S_OIL], io->v_bat, io->state };
    int r = log_dtc_set(&img, spn, fmi, img.c.ecu_s, &s);
    const nvm_dtc *d = log_dtc_find(&img, spn, fmi);
    faults_set(&faults, spn, fmi);
    faults_oc(&faults, spn, fmi, d ? d->oc : FAULT_OC_NA);   /* DM1 reports the stored count */
    if (carried)                        /* seen again: a mark it carried is spent */
        carried = log_dtc_carried(&img) > 0;
    dm1_changed(spn, fmi);
    if (r == 1)
        save_req = 1;
    if (r)
        event(io, EV_DTC_SET, (uint16_t)spn);
}

static void fault_drop(ecu_io *io, uint32_t spn, uint8_t fmi)
{
    if (!fault_active(spn, fmi))
        return;
    faults_clear(&faults, spn, fmi);
    dm1_changed(spn, fmi);
    if (log_dtc_inactive(&img, spn, fmi))
        event(io, EV_DTC_CLEAR, (uint16_t)spn);
}

static int queue(ecu_io *io, const ecu_can *f)
{
    if (io->can_n < ECU_CANQ) {
        io->can[io->can_n++] = *f;
        return 1;
    }
    io->can_drops++;
    return 0;
}

/* Back to OFF with every module fresh. Injection seq numbers survive so
 * the host never sees a repeated seq as "no new command". */
static void reset_all(ecu_io *io)
{
    crank_reset(&crank);
    sens_reset(&sens);
    sens_aux_reset(&bts);
    gov_reset(&gov, 0, 0);
    rail_reset(&rail);
    memset(&faults, 0, sizeof faults);
    log_dtc_cycle_end(&img, ran);       /* the latch clears; the history stays */
    carried = log_dtc_carried(&img) > 0;
    ran = 0;
    memset(dm1_chg, 0, sizeof dm1_chg);
    underg_reset();
    boostg_reset();
    boostm_reset();
    egrg_reset();
    io->egr_off = 0;
    mu_reset(&mu);
    egrp_reset(&egrp);
    spdst_reset();
    for (int i = 0; i < DG_N; i++)
        deb_reset(&dg[i]);
    for (int i = 0; i < S_N; i++)
        for (int k = 0; k < 2; k++)
            deb_reset(&sens_stop[i][k]);
    egr_i_f = 0;
    mu_sup_reset(&musup);
    io->egr_duty = 0;
    io->spd_state = SPD_OFF;
    bam_n = bam_i = 0;
    pend_dm1 = pend_dm2 = pend_dm4 = pend_hours = pend_pg = 0;
    ackq_n = 0;
    inject_cancel(io->inj);
    io->meter_duty = mu_close_duty(musup.r, io->v_bat);   /* learned ohms, else nominal */
    io->state = mode_cmd(MODE_RESET, 0, 0, 0);
    io->fault_n = io->synced = 0;
    io->rpm = io->fuel_mg = 0;
}

void ecu_init(ecu_io *io)
{
    memset(io->inj, 0, sizeof io->inj);
    io->wdg = 0;
    io->can_n = 0;
    io->can_drops = 0;
    ac_due = 1;
    ac_lost = ac_cannot = 0;
    io->nvm_save = io->nvm_slot = 0;
    ms = bg_ms = 0;
    save_req = save_now = saved_once = 0;
    svc_init(&svc, 0);
    isotp_init(&can2, ECU_CAN2_RESP);
    memset(&usb_rx, 0, sizeof usb_rx);
    eol_default(&eol);                  /* until ecu_eol_load: SPN 628 */
    eol_out = eol;
    eol_ok = eol_dirty = 0;
    sens_trim(eol.gain, eol.offset);
    stopped = 1;
    tooth_ms = ECU_STOPPED_MS;          /* no tooth yet: as long ago as counts */
    io->main_relay = io->afterrun = 0;  /* set on the first tick with the ignition on */
    relay_reset();
    wifg_reset();
    now_us = 0;
    io->usb_in_n = 0;
    io->usb_out_n = 0;
    io->can2_n = 0;
    io->eol_save = io->boot_req = io->reset_req = 0;
    io->session = SES_DEFAULT;
    ign_off_ms = 0;
    rec_reset(&rec);
    reset_all(io);
}

/* Latch SHUTDOWN. Called again while already shut down, it still records
 * the fault (an engine that overspeeds after an ignition-off stop). */
static void trip(ecu_io *io, int why)
{
    if (why == TRIP_OVERSPEED)
        fault_raise(io, SPN_SPEED, 0);
    else if (why == TRIP_SYNC)
        fault_raise(io, SPN_POS, 2);
    if (io->state != ECU_SHUTDOWN) {     /* count and log the transition, once */
        event(io, EV_SHUTDOWN, (uint16_t)why);
        if (why == TRIP_OVERSPEED)
            img.c.trips_overspeed++;
        else if (why == TRIP_SYNC)
            img.c.trips_sync++;
        if (why == TRIP_OVERSPEED || why == TRIP_SYNC)   /* not normal stops: they would */
            rec_trigger(&rec, &img, img.c.ecu_s, (uint8_t)why);  /* overwrite real trips */
        save_req = 1;
    }
    io->state = mode_cmd(MODE_TRIP, 0, 0, 0);
    inject_cancel(io->inj);
    io->meter_duty = mu_close_duty(musup.r, io->v_bat);   /* one tick; the loop follows */
    io->egr_duty = 0;
}

static void check(ecu_io *io, float rpm)
{
    int why = safety_check(rpm, crank_fault(&crank), io->ignition, io->state == ECU_RUN);
    /* pin 25: an operator stop, at once, and like the ignition it latches
     * until a real ignition cycle. Held 2.5 s it is also the DSM sheet's
     * 970/31, red + Protect (diag; decisions log 60) */
    if (why == TRIP_NONE && io->stop_sw)
        why = TRIP_STOP;
    if (why != TRIP_NONE && !((why == TRIP_IGN || why == TRIP_STOP) && io->state == ECU_SHUTDOWN))
        trip(io, why);
}

/* Pin 21: water in fuel. A warning (amber), never a stop; WIF_MS each way
 * so fuel sloshing past the probe neither sets nor clears it. */
static void water_in_fuel(ecu_io *io)
{
    uint8_t raise, drop;
    wifg_step(io->wif, &raise, &drop);
    if (raise)
        fault_raise(io, SPN_WIF, FMI_WIF);
    else if (drop)
        fault_drop(io, SPN_WIF, FMI_WIF);
}

/* BOOST-OVP: the injector boost rail. Over BOOST_OV_V for BOOST_OV_MS
 * the converter is stopped and the engine shut down -- with the boost off
 * 12V_GATE collapses and nothing can inject anyway -- and both latch to
 * the next ignition cycle. The boost is also off while shut down, so a
 * stopped engine carries no 100 V. 0 V means the board does not measure
 * the rail (production): then only the hardware zener guards it. */
static void boost_guard(ecu_io *io)
{
    uint8_t dis, now;
    boostg_step(io->v_boost_rail, io->state == ECU_SHUTDOWN, &dis, &now);
    if (now) {
        fault_raise(io, SPN_BOOST_RAIL, FMI_HIGH_SEVERE);
        trip(io, TRIP_BOOST);
    }
    io->boost_dis = dis || io->state == ECU_SHUTDOWN;
    /* the warnings: amber, never a stop */
    uint8_t hr, hd, lr, ld;
    boostm_step(io->v_boost_rail, io->state == ECU_CRANK || io->state == ECU_RUN,
                &hr, &hd, &lr, &ld);
    if (hr)
        fault_raise(io, SPN_BOOST_RAIL, FMI_HIGH_MODERATE);
    else if (hd)
        fault_drop(io, SPN_BOOST_RAIL, FMI_HIGH_MODERATE);
    if (lr)
        fault_raise(io, SPN_BOOST_RAIL, FMI_LOW_MODERATE_B);
    else if (ld)
        fault_drop(io, SPN_BOOST_RAIL, FMI_LOW_MODERATE_B);
}

/* EGR stall: a stalled valve holds the bridge at 6.4 A. The time over
 * EGR_STALL_A leaks away at the same rate below it, so a PWM sample that
 * dips does not reset it. Amber only: EGR is not needed to run. */
static void egr_guard(ecu_io *io)
{
    uint8_t off, raise;
    egrg_step(io->i_egr, &off, &raise);
    if (raise)
        fault_raise(io, SPN_EGR, FMI_CURRENT_HIGH);
    io->egr_off = off;
}

/* The main relay is the board's own supply (Bosch wiring, decisions log
 * 18): pin 71 closes it in hardware, and this holds it. With the ignition
 * off it stays closed -- the after-run -- until the engine has stopped AND
 * the fault memory is written, so a stop is never lost to the board
 * dropping its own power. AFTERRUN_MAX_MS bounds it: a save that never
 * completes must not flatten the battery through the relay coil. */
static void main_relay(ecu_io *io)
{
    uint8_t written = !save_now && !save_req && !io->nvm_save;
    uint8_t save;
    relay_step(io->ignition, stopped, written, &io->main_relay, &io->afterrun, &save);
    /* through the rate limit, not around it: the relay waits for the
     * save instead, at most SAVE_GAP_S, so a flapping ignition costs no
     * extra flash writes (test_ecu_save_rate) */
    if (save)
        save_req = 1;
}

/* Underspeed is watched once running and the setpoint's ramp from the
 * start is over: the warning (190/18, here, amber) and the stop (190/1,
 * diag, red + Protect; decisions log 60). The engine keeps governing
 * either way: the DSE stops the set on Protect. */
static uint8_t underspeed_armed(const ecu_io *io)
{
    return io->state == ECU_RUN && gov.set >= gov_setpoint(gov.fuel, io->droop_sw) - 1.0f;
}

static void underspeed(ecu_io *io, float rpm)
{
    uint8_t armed = underspeed_armed(io);
    uint8_t raise, drop;
    underg_step(rpm, armed, &raise, &drop);
    if (raise)
        fault_raise(io, SPN_SPEED, FMI_LOW_MODERATE);
    else if (drop)
        fault_drop(io, SPN_SPEED, FMI_LOW_MODERATE);
}

void ecu_crank_edge(ecu_io *io, uint32_t t_us)
{
    tooth_ms = 0;                       /* turning, whatever the state */
    if (io->state == ECU_OFF)
        return;
    if (io->state == ECU_WAIT) {
        io->state = mode_cmd(MODE_TOOTH, 0, 0, 0);
        event(io, EV_CRANK, 0);
    }
    uint8_t fault_before = crank_fault(&crank);
    crank_edge(&crank, t_us);
    /* a fault raised by this very edge (a lost or extra tooth) also skews
     * this edge's rpm: diagnose it as the sensor, not as overspeed */
    int fresh = !fault_before && crank_fault(&crank) && io->state == ECU_RUN;
    if (fresh)
        trip(io, TRIP_SYNC);
    if (crank_fault(&crank) && io->state == ECU_CRANK) {
        crank_reset(&crank);            /* not yet running: just resync */
        crank_edge(&crank, t_us);
    }
    float rpm = crank_rpm(&crank);
    io->rpm = rpm;
    io->synced = (uint8_t)crank_synced(&crank);
    if (!fresh)                         /* this edge's rpm is not to be trusted */
        check(io, rpm);

    if (io->state == ECU_CRANK &&
        (io->state = mode_cmd(MODE_RUN_OK, 0, (uint8_t)crank_phased(&crank), rpm)) == ECU_RUN) {
        gov_reset(&gov, FUEL_START_MG, rpm);
        img.c.starts++;
        event(io, EV_RUN, 0);
        save_req = 1;
    }
    if ((io->state == ECU_CRANK || io->state == ECU_RUN) && crank_phased(&crank)) {
        float fuel = io->state == ECU_RUN ? gov.fuel : FUEL_START_MG;
        inject_edge(&crank, fuel, sens.val[S_RAIL], io->inj);
    }
}

void ecu_cam_edge(ecu_io *io, uint32_t t_us)
{
    if (io->state != ECU_OFF)
        crank_cam(&crank, t_us);
}

/* Each sensor's range fault as a DTC. The coolant's, the oil's and the
 * rail's stop the set (red + Protect, fault_lamps), so as in KOEL's DSM
 * sheet they are reported only after 2 s (coolant, oil) or 0.5 s (rail)
 * out of range in all, and dropped at once when the reading is back
 * (decisions log 59, 60). */
static void mirror_sensor_faults(ecu_io *io)
{
    for (int i = 0; i < S_N; i++) {
        uint8_t rep = sens.fmi[i];          /* the FMI reported, 0 = none */
        if (sens_stop_ms[i]) {
            uint8_t hi = deb_step(&sens_stop[i][0], rep == 3, sens_stop_ms[i], 0);
            uint8_t lo = deb_step(&sens_stop[i][1], rep == 4, sens_stop_ms[i], 0);
            rep = hi ? 3 : lo ? 4 : 0;
        }
        for (uint8_t fmi = 3; fmi <= 4; fmi++)
            if (rep != fmi)
                fault_drop(io, sens_spn[i], fmi);
        if (rep)
            fault_raise(io, sens_spn[i], rep);
    }
    for (uint8_t fmi = 3; fmi <= 4; fmi++)
        if (bts.fmi != fmi)
            fault_drop(io, SENS_AUX_SPN, fmi);
    if (bts.fmi)
        fault_raise(io, SENS_AUX_SPN, bts.fmi);
}

/* The engine-side diagnoses (diag.h, decisions log 24): amber, but coolant
 * too hot (110/0) red + Protect (log 35); each debounced and healed on its
 * own times. Steps after this tick's actuator commands, so the "driven"
 * conditions see what was driven. */
static void diagnose(ecu_io *io, float rail_set)
{
    egr_i_f += DG_EGR_I_ALPHA * (io->i_egr - egr_i_f);
    diag_in_t in = {
        .running = io->state == ECU_RUN, .ign_on = io->state != ECU_OFF,
        .stopped = tooth_ms >= ECU_STOPPED_MS, .rpm = io->rpm, .v_bat = io->v_bat,
        .egr_duty = io->egr_duty, .i_egr_f = egr_i_f, .egr_pos = sens.val[S_EGR],
        .egr_pos_ok = !sens.fmi[S_EGR], .egr_off = io->egr_off,
        .mu_duty = io->meter_duty, .i_mu = io->i_mu, .i_mu_valid = io->i_mu_valid,
        .rail_set = rail_set, .rail_bar = sens.val[S_RAIL], .rail_ok = !sens.fmi[S_RAIL],
        .oil_kpa = sens.val[S_OIL], .oil_ok = !sens.fmi[S_OIL],
        .bat_high_act = dg[DG_BAT_HIGH].act, .bat_low_act = dg[DG_BAT_LOW].act,
        .clt_c = sens.val[S_CLT], .clt_ok = !sens.fmi[S_CLT], .clt_low = io->clt_low,
        .clt_warn_act = dg[DG_CLT_WARN].act, .clt_stop_act = dg[DG_CLT_STOP].act,
        .precrank = io->state == ECU_WAIT, .spd_armed = underspeed_armed(io),
        .stop_sw = io->stop_sw, .estop_act = dg[DG_ESTOP].act,
    };
    uint8_t c[DG_N];
    diag_cond(&in, c);
    for (int i = 0; i < DG_N; i++) {
        const diag_def_t *f = &diag_def[i];
        if (deb_step(&dg[i], c[i], f->deb_ms, f->heal_ms))
            fault_raise(io, f->spn, f->fmi);
        else
            fault_drop(io, f->spn, f->fmi);
    }
}

/* Send frames built by j1939_tp: a single frame at once; a BAM's TP.CM
 * now and its TP.DT packets BAM_GAP_MS apart. One BAM at a time
 * (J1939-21); returns 0 if one is already in flight. */
static int send_tp(ecu_io *io, const ecu_can *f, int n)
{
    if (n <= 0)
        return 1;
    if (n > 1 && bam_i < bam_n)
        return 0;
    int sent = queue(io, &f[0]);
    if (n > 1 && sent) {                /* no TP.CM, no TP.DT: never half a message */
        memcpy(bam, &f[1], (size_t)(n - 1) * sizeof bam[0]);
        bam_n = (uint8_t)(n - 1);
        bam_i = 0;
        bam_wait = BAM_GAP_MS;
    }
    return 1;
}

static void send_can(ecu_io *io)
{
    ecu_can f;
    if (ac_cannot && --ac_cannot == 0) {
        j1939_addr_claimed(&f, J1939_NULL_SA, j1939_name(eol.serial));
        queue(io, &f);
    }
    if (ac_lost)                        /* our address is another's: say nothing more */
        return;
    if (ac_due) {
        j1939_addr_claimed(&f, J1939_SA, j1939_name(eol.serial));
        if (queue(io, &f))
            ac_due = 0;
    }
    for (uint8_t i = 0; i < ackq_n; i++) {
        j1939_ack(&f, ackq[i].control, ackq[i].to, ackq[i].pgn);
        queue(io, &f);
    }
    ackq_n = 0;
    /* each at its own rate, and at once when a request asked for it */
    if (ms % 20 == 0)
        pend_pg |= PG_EEC1;
    if (ms % 500 == 0)
        pend_pg |= PG_EFLP1;
    if (ms % 1000 == 0) {
        pend_pg |= PG_ET1 | PG_IC1;
        pend_dm1 = 1;
    }
    if (pend_pg & PG_EEC1) {
        j1939_eec1(&f, io->rpm);
        queue(io, &f);
    }
    if (pend_pg & PG_EFLP1) {
        j1939_eflp1(&f, sens.val[S_OIL], !sens.fmi[S_OIL], io->clt_low);
        queue(io, &f);
    }
    if (pend_pg & PG_ET1) {
        j1939_et1(&f, sens.val[S_CLT], !sens.fmi[S_CLT]);
        queue(io, &f);
    }
    if (pend_pg & PG_IC1) {
        j1939_ic1(&f, bts.val, !bts.fmi);
        queue(io, &f);
    }
    pend_pg = 0;
    if (ms % 10000 == 0 || pend_hours) {   /* HOURS: on request, and every 10 s (U4) */
        j1939_hours(&f, img.c.engine_s);
        queue(io, &f);
        pend_hours = 0;
    }
    /* DM1 first: a tool polling DM2/DM4 must never starve the controller of faults */
    if (pend_dm1 && send_tp(io, tx, j1939_dm1(tx, J1939_BAM_MAX, &faults, fault_lamps(&faults))))
        pend_dm1 = 0;
    if (!pend_dm1 && pend_dm2 && send_tp(io, tx, j1939_dm2(tx, J1939_BAM_MAX, &img, fault_lamps(&faults))))
        pend_dm2 = 0;
    if (!pend_dm1 && pend_dm4 && send_tp(io, tx, j1939_dm4(tx, J1939_BAM_MAX, &img)))
        pend_dm4 = 0;
    if (bam_i < bam_n && --bam_wait == 0) {
        if (queue(io, &bam[bam_i])) {   /* a full queue retries next ms: no packet lost */
            bam_i++;
            bam_wait = BAM_GAP_MS;
        } else {
            bam_wait = 1;
        }
    }
}

static void ack(ecu_io *io, uint8_t control, uint8_t to, uint32_t pgn)
{
    if (ackq_n < ACKQ_N)
        ackq[ackq_n++] = (ack_t){ pgn, control, to };
    else
        io->can_drops++;
}

/* Clear the stored faults, J1939's DM3 or UDS 0x14: those no longer
 * active go; a fault still failing stays, as it would be found again at
 * once. Logged and saved. */
static void clear_stored(ecu_io *io, uint8_t ev)
{
    event(io, ev, (uint16_t)log_dm3_clear(&img));
    carried = log_dtc_carried(&img) > 0;
    save_req = 1;
}

/* A request (PGN 59904) to us or to all, answered at the next tick
 * (J1939-73 5.2.3): with the data; one addressed to us for a PG we do not
 * have, with a NACK; a DM3 clear asked of us, with an ACK (5.7.3). A
 * request to all is never acknowledged, either way. */
/* Lost: "cannot claim" after a delay from our NAME's low byte, 0-153 ms
 * (J1939-81's pseudo-random delay), so two losers rarely collide */
static void cannot_claim(void)
{
    if (!ac_cannot)
        ac_cannot = (uint8_t)(1 + (uint8_t)j1939_name(eol.serial) * 3 / 5);
}

/* Another device claims our address: the lower NAME wins (J1939Nm 7.5) */
static void contest(ecu_io *io, const uint8_t *d)
{
    uint64_t theirs = 0;
    for (int i = 7; i >= 0; i--)
        theirs = theirs << 8 | d[i];
    if (ac_lost)
        return;
    if (theirs < j1939_name(eol.serial)) {
        ac_lost = 1;
        event(io, EV_J1939_LOST, (uint16_t)theirs);
        cannot_claim();
    } else {
        ac_due = 1;
    }
}

void ecu_can_rx(ecu_io *io, const ecu_can *f)
{
    if ((uint8_t)(f->id >> 16) == 0xEE && f->len == 8) {   /* an address claim */
        if ((uint8_t)f->id == J1939_SA)
            contest(io, f->data);
        return;
    }
    uint32_t pgn = j1939_request_pgn(f, J1939_SA);
    uint8_t to_us = (uint8_t)(f->id >> 8) == J1939_SA, from = (uint8_t)f->id;
    if (ac_lost) {                      /* off the network: only "cannot claim", when asked */
        if (pgn == PGN_ADDR_CLAIMED)
            cannot_claim();
        return;
    }
    switch (pgn) {
    case 0: break;                      /* not a request to us */
    case PGN_ADDR_CLAIMED: ac_due = 1; break;   /* to all, however asked (J1939Nm 7.6) */
    case PGN_DM1: pend_dm1 = 1; break;
    case PGN_DM2: pend_dm2 = 1; break;
    case PGN_DM4: pend_dm4 = 1; break;
    case PGN_HOURS: pend_hours = 1; break;
    case PGN_EEC1: pend_pg |= PG_EEC1; break;
    case PGN_ET1: pend_pg |= PG_ET1; break;
    case PGN_EFLP1: pend_pg |= PG_EFLP1; break;
    case PGN_IC1: pend_pg |= PG_IC1; break;
    case PGN_DM3:
        clear_stored(io, EV_DM3_CLEAR);
        if (to_us)
            ack(io, ACK_POSITIVE, from, pgn);
        break;
    default:
        if (to_us)
            ack(io, ACK_NEGATIVE, from, pgn);
        break;
    }
}

/* ---- the service link ---- */

static void pump_can2(ecu_io *io)
{
    ecu_can f;
    while (io->can2_n < ECU_CANQ && isotp_next(&can2, &f))
        io->can2[io->can2_n++] = f;
}

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static uint16_t eol_changed(ecu_io *io, uint16_t n)
{
    eol_seal(&eol);
    eol_ok = (uint8_t)(eol_valid(&eol) && eol.passed);   /* a serial alone is not the line */
    if (eol_ok)
        fault_drop(io, SPN_PROGRAM, FMI_CALIBRATION);
    sens_trim(eol.gain, eol.offset);
    eol_dirty = 1;                      /* the next tick asks for a save, once the last is done */
    return n;
}

/* F181, the software identification, as Bosch's: ASCII in 32 bytes,
 * zero-padded. "ECU25KVA V1.00 MODEL" for the build generated from the
 * models, "... REF" for the hand-written reference. */
#ifdef ECU_MODEL
#define SW_BUILD "MODEL"
#else
#define SW_BUILD "REF"
#endif
static uint16_t sw_name(uint8_t *d)
{
    static const char head[] = "ECU25KVA V", tail[] = " " SW_BUILD;
    uint8_t major = ECU_SW_VERSION >> 8, minor = ECU_SW_VERSION & 0xFFu, n = sizeof head - 1;
    memset(d, 0, 32);
    memcpy(d, head, n);
    if (major >= 10)
        d[n++] = (uint8_t)('0' + major / 10 % 10);
    d[n++] = (uint8_t)('0' + major % 10);
    d[n++] = '.';
    d[n++] = (uint8_t)('0' + minor / 10 % 10);
    d[n++] = (uint8_t)('0' + minor % 10);
    memcpy(d + n, tail, sizeof tail - 1);
    return 32;
}

static uint16_t read_id(ecu_io *io, uint16_t id, uint8_t *r)
{
    uint8_t *d = r + 3;
    switch (id) {
    case 0xF181: return sw_name(d);
    case 0xF18C: memcpy(d, eol.serial, 16); return 16;
    case 0xF191: put16(d, eol.hw_rev); return 2;
    case 0xF18B: put16(d, eol.build_date >> 16); put16(d + 2, eol.build_date); return 4;
    case 0xF195: put16(d, ECU_SW_VERSION); return 2;
    case 0xF180: put16(d, io->boot_ver); return 2;
    case 0x0100: memcpy(d, eol.gain, 24); memcpy(d + 24, eol.offset, 24); return 48;   /* LE floats */
    case 0x0101: d[0] = eol.station; d[1] = eol.passed; d[2] = eol.locked; return 3;
    default: return 0;
    }
}

/* Writes and routines: extended session, unlocked, engine stopped. */
static uint8_t may_change(const svc_t *s)
{
    return s->session != SES_EXTENDED ? NRC_SESSION : !s->unlocked ? NRC_SECURITY
         : !s->stopped ? NRC_CONDITIONS : 0;
}

static uint16_t write_id(ecu_io *io, const uint8_t *q, uint16_t n, uint8_t *r)
{
    uint16_t id = (uint16_t)(q[1] << 8 | q[2]);
    const uint8_t *d = q + 3;
    uint16_t m = (uint16_t)(n - 3);
    if (eol.locked)
        return svc_nrc(r, 0x2E, NRC_CONDITIONS);
    switch (id) {
    case 0xF18C:
        if (m < 1 || m > 16)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        memset(eol.serial, 0, 16);
        memcpy(eol.serial, d, m);
        break;
    case 0xF191:
        if (m != 2)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        eol.hw_rev = (uint16_t)(d[0] << 8 | d[1]);
        break;
    case 0xF18B:
        if (m != 4)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        eol.build_date = (uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3];
        break;
    case 0x0100: {
        float g[EOL_N], o[EOL_N];
        if (m != 48)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        memcpy(g, d, 24);
        memcpy(o, d + 24, 24);
        if (!eol_trims_ok(g, o))
            return svc_nrc(r, 0x2E, NRC_RANGE);
        memcpy(eol.gain, g, 24);
        memcpy(eol.offset, o, 24);
        break;
    }
    case 0x0101:                        /* station, passed; the lock is a routine */
        if (m != 2)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        eol.station = d[0];
        eol.passed = d[1] != 0;
        break;
    default:
        return svc_nrc(r, 0x2E, NRC_RANGE);
    }
    r[0] = 0x6E;
    r[1] = q[1];
    r[2] = q[2];
    return eol_changed(io, 3);
}

/* A stored fault's UDS status (ISO 14229-1 D.2) from the fault memory's
 * bits: 0x01 failing now; 0x02 failed this ignition cycle; 0x04 pending,
 * failed this cycle or carried from the last; 0x08 confirmed and 0x20
 * failed since the last clear, being stored; 0x80 its lamp, which every
 * active fault lights. The "not completed" bits, 0x10 and 0x40, are not
 * kept, so they are left out of the availability mask. */
#define UDS_STATUS_KEPT 0xAFu
static uint8_t uds_status(uint8_t st)
{
    uint8_t s = 0x08 | 0x20;
    if (st & DTC_ACTIVE)
        s |= 0x01 | 0x80;
    if (st & DTC_SET_LOGGED)
        s |= 0x02;
    if (st & (DTC_SET_LOGGED | DTC_CARRIED))
        s |= 0x04;
    return s;
}

/* UDS 0x19 02: the stored faults whose status matches the mask. KOEL's
 * tester asks with mask 0xAF (refs/field-evidence-2026-12-02.md). */
static uint16_t read_dtcs(uint8_t mask, uint8_t *r)
{
    uint16_t m = 3;
    r[0] = 0x59;
    r[1] = 0x02;
    r[2] = UDS_STATUS_KEPT;
    for (int i = 0; i < NVM_DTCS; i++) {
        const nvm_dtc *d = &img.dtc[i];
        uint8_t st = uds_status(d->status);
        if (!(d->status & DTC_USED) || !(st & mask))
            continue;
        uint32_t c = dtc_code(d->spn, d->fmi);
        r[m++] = (uint8_t)(c >> 16);
        r[m++] = (uint8_t)(c >> 8);
        r[m++] = (uint8_t)c;
        r[m++] = st;
    }
    return m;
}

static uint16_t app_extra(svc_t *s, const uint8_t *q, uint16_t n, uint8_t *r)
{
    ecu_io *io = s->ctx;
    uint8_t why;
    switch (q[0]) {
    case 0x19:                          /* any session, engine running too, as Bosch's */
        if (n < 2)
            return svc_nrc(r, 0x19, NRC_LENGTH);
        if (q[1] != 0x02)
            return svc_nrc(r, 0x19, NRC_SUBFUNC);
        if (n != 3)
            return svc_nrc(r, 0x19, NRC_LENGTH);
        return read_dtcs(q[2], r);
    case 0x14:                          /* all groups only, as KOEL's tester asks */
        if (n != 4)
            return svc_nrc(r, 0x14, NRC_LENGTH);
        if (q[1] != 0xFF || q[2] != 0xFF || q[3] != 0xFF)
            return svc_nrc(r, 0x14, NRC_RANGE);
        clear_stored(io, EV_UDS_CLEAR);
        r[0] = 0x54;
        return 1;
    case 0x22: {                        /* readable in any session, engine running too */
        if (n != 3)
            return svc_nrc(r, 0x22, NRC_LENGTH);
        uint16_t m = read_id(io, (uint16_t)(q[1] << 8 | q[2]), r);
        if (!m)
            return svc_nrc(r, 0x22, NRC_RANGE);
        r[0] = 0x62;
        r[1] = q[1];
        r[2] = q[2];
        return (uint16_t)(m + 3);
    }
    case 0x2E:
        if (n < 4)
            return svc_nrc(r, 0x2E, NRC_LENGTH);
        if ((why = may_change(s)))
            return svc_nrc(r, 0x2E, why);
        return write_id(io, q, n, r);
    case 0x31: {
        if (n != 4)
            return svc_nrc(r, 0x31, NRC_LENGTH);
        if (q[1] != 0x01)
            return svc_nrc(r, 0x31, NRC_SUBFUNC);
        uint16_t id = (uint16_t)(q[2] << 8 | q[3]);
        if (id != 0xF000 && id != 0xF001)
            return svc_nrc(r, 0x31, NRC_RANGE);
        if ((why = may_change(s)))
            return svc_nrc(r, 0x31, why);
        eol.locked = id == 0xF000;
        if (id == 0xF001)
            event(io, EV_EOL_UNLOCK, 0);    /* a rework: on record */
        memcpy(r, (const uint8_t[]){ 0x71, 0x01, q[2], q[3] }, 4);
        return eol_changed(io, 4);
    }
    default:
        return svc_nrc(r, q[0], NRC_NOT_SUPPORTED);
    }
}

static uint16_t serve(ecu_io *io, const uint8_t *q, uint16_t n)
{
    svc.ctx = io;
    uint16_t m = svc_handle(&svc, q, n, svc_rsp, ms, now_us, stopped, app_extra);
    if (svc.prog_req)
        io->boot_req = 1;
    if (svc.reset_req)
        io->reset_req = 1;
    svc.prog_req = svc.reset_req = 0;
    io->session = svc.session;
    return m;
}

void ecu_can2_rx(ecu_io *io, const ecu_can *f)
{
    uint16_t n;
    if (f->id != ECU_CAN2_REQ)
        return;
    if (isotp_rx(&can2, f, svc_req, &n)) {
        uint16_t m = serve(io, svc_req, n);
        if (m)
            isotp_send(&can2, svc_rsp, m);
    }
    pump_can2(io);
}

static void usb_poll(ecu_io *io)
{
    uint16_t n;
    for (uint8_t i = 0; i < io->usb_in_n; i++) {
        if (!link_feed(&usb_rx, io->usb_in[i], svc_req, &n))
            continue;
        uint16_t m = serve(io, svc_req, n);
        if (m && io->usb_out_n + m + 5u <= ECU_USB_OUT)   /* else the tester retries */
            io->usb_out_n = (uint16_t)(io->usb_out_n + link_frame(svc_rsp, m, io->usb_out + io->usb_out_n));
    }
    io->usb_in_n = 0;
}

void ecu_eol_load(ecu_io *io, const void *a, const void *b)
{
    (void)io;
    int pick = eol_pick(a, b);
    if (pick < 0) {
        eol_default(&eol);
        eol_ok = 0;
    } else {
        memcpy(&eol, pick ? b : a, sizeof eol);
        eol_ok = eol.passed != 0;
    }
    eol_out = eol;
    sens_trim(eol.gain, eol.offset);
}

const void *ecu_eol_image(uint32_t *len)
{
    *len = sizeof eol_out;
    return &eol_out;
}

void ecu_tick_1ms(ecu_io *io, uint32_t t_us)
{
    if (++ms >= ECU_MS_WRAP)
        ms = 0;
    /* kick only while the main loop is alive: a hung loop under live
     * interrupts must stop the kicks so the supervisor resets the MCU */
    if (ms % WDG_TOGGLE_MS == 0 && (ms + ECU_MS_WRAP - bg_ms) % ECU_MS_WRAP < ECU_BG_MS)
        io->wdg ^= 1;
    if (ms % 1000 == 0 && log_second(&img, io->state == ECU_RUN, io->fuel_mg / FUEL_RATED_MG))
        save_req = 1;
    /* debounced: a bouncing contact must not flood the event log */
    if (io->ignition)
        ign_off_ms = 0;
    else if (ign_off_ms < IGN_OFF_MS && ++ign_off_ms == IGN_OFF_MS)
        event(io, EV_IGN_OFF, 0);

    /* rpm decays to 0 once edges stop, rather than holding the last value.
     * Signed: an edge interrupt may stamp a time just after this tick's. */
    float rpm = crank.have && (int32_t)(t_us - crank_last_us(&crank)) <= (int32_t)CRANK_TIMEOUT_US
                    ? crank_rpm(&crank) : 0;

    now_us = t_us;
    /* a counter, not a time difference: 2^31 us after the last tooth a
     * signed difference turns negative and a set at rest reads "turning" */
    if (tooth_ms < ECU_STOPPED_MS)
        tooth_ms++;
    stopped = (io->state == ECU_OFF || io->state == ECU_WAIT || io->state == ECU_SHUTDOWN)
              && tooth_ms >= ECU_STOPPED_MS;
    svc_tick(&svc, ms, stopped);
    main_relay(io);
    boost_guard(io);
    egr_guard(io);
    usb_poll(io);                       /* at tick priority: it shares state with the ISRs */
    if (eol_dirty && !io->eol_save) {   /* never change the copy the host is writing */
        eol_out = eol;
        eol_dirty = 0;
        io->eol_save = 1;
    }
    io->session = svc.session;
    pump_can2(io);

    if (io->state == ECU_SHUTDOWN) {
        /* the state machine times the ignition cycle that clears the latch
         * (mode.h); when it ends at OFF, everything else is reset here */
        io->state = mode_cmd(MODE_TICK, io->ignition, 0, rpm);
        if (io->state == ECU_OFF)
            reset_all(io);
    }
    if (io->state == ECU_OFF) {
        if (!io->ignition)
            return;
        io->state = mode_cmd(MODE_TICK, io->ignition, 0, rpm);
        event(io, EV_IGN_ON, 0);
    }

    if (!eol_ok)
        fault_raise(io, SPN_PROGRAM, FMI_CALIBRATION);
    crank_poll(&crank, t_us);
    const float v[S_N] = { io->v_clt, io->v_oil, io->v_rail, io->v_boost, io->v_egr };
    sens_step_1ms(&sens, v, io->v_5v);
    sens_aux_step_1ms(&bts, io->v_bts, io->v_5v);
    mirror_sensor_faults(io);
    water_in_fuel(io);

    io->rpm = rpm;
    check(io, rpm);
    underspeed(io, rpm);
    if (io->state == ECU_RUN) {         /* running: no shutdown monitor has tripped */
        ran = 1;
        seen_healthy(SPN_SPEED, 0);
        seen_healthy(SPN_POS, 2);
        seen_healthy(SPN_BOOST_RAIL, FMI_HIGH_SEVERE);
    }

    /* the speed states pick what the governor aims for (idle or rated) */
    uint8_t idle, spd;
    spdst_step(io->state == ECU_RUN, rpm, gov_setpoint(gov.fuel, io->droop_sw), SPD_IDLE_MS, &idle, &spd);
    io->spd_state = spd;
    if (io->state == ECU_RUN)
        gov_step(&gov, rpm, io->droop_sw, idle, 0.001f);
    /* metering valve, a cascade: rail pressure -> valve current -> PWM */
    float cmd;
    float rail_set = rail_set_bar(io->state == ECU_RUN ? gov.fuel : FUEL_START_MG);
    if (io->state == ECU_CRANK || io->state == ECU_RUN)
        cmd = sens.fmi[S_RAIL] ? RAIL_DUTY_LIMP
            : rail_step(&rail, rail_set, sens.val[S_RAIL], 0.001f);
    else
        cmd = METER_CLOSED;
    /* the measurement is trusted only while it reads neither open load nor
     * over current (diag.h): a sense chain that reads low would otherwise
     * wind the duty up, and the measured 2.5-5 ohm coil can then draw
     * 8.6 A cold. Feedforward alone then uses the coil's learned
     * resistance, so a reading lost on the prototype does not overdrive
     * the coil; never learned, the nominal (decisions log 25, 27, 34). */
    /* the supervision (distrust, learning, fallback): actuate.h mu_sup_step */
    uint8_t mu_meas;
    float mu_cmd = mu_sup_step(&musup, cmd, io->meter_duty, io->v_bat, io->i_mu, io->i_mu_valid,
                               dg[DG_MU_OPEN].act, dg[DG_MU_OVERCUR].act, &mu_meas);
    io->meter_duty = mu_step(&mu, mu_cmd, io->i_mu, mu_meas, io->v_bat, 0.001f);
    /* EGR valve, a cascade: target position -> position PID -> bridge */
    io->egr_duty = egrp_step(&egrp, egr_target_pct(io->state == ECU_RUN ? gov.fuel : 0), sens.val[S_EGR],
                             (uint8_t)(io->state == ECU_RUN && !io->egr_off && !sens.fmi[S_EGR]), 0.001f);
    diagnose(io, rail_set);

    send_can(io);

    if (ms % 20 == 0) {
        rec_sample x = { (uint16_t)(io->rpm + 0.5f), (uint8_t)(io->fuel_mg / 0.25f + 0.5f),
                         io->state, (uint16_t)(sens.val[S_RAIL] + 0.5f) };
        if (rec_push(&rec, &img, x))
            save_now = 1;               /* a finished trip recording saves at once */
    }

    io->fuel_mg = io->state == ECU_RUN ? gov.fuel : io->state == ECU_CRANK ? FUEL_START_MG : 0;
    io->rail_bar = sens.val[S_RAIL];
    io->clt_c = sens.val[S_CLT];
    io->bts_c = bts.val;
    io->oil_kpa = sens.val[S_OIL];
    io->fault_n = faults.n;
    io->synced = (uint8_t)crank_synced(&crank);
}

size_t ecu_io_size(void) { return sizeof(ecu_io); }
uint32_t ecu_abi_version(void) { return ECU_ABI_VERSION; }

void ecu_nvm_load(ecu_io *io, const void *slot_a, const void *slot_b, uint32_t len)
{
    int pick = nvm_pick(slot_a, slot_b, len);
    if (pick < 0) {
        nvm_fresh(&img);
        event(io, EV_NVM_RESET, 0);
    } else {
        memcpy(&img, pick ? slot_b : slot_a, sizeof img);
        log_dtc_power_up(&img);         /* after power-up nothing is active until seen again */
    }
    carried = log_dtc_carried(&img) > 0;
    if (io->reset_cause == 1) {
        /* a hang is the evidence most worth keeping: save it, but through
         * the rate limit, so a boot loop cannot wear the flash out */
        img.c.wdg_resets++;
        save_req = saved_once = 1;
        last_save_s = img.c.ecu_s;
    }
    event(io, EV_POWER_ON, io->reset_cause);
    out = img;
}

const void *ecu_nvm_live(void) { return &img; }

void ecu_background(ecu_io *io)
{
    bg_ms = ms;
    if (io->nvm_save)                   /* the host has not finished the last write */
        return;
    /* strict: whole seconds, so ">" is what guarantees at least SAVE_GAP_S */
    int due = save_now || (save_req && (!saved_once || img.c.ecu_s - last_save_s > SAVE_GAP_S));
    if (!due)
        return;
    /* ponytail: on the S32K148 this copy needs the tick masked; on the PC nothing preempts it */
    out = img;
    nvm_seal(&out);
    img.h.seq = out.h.seq;
    io->nvm_slot = (uint8_t)(out.h.seq & 1);
    io->nvm_save = 1;
    save_req = save_now = 0;
    saved_once = 1;
    last_save_s = img.c.ecu_s;
}

const void *ecu_nvm_image(uint32_t *len)
{
    *len = sizeof out;
    return &out;
}
