/* SPDX-License-Identifier: GPL-3.0-only */
/* dendelion: the two interfaces (GLO > Interface), through the browser emulator's buttons, knobs and keys: the choice
 * and its saving, each one's own KEYS, the P3 pages, the bass modes, a loop and its layer. One flash for both boots:
 *   cf_p3_test            the first boot; then the settings read back as after a power-off
 * See .github/workflows/check.yml for the build. */
#include "../tools/emu/web/emu_web.c"

static unsigned checks, failed;
static uint32_t buttons;
#define CHECK(c, m) do { checks++; if (!(c)) { failed++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, m); } } while (0)

static void press(unsigned b, unsigned ms)
{
    buttons |= 1u << b; web_buttons(buttons); web_step(ms);
    buttons &= ~(1u << b); web_buttons(buttons); web_step(60);
}
static void tap(unsigned b) { press(b, 60); }
static void turn(unsigned e, int d)
{
    int s = d > 0 ? 1 : -1;
    for (; d; d -= s) { web_enc(e, s); web_step(30); }
}
static uint32_t keys_;
static void key(unsigned k, int down)
{
    keys_ = down ? keys_ | 1u << k : keys_ & ~(1u << k);
    web_keys(keys_); web_step(60);
}
enum { K_DIM = 1, K_MIN = 3, K_MAJ = 5, K_6 = 0, K_m7 = 2, K_M7 = 4, K_9 = 6, K_C = 7, K_D = 9 };

static void coral_pages(void)                    /* every button under CoralFlower's interface still opens its screen */
{
    static const uint8_t B[] = {EMU_B_FX, EMU_B_ENV, EMU_B_LFO, EMU_B_EDIT, EMU_B_GLO, EMU_B_ARP};
    static const uint8_t S[] = {SCR_FX, SCR_ENV, SCR_BASS, SCR_EDIT, SCR_GLO, SCR_ARP};
    for (unsigned i = 0; i < sizeof B; i++) {
        tap(B[i]); CHECK(cu.scr == S[i], "CoralFlower: a button opens its own screen");
        tap(EMU_B_HOME); CHECK(cu.scr == SCR_HOME, "CoralFlower: HOME");
    }
}

/* ARP under CoralFlower's interface: a tap its screen, a hold on / off wherever it is done */
static void coral_arp_hold(void)
{
    CHECK(cu.scr == SCR_HOME && !cu.arp_on, "HOME, the arpeggiator off");
    press(EMU_B_ARP, 700); CHECK(cu.arp_on && cfp_cfg.arp_on && cu.scr == SCR_HOME, "ARP held: on, HOME stays");
    press(EMU_B_ARP, 2000); CHECK(!cu.arp_on && !cfp_cfg.arp_on && cu.scr == SCR_HOME, "held again, long: off, once");
    tap(EMU_B_ARP); CHECK(cu.scr == SCR_ARP && !cu.arp_on, "a tap: its screen, nothing switched");
    press(EMU_B_ARP, 700); CHECK(cu.arp_on && cu.scr == SCR_ARP, "held on its screen: on, the screen stays");
    turn(EMU_E_K1, -1); CHECK(!cu.arp_on, "KNOB 1 still switches it");
    tap(EMU_B_ARP); CHECK(cu.scr == SCR_HOME, "a tap there: HOME");
    tap(EMU_B_FX); press(EMU_B_ARP, 700); CHECK(cu.arp_on && cu.scr == SCR_FX, "held on another screen: on there");
    press(EMU_B_ARP, 700); CHECK(!cu.arp_on, "and off");
    tap(EMU_B_HOME);
    buttons |= 1u << EMU_B_ARP; web_buttons(buttons); web_step(60);
    tap(EMU_B_FX); web_step(700); CHECK(cu.scr == SCR_FX && !cu.arp_on, "another screen opened meanwhile: called off");
    buttons = 0; web_buttons(0); web_step(60); CHECK(cu.scr == SCR_FX, "and its release opens nothing");
    tap(EMU_B_HOME);
}

