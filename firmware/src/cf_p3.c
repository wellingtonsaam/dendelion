/* SPDX-License-Identifier: GPL-3.0-only
 * dendelion: the P3 v2 interface's controls (GLO > Interface chooses it; CoralFlower's is the other). Included by
 * cf_ui.c after the sequencer's and the drum machine's controls; its pictures are in cf_p3v.c.
 *
 * One engine, one set of sounds, patterns and settings under both. This interface has pages of its own (p3.pg) and
 * shows them while cu.scr is SCR_HOME, so whatever CoralFlower does "on HOME" holds under it; for what it has no page
 * of its own for (the sound's editor, its envelope, SAVE, GLOBAL's pages) it opens CoralFlower's screen, and comes back.
 *
 *   PRESS a button: its page; again: the chord screen. HOLD it: its function on / off, the page stays shut.
 *   KNOB 1-4: the four cells. HOME: the chord screen, there the ORCHID MENU. OCT+ is OK / Enter, OCT- is Back, PRESETS
 *   is up / down on a list; on the chord screen OCT- and OCT+ are the octave. A loop (slot 01-10) is a pattern (A-J). */

enum { P3_CHORD, P3_SOUND, P3_PERF, P3_FX, P3_KEY, P3_SINGLE, P3_BASS, P3_LOOP, P3_BEATS, P3_DRUMS, P3_OPT, P3_VOL,
       P3_MENU, P3_HELP, P3_NPG };
static struct {
    uint8_t pg, from;            /* the page; the page HELP or a screen of CoralFlower's was opened from */
    uint8_t row[P3_NPG];         /* each list's row */
    uint8_t slot, len, nocin;    /* LOOP: the slot, the LENGTH of a new take (0: 4), no COUNT-IN */
    uint8_t fxmask;              /* the effects that were on when FX was held */
    uint8_t hold, fired;         /* a button down whose hold does something, + 1; its hold is done */
    uint32_t hold_ms;
    uint8_t kit;                 /* DRUMS: the kit, its place in the list */
    uint8_t live;                /* the keys play the LAYER's sound (a layer being taken) */
    uint16_t vol;                /* the MASTER pot's level last shown */
    uint32_t eaten;              /* keys that were drum pads when they went down */
    char a[24], b[24], c[30];    /* the value popup: its name, the value, a line under it */
} p3 __attribute__((section(".pool")));
static int8_t p3_voicing, p3_bassv;             /* SELECT's and ALGORITHM's (not kept over a power-off) */
#define P3_HOLD_MS 500u

static int p3_own(void) { return p3_on() && cu.scr == SCR_HOME; }       /* one of its own pages is shown */
static uint32_t p3_mode(void) { return cs.p3 & 3u; }                    /* CF_BM_* */
static void cf_pop(uint32_t kind, uint32_t ms);
static void cf_message(const char *s);
static void ui_open(uint32_t scr);
static void ui_snd_heard(uint32_t part);
static void cf_save_open(void);
static void cf_rec_down(void);

static void p3_go(uint32_t pg)
{
    p3.pg = (uint8_t)pg;
    if (cu.scr != SCR_HOME)
        ui_open(SCR_HOME);
    cu.pop = POP_NONE;
}
static void p3_toggle(uint32_t pg) { p3_go(p3.pg == pg && cu.scr == SCR_HOME ? P3_CHORD : pg); }
static void p3_borrow(uint32_t scr, uint32_t page)   /* a screen of CoralFlower's; Back comes back here */
{
    cu.page[scr] = (uint8_t)page;
    cu.pop = POP_NONE;
    ui_open(scr);
}
static void p3_say(const char *name, const char *val, const char *line)
{
    str_cpy(p3.a, name, sizeof p3.a);
    str_cpy(p3.b, val, sizeof p3.b);
    str_cpy(p3.c, line, sizeof p3.c);
    cf_pop(POP_P3, 1400);
}

/* the interface changes (GLO > Interface): each keeps its own KEYS; what sounds stops */
static void p3_switch(int on)
{
    uint32_t keys = cs.chord.algo, other = P3_OTHER(cs.p3);
    if (on == p3_on())
        return;
    if (sqk.on)
        sq_home_end(0);
    cf_post(CFE_PANIC, 0, 0, 0);
    cs.p3 = (uint8_t)((cs.p3 & 3u) | ((keys ^ CF_ALG_ORCHID) & 7u) << 4 | (on ? P3_FACE : 0u));
    cs.chord.algo = (uint8_t)(other < CF_NALGS ? other : CF_ALG_ORCHID);
    p3_voicing = p3_bassv = 0;
    p3.pg = on ? P3_OPT : P3_CHORD;              /* (GLO > Interface stays on the screen; Back: OPTIONS) */
    cu.sel_btn = sel_first();
    cf_send_config();
}

/* -------------------------------------------------------------- names --- */
static void p3_2d(char *b, uint32_t v) { b[0] = (char)('0' + v / 10u % 10u); b[1] = (char)('0' + v % 10u); b[2] = 0; }
static void p3_loop_name(char *b) { str_cpy(b, "LOOP ", 6); p3_2d(b + 5, p3.slot + 1u); }
static uint32_t p3_len(void) { return p3.len ? p3.len : 4u; }
static const char *const P3_PERF_NAME[] = {"Strum", "Strum 2 oct", "Strum down", "Arpeggiate", "Arpeggiate 2 oct",
                                           "Pattern", "Random", "Harp"};
static const uint8_t P3_PERF_MO[][2] = {{CF_ARP_STRUM_UP, 1}, {CF_ARP_STRUM_UP, 2}, {CF_ARP_STRUM_DOWN, 1},
                                        {CF_ARP_UP, 1}, {CF_ARP_UP, 2}, {CF_ARP_EXC, 2}, {CF_ARP_RAND, 2},
                                        {CF_ARP_STRUM_UP, 4}};