/* the GLIDE stays over PRESETS, under either interface, and over a power-off */
static void glide_stays(const char *who)
{
    track_t *t = &trk[CF_PART_CHORD];
    int g, pos = (int)cf_snd[CF_PART_CHORD].pos, e = cf_snd[CF_PART_CHORD].engine;
    CHECK(cu.scr == SCR_HOME, who);
    t->p[P_GLIDE] = 46; cf_edited(CF_PART_CHORD); g = 46;
    for (unsigned i = 0; i < cf_snd_count(CF_PART_CHORD); i++) {   /* every sound of the row, FM and VA */
        turn(EMU_E_PRESETS, 1);
        CHECK(t->p[P_GLIDE] == g && cfp_glide_g() == (uint32_t)g, "PRESETS: the GLIDE stays");
        CHECK(trk[CF_PART_BASS].p[P_GLIDE] == 0, "the bass's sound has none of its own");
    }
    CHECK((int)cf_snd[CF_PART_CHORD].pos == pos && cf_snd[CF_PART_CHORD].engine == e, "once round the row");
    turn(EMU_E_PRESETS, 1);
    web_step(6000);                              /* (kept in flash as the sound's edit) */
    cf_snd_load_index(CF_PART_CHORD, cs.snd[0]); /* as at power-on */
    cfk_load(); cfk_take(CF_PART_CHORD, 0);
    CHECK(t->p[P_GLIDE] == g, "and is there after a power-off");
    t->p[P_GLIDE] = 0; cf_edited(CF_PART_CHORD);
    turn(EMU_E_PRESETS, 1);
    CHECK(t->p[P_GLIDE] == 0, "GLIDE off stays off");
}