#define P3_NPERF 8
static int p3_perf(void)                         /* the mode the arpeggiator is in (CoralFlower's own: the nearest) */
{
    int i;
    for (i = 0; i < P3_NPERF; i++)
        if (P3_PERF_MO[i][0] == cs.arp.mode && P3_PERF_MO[i][1] == cs.arp.oct)
            return i;
    return CF_ARP_STRUMMING(cs.arp.mode) ? 0 : 3;
}
static void p3_perf_set(int i)
{
    cs.arp.mode = P3_PERF_MO[i][0];
    cs.arp.oct = P3_PERF_MO[i][1];
    cf_send_config();
}
static const uint8_t P3_FXE[CFX_N] = {CFX_REVERB, CFX_DELAY, CFX_CHORUS, CFX_PHASER, CFX_FILTER, CFX_DIST};
static const char *const P3_FXN[CFX_N] = {"Reverb", "Delay", "Chorus", "Phaser", "Filter", "Drive"};
static uint32_t p3_fxe(void) { return P3_FXE[p3.row[P3_FX] % CFX_N]; }
static uint32_t p3_fxv(uint32_t e) { return e == CFX_FILTER ? 1u : e == CFX_DIST ? 0u : 2u; }   /* .. its AMOUNT */
static uint32_t p3_fxw(uint32_t e) { return e == CFX_FILTER ? 2u : e == CFX_REVERB || e == CFX_DIST ? 1u : 0u; }
static const char *const P3_BMODE[CF_BM_N] = {"With chords only", "Unison", "Bass single notes", "Solo"};
static const char *const P3_BMODE_S[CF_BM_N] = {"Chords", "Unison", "Single", "Solo"};
static const char *const P3_SNG[CF_SN_N] = {"Full", "Split Octave", "Split Bass"};
static const char *const P3_SNG_S[CF_SN_N] = {"Full", "Split Oct", "Split Bas"};
static uint32_t p3_single(void) { return cs.chord.algo == CF_ALG_ORCHID ? CF_SN_MODE(cs.chord.single) : 0u; }

/* the lists under PRESETS */
enum { P3O_VOL, P3O_SOUND, P3O_BASS, P3O_FACE, P3O_MIDI, P3O_USB, P3O_CH, P3O_PLAY, P3O_DISP, P3O_RESET, P3O_N };
static const char *const P3_ONAME[P3O_N] = {"Volume", "Instrument", "Bass", "Interface", "Audio and MIDI",
                                            "USB and Bluetooth", "MIDI channels", "Playing", "Display", "Reset"};
enum { P3M_SOUND, P3M_PERF, P3M_FX, P3M_KEY, P3M_SINGLE, P3M_BASS, P3M_LOOP, P3M_BEATS, P3M_OPT, P3M_VOL, P3M_CV, P3M_BV,
       P3M_N };
static const char *const P3_MNAME[P3M_N] = {"Sound", "Perform", "FX", "Key", "Single Notes", "Bass", "Loop", "Beats",
                                            "Options", "Volume", "Chord Voicing", "Bass Voicing"};
static const char *const P3_SROW[4] = {"Synth", "Envelope", "FX", "Perform"};
static int p3_rows(void)                         /* how many rows the page's list has; 0: none */
{
    switch (p3.pg) {
    case P3_SOUND: return 4;
    case P3_PERF: return P3_NPERF;
    case P3_FX: return CFX_N;
    case P3_SINGLE: return CF_SN_N;
    case P3_BASS: return CF_BM_N;
    case P3_BEATS: return 2 + (int)DM_N;
    case P3_OPT: return P3O_N;
    case P3_MENU: return P3M_N;
    default: return 0;
    }
}