/* a stage turned on ENV stays over PRESETS, the others are each sound's own; over a power-off too; GLO lets go */
static int near_(uint32_t a, uint32_t b, uint32_t pct) { uint32_t d = a > b ? a - b : b - a; return d <= 20u || d * 100u <= b * pct; }
static void tap_env_release(void) { cf_env_set_val(0, 3, 9000u); cf_edited(0); ui_env_touch(0, 3); }
static void envelope_stays(void)
{
    static uint32_t own[256][4];
    unsigned n = cf_snd_count(CF_PART_CHORD), i, k, off = 0;
    uint32_t want, sus;
    int lv = trk[0].p[P_LEVEL], rv = trk[0].p[P_REV]; cf_fx_t fx = cs.fx; cf_arp_t arp = cs.arp;
    CHECK(n <= 256u && !ENV_HELD_ANY, "nothing held on a new unit");
    for (i = 0; i < n; i++) {
        turn(EMU_E_PRESETS, 1);
        for (k = 0; k < 4; k++) own[i][k] = cf_env_val(0, (int)k);
    }
    tap(EMU_B_ENV); turn(EMU_E_K4, 12); turn(EMU_E_K4, -3); tap(EMU_B_HOME);
    want = cf_env_val(0, 3);
    CHECK(cs.env_held == 0x80u && cu_eh[0].v[3] == want, "ENV: RELEASE turned is held, alone");
    for (i = 0; i < n; i++) {
        turn(EMU_E_PRESETS, 1);
        if (!near_(cf_env_val(0, 3), want, 25u)) { off++; fprintf(stderr, "  %s: release %u, held %u\n", cf_snd[0].name, (unsigned)cf_env_val(0, 3), (unsigned)want); }
        for (k = 0; k < 3; k++) CHECK(cf_env_val(0, (int)k) == own[i][k], "the stages not turned: the sound's own");
        CHECK(near_(cf_env_val(1, 3), want, 25u), "linked: the bass's release follows");
        CHECK(trk[0].p[P_LEVEL] == lv && trk[0].p[P_REV] == rv && !memcmp(&cs.fx, &fx, sizeof fx) && !memcmp(&cs.arp, &arp, sizeof arp),
              "level, sends, effects, arpeggio: not the sounds'");
    }
    CHECK(!off, "PRESETS: the held RELEASE stays on every sound");
    CHECK(cu_eh[0].v[3] == want, "no drift round the row");
    tap(EMU_B_ENV); turn(EMU_E_K3, -4); tap(EMU_B_HOME);
    sus = cf_env_val(0, 2);
    CHECK(cs.env_held == 0xC0u, "SUSTAIN too");
    web_step(6000);
    memset(cu_eh, 0, sizeof cu_eh); CHECK(cf_settings_load(), "the settings read back");
    cf_snd_load_index(CF_PART_CHORD, cs.snd[0]); cfk_load(); cfk_take(CF_PART_CHORD, 0);   /* as at power-on */
    CHECK(cs.env_held == 0xC0u && env_linked(), "held over a power-off");
    for (i = 0; i < 12u; i++) {
        turn(EMU_E_PRESETS, 1);
        CHECK(near_(cf_env_val(0, 3), want, 25u) && near_(cf_env_val(0, 2), sus, 6u), ".. and still on the next sounds");
    }
    tap(EMU_B_GLO); turn(EMU_E_K3, -1); CHECK(!ENV_HELD_ANY && env_linked(), "GLO > Interface > ENVELOPE: Sound");
    tap(EMU_B_HOME);
    for (i = 0; i < n; i++) {
        turn(EMU_E_PRESETS, 1);
        for (k = 0; k < 4; k++) if (cf_env_val(0, (int)k) != own[(i + 12u) % n][k]) off++;
    }
    CHECK(!off, "let go: each sound's own again");
    cs.env_held = 2; cs.env_link = 1; cfs_sanitize(&cs); CHECK(!ENV_HELD_ANY, "CoralFlower's backdrop holds nothing");
    /* a pattern's own sound turned on the sequencer's pages: held there too */
    {
        uint8_t last = sqk.last;
        sqk.last = 0;
        CHECK(sq_cur_pat() == 0u, "pattern A: its sounds are heard");
        tap_env_release();
        want = cf_env_val(0, 3);
        for (i = 0; i < 6u; i++) {
            sq_snd_turn(0, 0, 1); sq_snd_poll();
            CHECK(cfk_own[0] == (cfps.r[0][0].own ? 1u : 0u), "the pattern's own sound");
            if (cfps.r[0][0].own) CHECK(near_(cf_env_val(0, 3), want, 25u), "a pattern's sound turned: the held RELEASE stays");
        }
        cfk_drop(1, 0); cfps_set(0, 0, 0); sqk.last = last; sq_snd_force = 1; sq_snd_poll();
        ui_env_hold(0);
    }
    /* unlinked: the bass's own, over SELECT */
    cs.env_link = 0; ui_env_hold(1); CHECK(cs.env_held == 0xF0u && cs.env_link == 0xF0u, "Held: the whole envelope, both parts");
    want = cf_env_val(1, 3);
    for (i = 0; i < cf_snd_count(CF_PART_BASS); i++) { turn(EMU_E_SELECT, 1); CHECK(near_(cf_env_val(1, 3), want, 25u), "SELECT: the bass's stays"); }
    ui_env_hold(0); CHECK(!cs.env_link, "unlinked still"); cs.env_link = 1;
    turn(EMU_E_PRESETS, 1);
}

int main(void)
{
    static cf_set_t was;
    web_boot(); web_step(1900);
    CHECK(!p3_on() && cs.chord.algo == CF_ALG_TOP_LOCK, "a new unit: CoralFlower, its own keys");
    coral_pages();
    coral_arp_hold();
    glide_stays("CoralFlower: HOME");
    envelope_stays();

    /* ---- the choice */
    tap(EMU_B_GLO);
    CHECK(cu.scr == SCR_GLO && cu.page[SCR_GLO] == GLO_FACE, "GLO opens on Interface");
    turn(EMU_E_K1, 1);
    CHECK(p3_on() && cs.chord.algo == CF_ALG_ORCHID, "KNOB 1: the P3 interface, on the Orchid's keys");
    CHECK(cu.scr == SCR_GLO, "the page stays, so it can be turned back");
    turn(EMU_E_K1, -1);
    CHECK(!p3_on() && cs.chord.algo == CF_ALG_TOP_LOCK, "back: CoralFlower with the keys it had");
    turn(EMU_E_K2, 2);
    CHECK(cs.chord.algo == CF_ALG_SIDE_LOCK, "KNOB 2: its KEYS");
    turn(EMU_E_K1, 1); turn(EMU_E_K1, -1);
    CHECK(cs.chord.algo == CF_ALG_SIDE_LOCK, "each interface keeps its KEYS");
    turn(EMU_E_K1, 1);
    tap(EMU_B_HOME);
    CHECK(p3_own() && p3.pg == P3_CHORD, "HOME: the chord screen");
    glide_stays("P3: the chord screen");

    /* ---- the pages */
    {
        static const uint8_t B[] = {EMU_B_FX, EMU_B_SEL, EMU_B_ENV, EMU_B_LFO, EMU_B_EDIT, EMU_B_GLO, EMU_B_ARP, EMU_B_SEQ};
        static const uint8_t P[] = {P3_FX, P3_KEY, P3_BASS, P3_SINGLE, P3_SOUND, P3_OPT, P3_PERF, P3_BEATS};
        for (unsigned i = 0; i < sizeof B; i++) {
            tap(B[i]); CHECK(p3_own() && p3.pg == P[i], "a button opens its page");
            tap(B[i]); CHECK(p3_own() && p3.pg == P3_CHORD, "again: the chord screen");
            tap(B[i]); tap(EMU_B_OCTDN); CHECK(p3.pg == P3_CHORD, "Back");
        }
    }
    tap(EMU_B_HOME); CHECK(p3.pg == P3_MENU, "HOME on the chord screen: the menu");
    for (unsigned r = 0; r < P3M_CV; r++) {      /* every row opens something, and HOME comes back */
        p3.pg = P3_MENU; p3.row[P3_MENU] = (uint8_t)r;
        tap(EMU_B_OCTUP); CHECK(p3.pg != P3_MENU && p3.pg != P3_CHORD, "a row of the menu opens its page");
        tap(EMU_B_HOME); CHECK(p3.pg == P3_CHORD, "HOME");
    }
    for (unsigned r = 0; r < P3O_N; r++) {
        p3.pg = P3_OPT; p3.row[P3_OPT] = (uint8_t)r;
        tap(EMU_B_OCTUP); CHECK(cu.scr == SCR_GLO || p3.pg != P3_OPT, "a row of OPTIONS opens");
        if (cu.scr == SCR_GLO) {
            tap(EMU_B_OCTDN); CHECK(p3_own() && p3.pg == P3_OPT, "Back from a GLOBAL page: OPTIONS");
        }
        tap(EMU_B_HOME);
    }
    /* ---- holds */
    {
        int a = cu.arp_on, q = cs.chord.quantize, b = cs.bass_on, f = cs.fx.on;
        press(EMU_B_ARP, 700); CHECK(cu.arp_on != a && p3.pg == P3_CHORD, "hold ARP: on / off, no page");
        press(EMU_B_ARP, 700); CHECK(cu.arp_on == a, "and back");
        press(EMU_B_SEL, 700); CHECK((cs.chord.quantize != 0) != (q != 0), "hold SEL: Key Mode");
        press(EMU_B_ENV, 700); CHECK(cs.bass_on != b, "hold ENV: the bass");
        press(EMU_B_ENV, 700); CHECK(cs.bass_on == b, "and back");
        press(EMU_B_FX, 700); CHECK(!cs.fx.on, "hold FX: all off");
        press(EMU_B_FX, 700); CHECK(cs.fx.on == f, "and as they were");
        if (cs.chord.quantize) press(EMU_B_SEL, 700);
    }
    /* ---- what the keys play (Key Mode off) */
    cs.bass_on = 1; cf_send_config(); web_step(50);
    key(K_C, 1); CHECK(cf_sn.out.single && cf_sn.n == 1 && cf_sn.nb == 0, "a key alone: a note, no bass (With chords only)");
    key(K_C, 0);
    key(K_MAJ, 1); key(K_C, 1); CHECK(cf_sn.n == 3 && cf_sn.nb >= 1, "MAJ + C: a chord and its bass");
    {
        int n0 = cf_sn.note[0], b0 = cf_sn.bass[0];
        turn(EMU_E_SELECT, 1); CHECK(cf_sn.note[0] > n0, "SELECT: the voicing up, heard at once");
        turn(EMU_E_SELECT, -1); CHECK(cf_sn.note[0] == n0, "and back");
        turn(EMU_E_ALGO, 1); CHECK(cf_sn.bass[0] == b0 + 4, "ALGORITHM: the bass a chord note up");
        turn(EMU_E_ALGO, -1); CHECK(cf_sn.bass[0] == b0, "and back");
    }
    key(K_C, 0); key(K_MAJ, 0);
    tap(EMU_B_ENV); turn(EMU_E_PRESETS, 1);
    CHECK(p3_mode() == CF_BM_UNISON, "BASS: Unison");
    key(K_C, 1); CHECK(cf_sn.n == 1 && cf_sn.nb == 1 && cf_sn.bass[0] == cf_sn.note[0], "Unison: the bass on the note");
    key(K_C, 0);
    turn(EMU_E_PRESETS, 1);
    key(K_C, 1); CHECK(cfp.nb == 1 && cfp.n == 0, "Bass single notes: the bass alone");
    key(K_MAJ, 1); CHECK(cfp.n == 3 && cfp.nb >= 1, "and both under a chord");
    key(K_C, 0); key(K_MAJ, 0);
    turn(EMU_E_PRESETS, 1);
    key(K_MAJ, 1); key(K_C, 1); CHECK(cfp.n == 0 && cfp.nb >= 1, "Solo: the bass alone under a chord");
    key(K_C, 0); key(K_MAJ, 0);
    CHECK(!cfp.n && !cfp.nb, "everything let go");
    turn(EMU_E_PRESETS, -3); CHECK(p3_mode() == CF_BM_CHORDS, "With chords only again");
    tap(EMU_B_LFO); turn(EMU_E_PRESETS, 2); CHECK(p3_single() == CF_SN_BASS, "Split Bass");
    key(K_C, 1); CHECK(cfp.n == 0 && cfp.nb == 1, "under the split: the bass");
    key(26, 1); CHECK(cfp.n == 1 && cfp.nb == 1, "over it: the sound");
    key(K_C, 0); key(26, 0); CHECK(!cfp.n && !cfp.nb, "let go");
    turn(EMU_E_PRESETS, -2); tap(EMU_B_HOME);
    /* ---- every list walks from its first row to its last and back, whatever the KEYS */
    for (unsigned al = 0; al < CF_NALGS; al++) {
        static const uint8_t L[] = {P3_SOUND, P3_PERF, P3_FX, P3_SINGLE, P3_BASS, P3_BEATS, P3_OPT, P3_MENU};
        cs.chord.algo = (uint8_t)al; cf_send_config();
        for (unsigned i = 0; i < sizeof L; i++) {
            int was_, n;
            p3_go(L[i]); was_ = p3_row(); n = p3_rows();
            turn(EMU_E_PRESETS, -n); CHECK(p3_row() == 0, "PRESETS: the list's first row");
            for (int r = 1; r < n; r++) { turn(EMU_E_PRESETS, 1); CHECK(p3_row() == r, "PRESETS: one row down"); }
            turn(EMU_E_PRESETS, was_ - p3_row());
        }
        p3_go(P3_SINGLE); turn(EMU_E_PRESETS, 1); web_step(50);
        if (al >= CF_ALG_SIDE) {                 /* K_C is a root there, as under the Orchid keys */
            int full;
            turn(EMU_E_PRESETS, -1); key(K_C, 1); full = cfp.note[0]; key(K_C, 0);
            turn(EMU_E_PRESETS, 1); key(K_C, 1); CHECK(cfp.n == 1 && cfp.note[0] == full - 12, "Split Octave: an octave lower"); key(K_C, 0);
            key(26, 1); CHECK(al == CF_ALG_SIDE || al == CF_ALG_SIDE_LOCK || cfp.n == 1, "over the split"); key(26, 0);
            turn(EMU_E_PRESETS, 1); key(K_C, 1); CHECK(cfp.n == 0 && cfp.nb == 1, "Split Bass: the bass"); key(K_C, 0);
            key(K_MAJ, 1); key(K_C, 1); CHECK(cfp.n == 3, "a chord is whole, split or not"); key(K_C, 0); key(K_MAJ, 0);
            tap(EMU_B_HOME); cs.p3 &= (uint8_t)~P3_FACE; cf_send_config(); web_step(50);
            key(K_C, 1); CHECK(al == CF_ALG_ORCHID || (cfp.n >= 1 && cfp.note[0] == full), "CoralFlower: no split"); key(K_C, 0);
            cs.p3 |= P3_FACE; cf_send_config();
            if (al == CF_ALG_SIDE_LOCK) { tap(EMU_B_HOME); key(K_MAJ, 1); key(K_MAJ, 0); web_step(50); }
        }
        cs.chord.single = 0; cf_send_config(); p3_go(P3_CHORD);
    }
    cs.chord.algo = CF_ALG_ORCHID; cf_send_config();

    /* ---- a loop, a layer, undo; the same patterns under CoralFlower */
    turn(EMU_E_K2, 1); CHECK(p3.pg == P3_LOOP, "KNOB 2: LOOP");
    turn(EMU_E_K1, -2); CHECK(p3_len() == 1u, "LENGTH 1 bar");
    cs.bpm = 120; cf_send_metro(); web_step(50);
    tap(EMU_B_REC); CHECK(sqk.on && sqk.pat == 0, "REC: a take into slot 01");
    web_step(2100);
    key(K_MAJ, 1); key(K_C, 1); web_step(700); key(K_C, 0); key(K_MAJ, 0);
    web_step(2200);
    CHECK(!sqk.on && cf_sn.sq_on && sq_has(0), "it ends by itself and plays");
    CHECK(sq_st.pat[0].bars == 1 && sq_st.pat[0].tb[SQ_LAYER] == 1 && !sq_st.pat[0].follow, "one bar, all of it");
    tap(EMU_B_REC); CHECK(cf_sn.sq_rec == SQ_LAYER && cfp_cfg.cpart == CF_PART_LAYER, "REC on a loop: a layer, its sound");
    key(20, 1); web_step(300); key(20, 0);
    tap(EMU_B_REC); web_step(100);
    CHECK(cf_sn.sq_rec == 0xFFu && sq_track_has(&sq_st.pat[0], SQ_LAYER), "the layer is in the loop");
    CHECK(cfp_cfg.cpart != CF_PART_LAYER, "the keys play the sound again");
    press(EMU_B_REC, 1200); CHECK(!sq_track_has(&sq_st.pat[0], SQ_LAYER) && sq_has(0), "hold REC: the layer undone");
    press(EMU_B_REC, 1200); CHECK(sq_track_has(&sq_st.pat[0], SQ_LAYER), "again: redone");
    tap(EMU_B_PLAY); CHECK(!cf_sn.sq_on, "PLAY: stop");
    turn(EMU_E_K2, 1); CHECK(p3.slot == 1, "KNOB 2: slot 02");
    tap(EMU_B_PLAY); CHECK(!cf_sn.sq_on, "an empty slot does not play");
    tap(EMU_B_HOME);
    /* ---- the beats, the pads */
    tap(EMU_B_SEQ); p3_beat_row(3); tap(EMU_B_OCTUP); web_step(200);
    CHECK(cf_sn.dm_on && cf_sn.dm_r == 1u, "BEATS: OCT+ starts the beat of the row");
    tap(EMU_B_PLAY); CHECK(!cf_sn.dm_on, "PLAY: stop");
    p3_beat_row(0); tap(EMU_B_OCTUP); CHECK(p3.pg == P3_DRUMS, "Drum Mode: the pads");
    key(K_6, 1); CHECK(cf_sn.sq_lane_t[0] && !cf_sn.out.sounding, "a pad: the kick, no chord"); key(K_6, 0);
    tap(EMU_B_REC); web_step(2150); key(K_m7, 1); key(K_m7, 0); web_step(2100);
    CHECK(sq_has(1) && sq_drums(&sq_st.pat[1]), "REC: the pads into slot 02");
    press(EMU_B_PLAY, 700); CHECK(!cf_sn.sq_on && p3.pg == P3_CHORD, "hold PLAY: stop and leave");

    /* ---- every page drawn, with every popup, within the picture (the sanitizer looks on) */
    for (unsigned pg = 0; pg < P3_NPG; pg++)
        for (unsigned pop = 0; pop <= POP_P3_BASS; pop++) {
            p3.pg = (uint8_t)pg; p3.from = P3_LOOP; cf_pop(pop, 1000); web_step(40);
        }
    for (unsigned a = 0; a < CF_NALGS; a++) { cs.chord.algo = (uint8_t)a; cf_send_config(); p3.pg = P3_SINGLE; web_step(60); }
    cs.chord.algo = CF_ALG_ORCHID; cf_send_config(); p3_go(P3_CHORD);

    /* ---- the choice outlives the power */
    cs.transpose = 3; web_step(6000);
    was = cs;
    memset(&cs, 0xA5, sizeof cs);
    CHECK(cf_settings_load(), "the settings read back");
    CHECK(p3_on() && cs.chord.algo == CF_ALG_ORCHID && cs.transpose == 3 && P3_OTHER(cs.p3) == CF_ALG_SIDE_LOCK,
          "the interface, both KEYS and the transposition are kept");
    CHECK(!memcmp(&was, &cs, sizeof cs), "and all the rest");
    /* ---- a record from CoralFlower: zeros in the three bytes */
    cs.p3 = 0; cs.transpose = 0; cs.chord.single = 0; cs.chord.algo = CF_ALG_TOP;
    cfs_sanitize(&cs);
    CHECK(!p3_on() && cs.chord.algo == CF_ALG_TOP && P3_OTHER(cs.p3) == CF_ALG_ORCHID, "an old record: CoralFlower, as it was");
    cf_send_config(); coral_pages();
    /* ---- the GLIDE on a pattern's page: PRESETS gives the pattern a sound of its own */
    CHECK(sq_has(0), "a pattern to open");
    cu.scr = SCR_SQ; squ.pat = 0; squ.trk = SQ_CHORDS; web_step(100);
    trk[CF_PART_CHORD].p[P_GLIDE] = 56; cf_edited(CF_PART_CHORD);
    for (int i = 0; i < 4; i++) {
        turn(EMU_E_PRESETS, 1); web_step(60);
        CHECK(cfps.r[0][CF_PART_CHORD].own && cfk_own[CF_PART_CHORD] == 1u, "the pattern's own sound");
        CHECK(trk[CF_PART_CHORD].p[P_GLIDE] == 56, "a pattern's page, PRESETS: the GLIDE stays");
    }
    turn(EMU_E_PRESETS, -4); web_step(60);
    CHECK(!cfps.r[0][CF_PART_CHORD].own && cfk_own[CF_PART_CHORD] == 0u, "HOME's sound again");
    printf("cf_p3: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