/* --------------------------------------------------------- the beat, loops --- */
static int p3_playing(void) { return cf_sn.sq_on || cf_sn.dm_on || cf_sn.running; }
static void p3_stop(void)
{
    if (cf_sn.sq_on || cf_sn.sq_rec != 0xFFu)
        cf_post(CFE_SEQ, 0, 0, 0);
    if (cf_sn.dm_on)
        cf_post(CFE_DRUM, 0, 0, 0);
    if (cf_sn.running && !cf_sn.sq_on && !cf_sn.dm_on)
        cf_post(CFE_TRANSPORT, 0, 0, 0);
}
static void p3_to(uint32_t pat)                  /* the loop PLAY plays */
{
    sqk.last = (uint8_t)pat;
    sqk.song = 0;
    dm_chosen(0);
}
static void p3_beat_go(void)                     /* the row of BEATS starts (Drum Mode opens) */
{
    uint32_t r = p3.row[P3_BEATS];
    if (!r) {
        p3_go(P3_DRUMS);
        return;
    }
    if (sqk.on)
        return;
    if (r == 1u) {
        if (cf_sn.sq_on || cf_sn.dm_on)
            p3_stop();
        dm_chosen(0);
        if (!cs.metro_level) {                   /* (asked for: heard) */
            cs.metro_level = 50;
            cf_send_metro();
        }
        cf_post(CFE_TRANSPORT, 0, 0, 1);
        return;
    }
    dmr.last = 1;
    dm_sig_for(r - 2u);
    if (cf_sn.sq_on)
        cf_post(CFE_SEQ, 0, 0, 0);
    dm_play(r - 2u);
}
static void p3_beat_row(int v)                   /* another row: the rhythm with it (one playing: at the bar line) */
{
    uint32_t r = (uint32_t)clampi(v, 0, 1 + (int)DM_N);
    p3.row[P3_BEATS] = (uint8_t)r;
    if (r >= 2u && r - 2u != dm_cur())
        dm_select((int)(r - 2u) - (int)dm_cur());
}
static void p3_play(void)
{
    if (sqk.on) {                                /* (a take under way: it is kept and plays round) */
        sq_home_end(0);
        return;
    }
    if (p3_playing()) {
        p3_stop();
        return;
    }
    if (p3.pg == P3_BEATS && p3.row[P3_BEATS]) {
        p3_beat_go();
        return;
    }
    if (p3.pg == P3_LOOP || p3.pg == P3_DRUMS) {
        if (!sq_has(p3.slot)) {
            cf_message("Empty: [REC] records");
            return;
        }
        p3_to(p3.slot);
    }
    sq_home_play();
}
static void p3_rec(void)                         /* REC tapped */
{
    uint32_t drums = p3.pg == P3_DRUMS, beat = cf_sn.dm_on && !drums;
    if (sqk.on || cf_sn.sq_rec != 0xFFu) {       /* (a take under way: it ends and plays round) */
        sq_home_rec();
        return;
    }
    if (p3.pg == P3_BEATS || beat) {             /* a loop under the beat: a slot of its own */
        if (sq_has(p3.slot)) {
            int f = sq_home_free();
            if (f < 0) {
                cf_message("All 10 loops are used");
                return;
            }
            p3.slot = (uint8_t)f;
        }
        if (p3.row[P3_BEATS] >= 2u)
            beat = 1;
    }
    if (!sq_has(p3.slot)) {
        sqw.pat1 = (uint8_t)(p3.slot + 1u);
        sqw.trk = drums ? SQ_DRUMS : SQ_CHORDS;
        sqw.lim = (uint8_t)p3_len();
        sqw.nocin = p3.nocin;
        sqw.kit1 = (uint8_t)(drums ? SQ_KIT_ORDER[p3.kit % SQ_NKIT] + 1u : 0u);
        if (beat && !cf_sn.dm_on)
            dm_sig_for(dm_cur());
        sq_home_rec_r(beat ? (cf_sn.dm_on ? cf_sn.dm_r : dm_cur()) : DM_N, 0);
        return;
    }
    {                                            /* a loop in the slot: one layer more (its DRUMS on the pads) */
        sq_pat_t *p = &sq_st.pat[p3.slot];
        squ.pat = p3.slot;
        squ.trk = drums ? SQ_DRUMS : SQ_LAYER;
        sqh.busy = 0;                            /* (a take is one undo) */
        sq_undo_poll();
        sq_touch();
        if (!drums)
            sq_take_grid(p, SQ_LAYER);
        squ.rtrk = squ.trk;
        squ.ropen = 0;
        squ.rr = sqp_rw;
        p3_to(p3.slot);
        cf_post(CFE_SEQ, 4, p3.slot, squ.trk);
    }
}
static void p3_slot(int d)
{
    if (sqk.on || cf_sn.sq_rec != 0xFFu)
        return;
    p3.slot = (uint8_t)clampi(p3.slot + d, 0, (int)SQ_NPAT - 1);
    if (!sq_has(p3.slot))
        return;
    p3_to(p3.slot);
    if (cf_sn.sq_on)                             /* (one playing: the other at its end) */
        cf_post(CFE_SEQ, 3, p3.slot, 0);
}

/* -------------------------------------------------------------- holds --- */
static void p3_key_toggle(void)
{
    char a[24], k[8];
    cs.chord.quantize = cs.chord.quantize == CF_Q_OFF ? CF_Q_BASIC : CF_Q_OFF;
    cu_spell_update();
    cf_send_config();
    kpc(k, cs.chord.tonic);
    str_cpy(a, k, sizeof a);
    str_cpy(a + str_len(a), " ", 2);
    str_cpy(a + str_len(a), CF_SCALES[cs.chord.scale].shrt, 8);
    if (cs.chord.quantize == CF_Q_OFF)
        str_cpy(a + str_len(a), " is kept", 9);
    p3_say("KEY MODE", cs.chord.quantize != CF_Q_OFF ? "ON" : "OFF", a);
}
static void p3_bass_toggle(void)
{
    cs.bass_on ^= 1u;
    cf_send_config();
    p3_say("BASS", cs.bass_on ? "ON" : "OFF", P3_BMODE[p3_mode()]);
}
static void p3_arp_toggle(void)
{
    cu.arp_on ^= 1u;
    cf_send_config();
    p3_say("PERFORM", cu.arp_on ? "ON" : "OFF", P3_PERF_NAME[p3_perf()]);
}
static void p3_fx_toggle(void)
{
    if (cs.fx.on) {
        p3.fxmask = cs.fx.on;
        cs.fx.on = 0;
    } else {
        cs.fx.on = (uint8_t)(p3.fxmask ? p3.fxmask : (1u << CFX_REVERB) | (1u << CFX_DELAY));
    }
    cf_fx_apply(&cs.fx);
    p3_say("FX", cs.fx.on ? "ON" : "OFF", "the amounts are kept");
}
static void p3_beat_toggle(void)
{
    if (p3_playing() && !sqk.on) {
        p3_stop();
        p3_say("BEATS", "OFF", "");
        return;
    }
    if (!p3.row[P3_BEATS])
        p3.row[P3_BEATS] = (uint8_t)(dm_cur() + 2u);
    p3_beat_go();
    p3_say("BEATS", "ON", p3.row[P3_BEATS] == 1u ? "Metronome" : DM_RHY[(p3.row[P3_BEATS] - 2u) % DM_N].name);
}
static void p3_press(uint32_t b, int held)       /* a button let go (its page), or held (its function) */
{
    switch (b) {
    case B_FX: if (held) p3_fx_toggle(); else p3_toggle(P3_FX); break;
    case B_SCL: if (held) p3_key_toggle(); else p3_toggle(P3_KEY); break;
    case B_ENV: if (held) p3_bass_toggle(); else p3_toggle(P3_BASS); break;
    case B_ARP: if (held) p3_arp_toggle(); else p3_toggle(P3_PERF); break;
    case B_SEQ: if (held) p3_beat_toggle(); else p3_toggle(P3_BEATS); break;
    case B_REC: if (held) sq_home_undo(); else p3_rec(); break;
    case B_PLAY:                                 /* (the tap was done as it went down; held: all stops, and out) */
        if (held) {
            if (sqk.on)
                sq_home_end(0);
            p3_stop();
            if (p3.pg == P3_LOOP || p3.pg == P3_DRUMS || p3.pg == P3_BEATS)
                p3_go(P3_CHORD);
        }
        break;
    default: break;
    }
}

/* ------------------------------------------------------------- buttons --- */
static void p3_enter(void)                       /* OCT+ : OK */
{
    uint32_t r = p3.row[p3.pg];
    switch (p3.pg) {
    case P3_SOUND:
        if (r == 0u) { cu.edit_part = CF_PART_CHORD; p3_borrow(SCR_EDIT, 0); }
        else if (r == 1u) p3_borrow(SCR_ENV, 0);
        else p3_go(r == 2u ? P3_FX : P3_PERF);
        break;
    case P3_PERF: p3_arp_toggle(); break;
    case P3_FX:
        cs.fx.on ^= (uint8_t)(1u << p3_fxe());
        cf_fx_apply(&cs.fx);
        break;
    case P3_KEY: p3_key_toggle(); break;
    case P3_BASS: p3_bass_toggle(); break;
    case P3_LOOP: p3_play(); break;
    case P3_BEATS: p3_beat_go(); break;
    case P3_HELP: p3_go(p3.from); break;
    case P3_OPT: {
        static const uint8_t PG[P3O_N] = {0, 0, 0, GLO_FACE, GLO_MIDI, GLO_OTG, GLO_CHANNELS, GLO_PLAY, GLO_DISPLAY,
                                          GLO_RESET};
        if (r == P3O_VOL) p3_go(P3_VOL);
        else if (r == P3O_SOUND) p3_go(P3_SOUND);
        else if (r == P3O_BASS) p3_go(P3_BASS);
        else if (r < P3O_N) p3_borrow(SCR_GLO, PG[r]);
        break;
    }
    case P3_MENU: {
        static const uint8_t PG[P3M_CV] = {P3_SOUND, P3_PERF, P3_FX, P3_KEY, P3_SINGLE, P3_BASS, P3_LOOP, P3_BEATS, P3_OPT,
                                           P3_VOL};
        if (r < P3M_CV) {
            p3_go(PG[r]);
            break;
        }
        if (r == P3M_CV) p3_voicing = 0;         /* (OK on a voicing: back to 0; its knob turns it) */
        else p3_bassv = 0;
        cf_send_config();
        break;
    }
    default: break;
    }
}
static int p3_button(uint32_t b)                 /* 1: done here */
{
    if (!p3_on())
        return 0;
    if (cu.scr != SCR_HOME) {                    /* a screen of CoralFlower's, opened from a page here */
        if (b == B_SAVE && (cu.scr == SCR_GLO || cu.scr == SCR_SAVE || cu.scr == SCR_EDIT || cu.scr == SCR_ENV))
            return 0;                            /* (its own there) */
        if (b == B_OCTUP && cu.scr != SCR_GLO)
            return 0;                            /* (the octave, while a sound is edited) */
        if (b == B_OCTUP)
            return 1;
        if (b == B_OCTDN || (b == B_GLO && cu.scr == SCR_GLO) || (b == B_EDIT && cu.scr != SCR_GLO)) {
            ui_open(SCR_HOME);
            return 1;
        }
        if (b == B_HOME) {
            p3_go(P3_CHORD);
            return 1;
        }
    }
    switch (b) {
    case B_FX: case B_SCL: case B_ENV: case B_ARP: case B_SEQ: case B_REC: case B_PLAY:
        p3.hold = (uint8_t)(b + 1u);
        p3.fired = 0;
        p3.hold_ms = cu.now;
        if (b == B_REC)
            cf_rec_down();
        if (b == B_PLAY)
            p3_play();
        return 1;
    case B_HOME: p3_go(p3.pg == P3_CHORD && cu.scr == SCR_HOME ? P3_MENU : P3_CHORD); return 1;
    case B_LFO: p3_toggle(P3_SINGLE); return 1;
    case B_EDIT: p3_toggle(P3_SOUND); return 1;
    case B_GLO:
        if (p3.pg == P3_HELP) {
            p3_go(p3.from);
        } else if (p3.pg == P3_LOOP || p3.pg == P3_BEATS || p3.pg == P3_DRUMS) {
            p3.from = p3.pg;
            p3_go(P3_HELP);
        } else {
            p3_toggle(P3_OPT);
        }
        return 1;
    case B_SAVE: cf_save_open(); return 1;
    case B_OCTUP:
    case B_OCTDN:
        if (p3.pg == P3_CHORD)
            return 0;                            /* (the octave) */
        if (b == B_OCTUP)
            p3_enter();
        else
            p3_go(p3.pg == P3_HELP ? p3.from : p3.pg == P3_DRUMS ? P3_BEATS : P3_CHORD);
        return 1;
    default: return 0;
    }
}

/* ------------------------------------------------------------- encoders --- */
static int p3_select(int d)                      /* SELECT: the chord's voicing */
{
    if (!p3_own())
        return 0;
    p3_voicing = (int8_t)clampi(p3_voicing + d, -6, 6);
    cf_send_config();
    cf_pop(POP_P3_VOICE, 1400);
    return 1;
}
static int p3_algo(int d)                        /* ALGORITHM: the bass's */
{
    if (p3_on() && cu.scr != SCR_HOME)           /* (a screen of CoralFlower's: the KEYS stay as they are; GLO >
                                                  * Interface turns them) */
        return 1;
    if (!p3_own())
        return 0;
    p3_bassv = (int8_t)clampi(p3_bassv + d, -8, 8);
    cf_send_config();
    cf_pop(POP_P3_BASS, 1400);
    return 1;
}
static void p3_snd(uint32_t part, int d)
{
    cf_snd_step(part, d);
    if (cs.env_link)
        cf_env_follow();
    ui_snd_heard(part);
}
static void p3_row_set(int v)                    /* a list's row; where the row is the setting, the setting */
{
    int n = p3_rows();
    if (p3.pg == P3_BEATS) {
        p3_beat_row(v);
        return;
    }
    if (!n)
        return;
    v = clampi(v, 0, n - 1);
    p3.row[p3.pg] = (uint8_t)v;
    if (p3.pg == P3_PERF)
        p3_perf_set(v);
    else if (p3.pg == P3_BASS) {
        cs.p3 = (uint8_t)((cs.p3 & ~3u) | (uint32_t)v);
        cf_send_config();
    } else if (p3.pg == P3_SINGLE) {
        cs.chord.single = CF_SN_MAKE((uint32_t)v, CF_SN_SPLIT(cs.chord.single));
        cf_send_config();
    }
}
static int p3_row(void)                          /* the row lit */
{
    return p3.pg == P3_PERF ? p3_perf() : p3.pg == P3_BASS ? (int)p3_mode() : p3.pg == P3_SINGLE ? (int)p3_single() :
           (int)p3.row[p3.pg];
}
static int p3_presets(int d)                     /* PRESETS: up and down a list; the chord's sound */
{
    if (p3_on() && cu.scr == SCR_GLO)
        return 1;
    if (!p3_own())
        return 0;
    if (p3_rows())
        p3_row_set(p3_row() + d);
    else if (p3.pg == P3_LOOP)
        p3_slot(d);
    else if (p3.pg == P3_KEY) {
        cs.chord.scale = (uint8_t)clampi(cs.chord.scale + d, 0, CF_NSCALES - 1);
        cf_send_config();
    } else if (p3.pg == P3_DRUMS)
        p3.kit = (uint8_t)clampi(p3.kit + d, 0, (int)SQ_NKIT - 1);
    else if (p3.pg == P3_CHORD) {
        p3_snd(CF_PART_CHORD, d);
        cf_pop(POP_SOUND_CHORD, 1400);
    }
    return 1;
}

/* ---------------------------------------------------------------- knobs --- */
static void p3_pct(cf_knob_t *o, uint32_t v)
{
    kint(o->val, (int)(v * 100u / 127u), "%");
    o->bar = (int16_t)(v * 255u / 127u);
}
static void p3_loop_cells(int k, cf_knob_t *o)
{
    const sq_pat_t *p = &sq_st.pat[p3.slot % SQ_NPAT];
    int has = sq_has(p3.slot) || sqk.on;
    if (k == 0) {
        uint32_t n = sqk.on ? sqk.lim : has ? sq_len(p) : p3_len();
        kfmt(o->name, 12, "LENGTH");
        kint(o->val, (int)n, n == 1u ? " bar" : " bars");
        o->dis = (uint8_t)has;                   /* (a loop's length is its take's) */
    } else if (k == 1) {
        kfmt(o->name, 12, "SLOT");
        p3_2d(o->val, p3.slot + 1u);
    } else if (k == 2) {
        kfmt(o->name, 12, "BPM");
        kint(o->val, cs.bpm, 0);
        o->dis = cf_sn.ext_clock;
    } else {
        kfmt(o->name, 12, "COUNT-IN");
        kfmt(o->val, 14, p3.nocin ? "Off" : "1 bar");
    }
}
static int p3_knob_info(int k, cf_knob_t *o)
{
    char t[8];
    uint32_t e;
    if (!p3_own())
        return 0;
    switch (p3.pg) {
    case P3_CHORD:
    case P3_MENU:
        if (k == 0) {
            kfmt(o->name, 12, "BASS");
            kfmt(o->val, 14, cs.bass_on ? cf_snd[CF_PART_BASS].name : "Off");
        } else if (k == 1) {
            kfmt(o->name, 12, "LOOP");
            p3_2d(o->val, p3.slot + 1u);
        } else if (k == 2) {
            kfmt(o->name, 12, "BPM");
            kint(o->val, cs.bpm, 0);
            o->dis = cf_sn.ext_clock;
        } else {
            kfmt(o->name, 12, "OPTIONS");
            kfmt(o->val, 14, "OPEN");
        }
        break;
    case P3_SOUND:
        if (k == 0) {
            kfmt(o->name, 12, "SOUND");
            kint(o->val, (int)cf_snd_pos(CF_PART_CHORD) + 1, 0);
        } else if (k == 1) {
            kfmt(o->name, 12, "CATEGORY");
            kfmt(o->val, 14, cf_engine_name(cf_snd[CF_PART_CHORD].engine));
        } else {
            kfmt(o->name, 12, k == 2 ? "FX" : "PERFORM");
            kfmt(o->val, 14, (k == 2 ? cs.fx.on : cu.arp_on) ? "On" : "Off");
        }
        break;
    case P3_PERF:
        if (k == 0) {
            kfmt(o->name, 12, "MODE");
            kint(o->val, p3_perf() + 1, 0);
        } else if (k == 1) {
            kfmt(o->name, 12, "SPEED");
            if (CF_ARP_STRUMMING(cs.arp.mode))
                kint(o->val, cs.arp.strum_ms, " ms");
            else
                kfmt(o->val, 14, CF_ARP_RATE[cs.arp.rate % CF_ARP_NRATES]);
        } else if (k == 2) {
            kfmt(o->name, 12, "ON/OFF");
            kfmt(o->val, 14, cu.arp_on ? "On" : "Off");
        } else {
            kfmt(o->name, 12, "LATCH");
            kfmt(o->val, 14, cs.arp.latch ? "On" : "Off");
        }
        break;
    case P3_FX:
        e = p3_fxe();
        if (k == 0) {
            kfmt(o->name, 12, "EFFECT");
            kfmt(o->val, 14, P3_FXN[p3.row[P3_FX] % CFX_N]);
        } else if (k == 1) {
            kfmt(o->name, 12, e == CFX_FILTER ? "CUTOFF" : "AMOUNT");
            kint(o->val, cs.fx.v[e][p3_fxv(e)], "%");
            o->bar = (int16_t)(cs.fx.v[e][p3_fxv(e)] * 255 / 100);
        } else if (k == 2) {
            kfmt(o->name, 12, "ON/OFF");
            kfmt(o->val, 14, cfx_is_on(e) ? "On" : "Off");
        } else {
            kfmt(o->name, 12, CFX_KNOB[e][p3_fxw(e)]);
            kint(o->val, cs.fx.v[e][p3_fxw(e)], "%");
            o->bar = (int16_t)(cs.fx.v[e][p3_fxw(e)] * 255 / 100);
        }
        break;
    case P3_KEY:
        if (k == 0) {
            kfmt(o->name, 12, "TONIC");
            kpc(o->val, cs.chord.tonic);
        } else if (k == 1) {
            kfmt(o->name, 12, "SCALE");
            kfmt(o->val, 14, CF_SCALES[cs.chord.scale].shrt);
        } else if (k == 2) {
            kfmt(o->name, 12, "TRANSP.");
            if (cs.transpose > 0)
                o->val[0] = '+';
            kint(o->val + (cs.transpose > 0), cs.transpose, 0);
        } else {
            kfmt(o->name, 12, "SINGLE");
            kfmt(o->val, 14, P3_SNG_S[p3_single()]);
            o->dis = cs.chord.algo != CF_ALG_ORCHID;
        }
        break;
    case P3_SINGLE:
        if (k == 0) {
            kfmt(o->name, 12, "MODE");
            kfmt(o->val, 14, P3_SNG_S[p3_single()]);
        } else if (k == 1) {
            int n = 53 + (int)CF_SN_SPLIT(cs.chord.single);
            kfmt(o->name, 12, "SPLIT AT");
            cf_pc_name(n % 12, &cu_spell, t);
            kint(t + str_len(t), n / 12 - 1, 0);
            fb_signs(t, o->val, 14);
            o->dis = p3_single() == CF_SN_FULL;
        }
        if (cs.chord.algo != CF_ALG_ORCHID)
            o->dis = 1;
        break;
    case P3_BASS:
        if (k == 0) {
            kfmt(o->name, 12, "SOUND");
            kfmt(o->val, 14, cf_snd[CF_PART_BASS].name);
        } else if (k == 1) {
            kfmt(o->name, 12, "PLAYS");
            kfmt(o->val, 14, P3_BMODE_S[p3_mode()]);
        } else if (k == 2) {
            kfmt(o->name, 12, "LEVEL");
            p3_pct(o, cs.bass_level);
        } else {
            kfmt(o->name, 12, "ON/OFF");
            kfmt(o->val, 14, cs.bass_on ? "On" : "Off");
        }
        break;
    case P3_LOOP: p3_loop_cells(k, o); break;
    case P3_DRUMS:
        if (k == 0) {
            kfmt(o->name, 12, "KIT");
            kfmt(o->val, 14, SQ_KITS[SQ_KIT_ORDER[p3.kit % SQ_NKIT]].name);
        } else {
            p3_loop_cells(k, o);
        }
        break;
    case P3_BEATS:
        if (k == 0) {
            uint32_t r = p3.row[P3_BEATS];
            kfmt(o->name, 12, "BEAT");
            if (r < 2u)
                kfmt(o->val, 14, r ? "Click" : "Drums");
            else
                kint(o->val, (int)r - 1, 0);
        } else if (k == 1) {
            kfmt(o->name, 12, "LEVEL");
            p3_pct(o, cs.level_drums);
        } else if (k == 2) {
            kfmt(o->name, 12, "BPM");
            kint(o->val, cs.bpm, 0);
            o->dis = cf_sn.ext_clock;
        } else {
            kfmt(o->name, 12, "CLICK");
            kint(o->val, cs.metro_level, "%");
            o->bar = (int16_t)(cs.metro_level * 255 / 100);
        }
        break;
    case P3_VOL: {
        static const char *const N[4] = {"TREBLE", "BASS", "BEATS", "LAYER"};
        kfmt(o->name, 12, N[k]);
        p3_pct(o, k == 0 ? cs.level_chord : k == 1 ? cs.bass_level : k == 2 ? cs.level_drums : cs.level_layer);
        break;
    }
    case P3_OPT:
        if (k == 0) {
            kfmt(o->name, 12, "COLOR");
            kfmt(o->val, 14, CF_THEMES[cs.accent % CF_NTHEMES].name);
        } else if (k == 1) {
            kfmt(o->name, 12, "OCTAVE");
            kint(o->val, cs.chord.octave, 0);
        } else if (k == 2) {
            kfmt(o->name, 12, "VELOCITY");
            p3_pct(o, cs.vel);
        }
        break;
    default: break;
    }
    return 1;
}
static void p3_bpm(int d)
{
    if (!cf_sn.ext_clock)
        cs.bpm = (uint16_t)clampi(cs.bpm + d, 30, 300);
    cf_send_metro();
    cf_send_config();
}
static void p3_loop_turn(int k, int d)
{
    if (k == 0 && !sq_has(p3.slot) && !sqk.on) {   /* 1, 2, 4, 8 bars */
        uint32_t n = p3_len();
        p3.len = (uint8_t)(d > 0 ? (n < 8u ? n * 2u : 8u) : (n > 1u ? n / 2u : 1u));
    } else if (k == 1) {
        p3_slot(d);
    } else if (k == 2) {
        p3_bpm(d);
    } else if (k == 3) {
        p3.nocin = (uint8_t)(d < 0);
    }
}
static int p3_knob_turn(int k, int d)
{
    uint32_t e;
    if (!p3_own())
        return 0;
    cu.knob_ms[k] = cu.now ? cu.now : 1u;
    cu.knob_last = (uint8_t)k;
    switch (p3.pg) {
    case P3_CHORD:
    case P3_MENU:
        if (k == 0) {
            p3_snd(CF_PART_BASS, d);
            cf_pop(POP_SOUND_BASS, 1400);
        } else if (k == 1) {
            p3_go(P3_LOOP);
        } else if (k == 2) {
            p3_bpm(d);
        } else {
            p3_go(P3_OPT);
        }
        break;
    case P3_SOUND:
        if (k == 0) {
            p3_snd(CF_PART_CHORD, d);
        } else if (k == 1) {                     /* the first sound of the next kind of sound (its engine) */
            int n = (int)cf_snd_count(CF_PART_CHORD), at = (int)cf_snd_pos(CF_PART_CHORD), i, s = d > 0 ? 1 : -1;
            uint32_t e0, e1, pos;
            cf_snd_at(CF_PART_CHORD, (uint32_t)at, &e0, &pos);
            for (i = 1; i < n; i++) {
                cf_snd_at(CF_PART_CHORD, (uint32_t)wrapi(at + s * i, n), &e1, &pos);
                if (e1 != e0)
                    break;
            }
            if (i < n)
                p3_snd(CF_PART_CHORD, s * i);
        } else if (k == 2) {
            if ((d > 0) != (cs.fx.on != 0))
                p3_fx_toggle();
        } else {
            cu.arp_on = (uint8_t)(d > 0);
            cf_send_config();
        }
        break;
    case P3_PERF:
        if (k == 0)
            p3_row_set(p3_perf() + d);
        else if (k == 1) {
            if (CF_ARP_STRUMMING(cs.arp.mode))
                cs.arp.strum_ms = (uint8_t)clampi(cs.arp.strum_ms + d * (cs.arp.strum_ms < 40 ? 1 : 5), 5, 250);
            else
                cs.arp.rate = (uint8_t)clampi(cs.arp.rate + d, 0, (int)CF_ARP_NRATES - 1);
        } else if (k == 2)
            cu.arp_on = (uint8_t)(d > 0);
        else
            cs.arp.latch = (uint8_t)(d > 0);
        cf_send_config();
        break;
    case P3_FX:
        e = p3_fxe();
        if (k == 0) {
            p3_row_set(p3.row[P3_FX] + d);
        } else if (k == 2) {
            cs.fx.on = (uint8_t)(d > 0 ? cs.fx.on | 1u << e : cs.fx.on & ~(1u << e));
        } else {
            uint8_t *v = &cs.fx.v[e][k == 1 ? p3_fxv(e) : p3_fxw(e)];
            *v = (uint8_t)clampi(*v + d * 2, 0, e == CFX_FILTER && k == 1 ? 99 : 100);
        }
        cf_fx_apply(&cs.fx);
        break;
    case P3_KEY:
        if (k == 0)
            cs.chord.tonic = (uint8_t)wrapi(cs.chord.tonic + d, 12);
        else if (k == 1)
            cs.chord.scale = (uint8_t)clampi(cs.chord.scale + d, 0, CF_NSCALES - 1);
        else if (k == 2)
            cs.transpose = (int8_t)clampi(cs.transpose + d, -24, 24);
        else
            cs.chord.single = CF_SN_MAKE((uint32_t)clampi((int)CF_SN_MODE(cs.chord.single) + d, 0, CF_SN_N - 1),
                                         CF_SN_SPLIT(cs.chord.single));
        cf_send_config();
        break;
    case P3_SINGLE:
        if (k == 0)
            p3_row_set((int)p3_single() + d);
        else if (k == 1) {
            cs.chord.single = CF_SN_MAKE(CF_SN_MODE(cs.chord.single),
                                         (uint32_t)clampi((int)CF_SN_SPLIT(cs.chord.single) + d, 8, CF_NKEYS - 1));
            cf_send_config();
        }
        break;
    case P3_BASS:
        if (k == 0)
            p3_snd(CF_PART_BASS, d);
        else if (k == 1)
            p3_row_set((int)p3_mode() + d);
        else if (k == 2)
            sq_level_set(SQ_BASS, cs.bass_level + d * 2);
        else {
            cs.bass_on = (uint8_t)(d > 0);
            cf_send_config();
        }
        break;
    case P3_LOOP: p3_loop_turn(k, d); break;
    case P3_DRUMS:
        if (k == 0)
            p3.kit = (uint8_t)clampi(p3.kit + d, 0, (int)SQ_NKIT - 1);
        else
            p3_loop_turn(k, d);
        break;
    case P3_BEATS:
        if (k == 0)
            p3_beat_row((int)p3.row[P3_BEATS] + d);
        else if (k == 1)
            sq_level_set(SQ_DRUMS, cs.level_drums + d * 2);
        else if (k == 2)
            p3_bpm(d);
        else {
            cs.metro_level = (uint8_t)clampi(cs.metro_level + d * 5, 0, 100);
            cf_send_metro();
        }
        break;
    case P3_VOL: {
        static const uint8_t T[4] = {SQ_CHORDS, SQ_BASS, SQ_DRUMS, SQ_LAYER};
        sq_level_set(T[k], (int)sq_level(T[k]) + d * 2);
        break;
    }
    case P3_OPT:
        if (k == 0) {
            cs.accent = (uint8_t)wrapi(cs.accent + d, CF_NTHEMES);
            cf_palette_build();
        } else if (k == 1) {
            cs.chord.octave = (int8_t)clampi(cs.chord.octave + d, -3, 3);
        } else if (k == 2) {
            cs.vel = (uint8_t)clampi(cs.vel + d * 4, 1, 127);
        }
        cf_send_config();
        break;
    default: break;
    }
    return 1;
}

/* ---------------------------------------------------------- keys, polls --- */
/* DRUMS: the chord block is the pads, LT MT HT (MIN and MAJ: RIM) over KCK SNR CH OH; the other keys play the sound */
static int p3_key(int key, int down)             /* 1: the key was a pad */
{
    static const uint8_t LANE[CF_SIDE_NBTN] = {5, 6, 7, 0, 1, 3, 4};
    uint32_t bit = 1u << (key % 27), kit, l;
    int idx;
    if (!down) {
        int was = (p3.eaten & bit) != 0;
        p3.eaten &= ~bit;
        return was;
    }
    if (!p3_own() || p3.pg != P3_DRUMS || cf_key_role(CF_ALG_ORCHID, key, &idx) != CF_ROLE_BUTTON)
        return 0;
    l = LANE[idx];
    if ((key == 3 && (cu.keys >> 5) & 1u) || (key == 5 && (cu.keys >> 3) & 1u))
        l = 8;
    kit = SQ_KIT_ORDER[p3.kit % SQ_NKIT];
    p3.eaten |= bit;
    cf_post(CFE_SEQ, 2, (uint8_t)l, (int32_t)(kit | 100u << 8));
    return 1;
}
/* every frame, under either interface */
static void p3_poll(void)
{
    uint32_t live = cf_sn.sq_rec == SQ_LAYER;
    if (!p3_on()) {
        p3.hold = 0;
        return;
    }
    if (p3.hold) {
        uint32_t b = p3.hold - 1u;
        int held = (fm1_in.buttons >> panel.btn[b]) & 1u;
        if (held && !p3.fired && cu.now - p3.hold_ms >= (b == B_REC ? 1000u : P3_HOLD_MS)) {
            p3.fired = 1;
            p3_press(b, 1);
        } else if (!held) {
            p3.hold = 0;
            if (!p3.fired)
                p3_press(b, 0);
        }
    }
    if (live != p3.live) {                       /* (a layer's take begins or ends: what the keys play) */
        p3.live = (uint8_t)live;
        cf_send_config();
    }
    if (sqk.on)
        p3.slot = sqk.pat;
    if (cf_sn.dm_on && cf_sn.dm_r + 2u != p3.row[P3_BEATS] && cu.knob_ms[0] + 900u < cu.now && p3.pg != P3_BEATS)
        p3.row[P3_BEATS] = (uint8_t)(cf_sn.dm_r + 2u);
    {                                            /* the MASTER pot moved */
        int v = song.master_q12, was = p3.vol;
        if (!was || (v > was ? v - was : was - v) > 60) {
            p3.vol = (uint16_t)(v ? v : 1);
            if (was && cu.now > 3000u && cu.scr == SCR_HOME && p3.pg != P3_VOL && !sqk.on) {
                char n[8];
                kint(n, v * 100 / 4096 > 100 ? 100 : v * 100 / 4096, 0);
                p3_say("MAIN VOLUME", n, "");
            }
        }
    }
}
/* the buttons' lights under this interface: the open page lit, what is on mid */
static void cf_led(uint8_t *m, uint32_t id, int on);
static int p3_leds(uint8_t *lit, uint8_t *mid, uint8_t *dim, uint8_t *faint)
{
    static const uint8_t BT[] = {B_HOME, B_FX, B_SCL, B_ENV, B_LFO, B_EDIT, B_GLO, B_SAVE, B_ARP, B_SEQ};
    static const uint8_t PB[P3_NPG] = {B_HOME, B_EDIT, B_ARP, B_FX, B_SCL, B_LFO, B_ENV, NB, B_SEQ, B_SEQ, B_GLO, B_GLO,
                                       B_HOME, B_GLO};
    uint32_t i, blink = (cu.now / 250u) & 1u, open;
    int take = cf_sn.sq_rec != 0xFFu || sqk.on;
    if (!p3_on())
        return 0;
    open = cu.scr == SCR_HOME ? PB[p3.pg % P3_NPG] : cu.scr == SCR_SAVE ? B_SAVE : cu.scr == SCR_GLO ? B_GLO : B_EDIT;
    for (i = 0; i < sizeof BT; i++) {
        uint32_t b = BT[i];
        int on = b == B_FX ? cs.fx.on != 0 : b == B_SCL ? cs.chord.quantize != CF_Q_OFF : b == B_ENV ? cs.bass_on != 0 :
                 b == B_LFO ? p3_single() != 0u : b == B_ARP ? cu.arp_on != 0 : b == B_SEQ ? cf_sn.dm_on != 0 : 0;
        cf_led(b == open ? lit : on ? mid : dim, panel.btn[b], 1);
    }
    cf_led(take ? (cf_sn.sq_cin || (sqk.on && !sqk.seen) ? (blink ? lit : faint) : lit) : dim, panel.btn[B_REC], 1);
    if (cf_sn.running)
        cf_led((int32_t)(cf_sn.now_ms - cf_sn.beat_ms) < 120 ? lit : mid, panel.btn[B_PLAY], 1);
    else
        cf_led((sqk.last < SQ_NPAT && sq_has(sqk.last)) || dmr.last ? mid : dim, panel.btn[B_PLAY], 1);
    return 1;
}
