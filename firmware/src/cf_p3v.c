/* SPDX-License-Identifier: GPL-3.0-only
 * dendelion: the P3 v2 interface's pictures (cf_p3.c its controls). Included by cf_screens.c. */

static void p3_text(int x, int y, const char *s, uint8_t c, int sc)
{
    char b[40];
    fb_signs(s, b, sizeof b);
    fb_text(&CF_FONT_UI, x, y, b, c, sc);
}
static int p3_text_w(const char *s, int sc)
{
    char b[40];
    fb_signs(s, b, sizeof b);
    return fb_text_w(&CF_FONT_UI, b, sc);
}
static void p3_text_r(int x, int y, const char *s, uint8_t c, int sc) { p3_text(x - p3_text_w(s, sc), y, s, c, sc); }

/* what plays, or what PLAY would start; returns its left edge */
static int p3_tag(void)
{
    char b[24];
    uint8_t c = FL_INK3;
    int x = X_R, w, rec = cf_sn.sq_rec != 0xFFu || sqk.on, on = 1;
    if (rec || cf_sn.sq_on) {
        str_cpy(b, "LOOP ", sizeof b);
        p3_2d(b + 5, (cf_sn.sq_on ? cf_sn.sq_pat : p3.slot) % SQ_NPAT + 1u);
        c = !rec ? C_SEC(1) : cf_sn.sq_cin || !cf_sn.sq_on ? C_ACC(0) : C_RED;
    } else if (cf_sn.dm_on) {
        str_cpy(b, DM_RHY[cf_sn.dm_r % DM_N].name, sizeof b);
        c = C_SEC(1);
    } else if (cf_sn.running) {
        str_cpy(b, "CLICK", sizeof b);
        c = C_SEC(1);
    } else {
        on = 0;
        if (dmr.last) {
            str_cpy(b, DM_RHY[dm_cur() % DM_N].name, sizeof b);
        } else if (sqk.last < SQ_NPAT && sq_has(sqk.last)) {
            str_cpy(b, "LOOP ", sizeof b);
            p3_2d(b + 5, sqk.last + 1u);
        } else {
            return x;
        }
    }
    w = fb_text_w(&CF_FONT_UI, b, 1);
    x -= w;
    fb_text(&CF_FONT_UI, x, Y_TOP + 1, b, c, 1);
    x -= 9;
    if (rec) {
        fb_rbox(x, Y_TOP + 6, 6, 6, 2, c);
    } else {
        int i;
        for (i = 0; i < 4; i++)                  /* (a play sign; the stopped one hollow) */
            fb_rect(x + i, Y_TOP + 5 + i, 1, 8 - 2 * i, on || !i ? c : FL_BG3);
    }
    return x - 5;
}
static void p3_head(const char *t, const char *st, uint8_t c)   /* a page's name, how it stands */
{
    int x = X_L + p3_text_w(t, 1) + 6, r;
    fb_rect(0, 0, FB_W, Y_KNOBS, FL_BG);
    p3_text(X_L, Y_TOP + 1, t, C_SEC(1), 1);
    r = p3_tag();
    if (st && x + p3_text_w(st, 1) < r)
        p3_text(x, Y_TOP + 1, st, c, 1);
}
#define P3_UD "\x84\x85(PRESETS)"
#define P3_BACK "Back(OCT-)"
static void p3_nav(const char *a, const char *b, const char *c)   /* the line over the knobs: up / down, OK, Back */
{
    fb_hline(X_L, 180, X_R - X_L, FL_BG2);
    p3_text(X_L, 183, a, FL_INK3, 1);
    if (b)
        p3_text((X_L + p3_text_w(a, 1) + X_R - p3_text_w(c, 1) - p3_text_w(b, 1)) / 2, 183, b, FL_INK3, 1);
    p3_text_r(X_R, 183, c, FL_INK3, 1);
}
#define P3_RH 18
/* a list's window of nv rows from y: the row lit is always in it */
static int p3_list_top(int cur, int n, int nv) { return n <= nv ? 0 : clampi(cur - nv / 2, 0, n - nv); }
static void p3_list_row(int y, const char *s, const char *v, int sel, int on)
{
    if (sel)
        fb_rbox(X_L, y, X_R - X_L, P3_RH - 1, 2, C_ACC(2));
    p3_text(X_L + 6, y + 1, s, sel ? FL_INK : FL_INK2, 1);
    if (v && v[0])
        p3_text_r(X_R - 6, y + 1, v, on ? C_SEC(1) : sel ? FL_INK : FL_INK3, 1);
}
static void p3_scroll(int y, int top, int n, int nv)
{
    if (n > nv) {
        int h = nv * P3_RH, b = h * nv / n;
        fb_rect(X_R + 2, y, 2, h, FL_BG2);
        fb_rect(X_R + 2, y + (h - b) * top / (n - nv), 2, b, FL_INK3);
    }
}

/* ------------------------------------------------------------- the chord --- */
static void p3_draw_chord(void)
{
    static char notes[40];
    char b[24], a[4], r[4];
    int i, n, x = X_L;
    name_update();
    fb_rect(0, 0, FB_W, Y_KNOBS, FL_BG);
    if (cs.chord.quantize != CF_Q_OFF) {
        str_cpy(b, "Key: ", sizeof b);
        cf_pc_name(cs.chord.tonic, &cu_spell, b + 5);
        str_cpy(b + str_len(b), " ", 2);
        str_cpy(b + str_len(b), CF_SCALES[cs.chord.scale].shrt, 8);
        p3_text(X_L, Y_TOP + 1, b, C_ACC(0), 1);
    } else {
        p3_text(X_L, Y_TOP + 1, "Key: off", FL_INK3, 1);
    }
    (void)p3_tag();
    if (cu_name_live) {
        const cf_chord_out_t *o = &cf_sn.out;
        int seq = !(o->sounding && o->n);
        const uint8_t *nt = seq ? cf_sn.sq_dnote : o->note;
        n = seq ? cf_sn.sq_dn : o->n;
        notes[0] = 0;
        for (i = 0; i < n && str_len(notes) < 28u; i++) {
            cf_pc_name(nt[i] % 12, &cu_spell, a);
            if (i)
                str_cpy(notes + str_len(notes), " ", 2);
            str_cpy(notes + str_len(notes), a, 4);
            kint(notes + str_len(notes), nt[i] / 12 - 1, 0);
        }
    }
    if (cu.pop != POP_NONE) {
        ;                                        /* (a popup: alone) */
    } else if (cu_name[0]) {                     /* (the last one stays, paler) */
        uint8_t ink = cu_name_live ? FL_INK : FL_INK2;
        n = cu_name_single ? (int)str_len(cu_name) : 1 + (cu_name[1] == '#' || cu_name[1] == 'b');
        str_cpy(r, cu_name, (uint32_t)(n < 3 ? n : 3) + 1u);
        if (cu_name_single) {
            p3_text(x, 58, cu_name, ink, n > 5 ? 2 : 4);
        } else {
            p3_text(x, 58, r, ink, 4);
            x += p3_text_w(r, 4) + 3;
            p3_text(x, 54, cu_name + n, C_ACC(0), 2);
        }
        p3_text(X_L, 126, notes, FL_INK2, 1);
    } else {
        p3_text(X_L, 62, cf_snd[CF_PART_CHORD].name, FL_INK, 2);
        p3_text(X_L, 96, "play a key", FL_INK3, 1);
    }
    /* the line over the knobs: the sound, what is on */
    snd_num(cf_snd_pos(CF_PART_CHORD), b);
    str_cpy(b + 3, " ", 2);
    str_cpy(b + 4, cf_snd[CF_PART_CHORD].name, 13);
    p3_text(X_L, 178, b, FL_INK3, 1);
    x = X_R;
    if (cu.arp_on) {
        const char *s = P3_PERF_NAME[p3_perf()];
        p3_text_r(x, 178, s, C_ACC(1), 1);
        x -= p3_text_w(s, 1) + 8;
    }
    if (cs.chord.octave) {
        str_cpy(b, "OCT ", 5);
        if (cs.chord.octave > 0)
            str_cpy(b + 4, "+", 2);
        kint(b + str_len(b), cs.chord.octave, 0);
        p3_text_r(x, 178, b, C_ACC(0), 1);
    }
}

/* --------------------------------------------------------------- the lists --- */
static void p3_row_value(int i, char *v, int *on)
{
    v[0] = 0;
    *on = 0;
    switch (p3.pg) {
    case P3_SOUND: str_cpy(v, i == 2 ? (cs.fx.on ? "On" : "Off") : i == 3 ? (cu.arp_on ? "On" : "Off") : ">", 14);
        *on = (i == 2 && cs.fx.on) || (i == 3 && cu.arp_on);
        break;
    case P3_PERF: if (i == p3_perf()) str_cpy(v, cu.arp_on ? "On" : "Off", 14), *on = cu.arp_on; break;
    case P3_FX: {
        uint32_t e = P3_FXE[i];
        if (cfx_is_on(e)) kint(v, cs.fx.v[e][p3_fxv(e)], "%"), *on = 1;
        else str_cpy(v, "Off", 14);
        break;
    }
    case P3_BASS: if (i == (int)p3_mode()) str_cpy(v, cs.bass_on ? "On" : "Off", 14), *on = cs.bass_on; break;
    case P3_BEATS:
        if (i >= 2) kint(v, DM_RHY[i - 2].bpm, " bpm"), *on = dm_plays((uint32_t)i - 2u);
        else if (i == 1) *on = cf_sn.running && !cf_sn.dm_on && !cf_sn.sq_on, str_cpy(v, "click", 14);
        else str_cpy(v, "pads", 14);
        break;
    case P3_OPT:
        if (i == P3O_FACE) str_cpy(v, "P3 v2", 14);
        else if (i == P3O_VOL) kint(v, song.master_q12 * 100 / 4096 > 100 ? 100 : song.master_q12 * 100 / 4096, 0);
        else if (i == P3O_BASS) str_cpy(v, cs.bass_on ? cf_snd[CF_PART_BASS].name : "Off", 14);
        else if (i == P3O_SOUND) str_cpy(v, cf_snd[CF_PART_CHORD].name, 14);
        else str_cpy(v, ">", 14);
        break;
    case P3_MENU:
        switch (i) {
        case P3M_SOUND: str_cpy(v, cf_snd[CF_PART_CHORD].name, 14); break;
        case P3M_PERF: str_cpy(v, cu.arp_on ? P3_PERF_NAME[p3_perf()] : "Off", 20); *on = cu.arp_on; break;
        case P3M_FX: str_cpy(v, cs.fx.on ? "On" : "Off", 14); *on = cs.fx.on != 0; break;
        case P3M_KEY:
            if (cs.chord.quantize == CF_Q_OFF) { str_cpy(v, "Off", 14); break; }
            cf_pc_name(cs.chord.tonic, &cu_spell, v);
            str_cpy(v + str_len(v), " ", 2);
            str_cpy(v + str_len(v), CF_SCALES[cs.chord.scale].shrt, 8);
            *on = 1;
            break;
        case P3M_SINGLE: str_cpy(v, P3_SNG[p3_single()], 14); break;
        case P3M_BASS: str_cpy(v, cs.bass_on ? P3_BMODE_S[p3_mode()] : "Off", 14); *on = cs.bass_on; break;
        case P3M_LOOP: p3_2d(v, p3.slot + 1u); break;
        case P3M_BEATS: kint(v, cs.bpm, " BPM"); break;
        case P3M_CV: kint(v, p3_voicing, 0); break;
        case P3M_BV: kint(v, p3_bassv, 0); break;
        default: str_cpy(v, ">", 14); break;
        }
        break;
    default: break;
    }
}
static const char *p3_row_name(int i)
{
    switch (p3.pg) {
    case P3_SOUND: return P3_SROW[i];
    case P3_PERF: return P3_PERF_NAME[i];
    case P3_FX: return P3_FXN[i];
    case P3_SINGLE: return P3_SNG[i];
    case P3_BASS: return P3_BMODE[i];
    case P3_BEATS: return i == 0 ? "Drum Mode" : i == 1 ? "Metronome" : DM_RHY[i - 2].name;
    case P3_OPT: return P3_ONAME[i];
    default: return P3_MNAME[i];
    }
}
static void p3_draw_list(int y, int nv)
{
    int n = p3_rows(), cur = p3_row(), top = p3_list_top(cur, n, nv), i, on;
    char v[20];
    for (i = top; i < n && i < top + nv; i++) {
        p3_row_value(i, v, &on);
        p3_list_row(y + (i - top) * P3_RH, p3_row_name(i), v, i == cur, on);
    }
    p3_scroll(y, top, n, nv);
}

/* ------------------------------------------------------- KEY, LOOP, DRUMS --- */
static void p3_draw_key(void)
{
    char b[24], a[4];
    int i;
    p3_head("KEY", cs.chord.quantize != CF_Q_OFF ? "ON" : "OFF", cs.chord.quantize != CF_Q_OFF ? C_ACC(0) : FL_INK3);
    cf_pc_name(cs.chord.tonic, &cu_spell, a);
    p3_text(X_L, 26, a, FL_INK, 3);
    str_cpy(b, CF_SCALES[cs.chord.scale].name, sizeof b);
    p3_text(X_L + p3_text_w(a, 3) + 10, 32, b, FL_INK, p3_text_w(b, 2) < 170 ? 2 : 1);
    p3_text(X_L, 66, cs.chord.quantize != CF_Q_OFF ? "one key plays the key's chord" : "one key plays one note",
            FL_INK2, 1);
    draw_piano(X_L, 90, 60, 1, 32, 80, home_key_mark);
    for (i = 0; i < 12; i++)
        if (CV_WI[i] >= 0) {
            b[0] = "C.D.EF.G.A.B"[i];
            b[1] = 0;
            fb_text_c(&CF_FONT_UI, piano_cx(X_L, 60, 32, 60 + i), 154, b, FL_BG, 1);
        }
    p3_nav(P3_UD, cs.chord.quantize != CF_Q_OFF ? "Off(OCT+)" : "On(OCT+)", P3_BACK);
}
/* the slot's state: its ring (a piece a bar), the words in it */
static void p3_draw_loop(void)
{
    const sq_pat_t *p = &sq_st.pat[p3.slot % SQ_NPAT];
    int rec = cf_sn.sq_rec != 0xFFu || sqk.on, drums = p3.pg == P3_DRUMS, i, cx = 120, y0 = 30, has = sq_has(p3.slot);
    int here = cf_sn.sq_on && cf_sn.sq_pat == p3.slot, n, cur = -1, part = 0;
    char big[16], b[28], h[12];
    uint8_t c = FL_INK3;
    p3_loop_name(h);
    p3_head(drums ? "DRUMS" : "LOOP", h + 5, FL_INK);
    b[0] = 0;
    n = sqk.on ? (int)sqk.lim : has ? (int)sq_len(p) : (int)p3_len();
    if (rec && (cf_sn.sq_cin || !cf_sn.sq_on)) {
        kint(big, cf_sn.sq_cin ? (int)((cf_sn.sq_cin + 95u) / 96u) : (int)cs.beats, 0);
        str_cpy(b, "REC starts on beat 1", sizeof b);
        c = C_ACC(0);
    } else if (rec) {
        str_cpy(big, has && !sqk.on ? "LAYER" : "REC", sizeof big);
        str_cpy(b, "bar ", sizeof b);
        kint(b + 4, (int)cf_sn.sq_n % n + 1, " of ");
        kint(b + str_len(b), n, 0);
        c = C_RED;
    } else if (here) {
        str_cpy(big, "PLAY", sizeof big);
        c = C_SEC(1);
    } else {
        str_cpy(big, has ? "READY" : "EMPTY", sizeof big);
        if (!has)
            str_cpy(b, "REC records here", sizeof b);
        else
            c = FL_INK2;
    }
    if (!b[0]) {
        int lay = sq_track_has(p, SQ_LAYER), dr = sq_drums(p);
        kint(b, n, n == 1 ? " BAR" : " BARS");
        if (lay) str_cpy(b + str_len(b), " \x86 layer", 10);
        if (dr) str_cpy(b + str_len(b), " \x86 drums", 10);
    }
    if (cf_sn.sq_on && !cf_sn.sq_cin) {
        cur = (int)cf_sn.sq_n % (n ? n : 1);
        part = cf_sn.sq_bt ? (int)(cf_sn.sq_t * 256u / cf_sn.sq_bt) : 0;
    }
    {
        char m[16];
        fb_signs(big, m, sizeof m);
        fb_text_c(&CF_FONT_UI, cx, y0 + (drums ? 0 : 22), m, c, !drums && m[0] <= '9' ? 3 : 2);   /* (the biggest
                                                  * letters are the chords' names' alone) */
    }
    fb_text_c(&CF_FONT_UI, cx, y0 + (drums ? 28 : 64), b, FL_INK2, 1);
    for (i = 0; i < n; i++) {                    /* the bars */
        int w = (200 - (n - 1) * 4) / n, x = 20 + i * (w + 4), y = drums ? 76 : 122;
        fb_rbox(x, y, w, 10, 2, FL_BG2);
        if (i < cur && (here || rec))
            fb_rbox(x, y, w, 10, 2, c);
        else if (i == cur && (here || rec) && w * part / 256 > 1)
            fb_rbox(x, y, w * part / 256, 10, 2, c);
    }
    if (drums) {                                 /* the pads, as the chord block lies under the hand */
        static const char *const PD[7] = {"LT", "MT", "HT", "KCK", "SNR", "CH", "OH"};
        static const uint8_t LN[7] = {5, 6, 7, 0, 1, 3, 4};
        for (i = 0; i < 7; i++) {
            int up = i < 3, x = up ? 36 + i * 56 : 8 + (i - 3) * 56, y = up ? 98 : 138;
            int hit = cf_sn.sq_lane_t[LN[i]] && (int32_t)(cf_sn.now_ms - cf_sn.sq_lane_t[LN[i]]) < 130;
            fb_rbox(x, y, 52, 36, 2, hit ? C_ACC(1) : cf_panel(up ? 2 : 1));
            fb_text_c(&CF_FONT_UI, x + 26, y + 10, PD[i], hit ? FL_BG : FL_INK, 1);
        }
        fb_text(&CF_FONT_UI, 206, 108, "RIM", cf_sn.sq_lane_t[8] && (int32_t)(cf_sn.now_ms - cf_sn.sq_lane_t[8]) < 130 ?
                C_ACC(1) : FL_INK3, 1);          /* (MIN and MAJ together) */
    } else {                                     /* the ten slots */
        for (i = 0; i < (int)SQ_NPAT; i++) {
            int x = 22 + i * 20;
            if (sq_has((uint32_t)i))
                fb_rbox(x, 148, 14, 14, 2, i == p3.slot ? C_ACC(1) : FL_INK3);
            else
                fb_rframe(x, 148, 14, 14, i == p3.slot ? C_ACC(1) : FL_BG3);
        }
    }
    if (!drums)
        p3_nav("REC record", "PLAY/STOP", P3_BACK);
}
static void p3_draw_help(void)
{
    static const char *const H[3][8] = {
        {"REC  record a loop", "REC again  end it, it plays", "REC on a loop  add a layer", "Hold REC  undo, redo",
         "PLAY  start or stop", "Hold PLAY  stop and leave", "KNOB 2  another slot", "PRESETS  another slot"},
        {"PRESETS  choose a beat", "OCT+  start it", "PLAY  start or stop", "REC  a loop under the beat",
         "Hold SEQ  beat on / off", "KNOB 2  drums level", "KNOB 4  click level", "Drum Mode  play the pads"},
        {"DIM MIN MAJ  toms LT MT HT", "MIN + MAJ  rim shot", "6 m7  kick, snare", "M7 9  hats, closed, open",
         "REC  record the drums", "REC on a loop  add drums", "Hold REC  undo, redo", "KNOB 1  another kit"}};
    int i, k = p3.from == P3_LOOP ? 0 : p3.from == P3_BEATS ? 1 : 2;
    p3_head("HELP", k == 0 ? "LOOP" : k == 1 ? "BEATS" : "DRUMS", FL_INK);
    for (i = 0; i < 8; i++)
        p3_text(X_L, 22 + i * 19, H[k][i], i & 1 ? FL_INK2 : FL_INK, 1);
    p3_nav("", "GLO close", P3_BACK);
}

/* ---------------------------------------------------------------- popups --- */
static void p3_pop_box(const char *t, const char *big, const char *line)
{
    char b[32];
    draw_panel(20, 50, 200, 84);
    fb_signs(t, b, sizeof b);
    fb_text_c(&CF_FONT_UI, 120, 56, b, C_ACC(0), 1);
    fb_signs(big, b, sizeof b);
    fb_text_c(&CF_FONT_UI, 120, 74, b, FL_INK, 2);
    fb_signs(line, b, sizeof b);
    fb_text_c(&CF_FONT_UI, 120, 112, b, FL_INK2, 1);
}
static int p3_popup(void)                        /* 1: the popup up is one of this interface's */
{
    char v[16], l[32];
    int i, n;
    if (cu.pop == POP_P3) {
        p3_pop_box(p3.a, p3.b, p3.c);
        return 1;
    }
    if (cu.pop != POP_P3_VOICE && cu.pop != POP_P3_BASS)
        return 0;
    n = cu.pop == POP_P3_VOICE ? p3_voicing : p3_bassv;
    v[0] = '+';
    kint(v + (n > 0), n, 0);
    l[0] = 0;
    if (cu.pop == POP_P3_VOICE) {
        for (i = 0; i < cf_sn.n && i < 5; i++) {
            cf_pc_name(cf_sn.note[i] % 12u, &cu_spell, l + str_len(l));
            kint(l + str_len(l), cf_sn.note[i] / 12 - 1, i + 1 < cf_sn.n ? " " : 0);
        }
        p3_pop_box("CHORD VOICING", v, l[0] ? l : "the chord up or down");
    } else {
        if (cf_sn.nb) {
            cf_pc_name(cf_sn.bass[0] % 12u, &cu_spell, l);
            kint(l + str_len(l), cf_sn.bass[0] / 12 - 1, 0);
        }
        p3_pop_box("BASS VOICING", v, l[0] ? l : "heard with the next chord");
    }
    return 1;
}

/* ------------------------------------------------------------- the frame --- */
static int p3_page(void)                         /* 1: drawn here (a page of this interface's own) */
{
    char b[24];
    if (!p3_own())
        return 0;
    switch (p3.pg) {
    case P3_CHORD: p3_draw_chord(); break;
    case P3_SOUND: {
        const cf_snd_t *s = &cf_snd[CF_PART_CHORD];
        p3_head("SOUND", s->kind == PK_USER ? "USER" : s->kind == PK_INIT ? "INIT" : "ONBOARD", FL_INK3);
        snd_num(cf_snd_pos(CF_PART_CHORD), b);
        p3_text(X_L, 30, b, C_ACC(0), 2);
        p3_text(X_L, 60, s->name, FL_INK, 2);
        p3_draw_list(100, 4);
        p3_nav(P3_UD, "OK(OCT+)", P3_BACK);
        break;
    }
    case P3_PERF:
        p3_head("PERFORM", cu.arp_on ? "ON" : "OFF", cu.arp_on ? C_ACC(0) : FL_INK3);
        p3_draw_list(24, 8);
        p3_nav(P3_UD, cu.arp_on ? "Off(OCT+)" : "On(OCT+)", P3_BACK);
        break;
    case P3_FX:
        p3_head("FX", cs.fx.on ? "ON" : "OFF", cs.fx.on ? C_ACC(0) : FL_INK3);
        p3_draw_list(24, 6);
        {
            uint32_t e = p3_fxe();
            fb_rect(X_L, 170, X_R - X_L, 3, FL_BG2);
            fb_rect(X_L, 170, (X_R - X_L) * cs.fx.v[e][p3_fxv(e)] / 100, 3, cfx_is_on(e) ? C_ACC(1) : FL_INK3);
        }
        p3_nav(P3_UD, cfx_is_on(p3_fxe()) ? "Off(OCT+)" : "On(OCT+)", P3_BACK);
        break;
    case P3_KEY: p3_draw_key(); break;
    case P3_SINGLE: {
        static const char *const T[CF_SN_N] = {"every key at its own pitch", "under the split an octave lower",
                                               "under the split the bass plays"};
        int k, split = (int)CF_SN_SPLIT(cs.chord.single), m = (int)p3_single();
        p3_head("SINGLE NOTES", 0, 0);
        p3_draw_list(24, 3);
        p3_text(X_L, 90, cs.chord.algo == CF_ALG_ORCHID ? T[m] : "needs the Orchid keys", FL_INK2, 1);
        for (k = 0; k < CF_NKEYS; k++) {         /* the keyboard in small, the two sides of the split */
            int kx, ky, kw, kh, role = cf_key_role(cs.chord.algo, k, 0);
            key_box(k, &kx, &ky, &kw, &kh);
            fb_rbox(kx, 116 + (ky - Y_KEYS) * 5 / 4, kw, kh * 5 / 4, 1, role == CF_ROLE_BUTTON ? FL_BG2 :
                    m && k < split ? (m == CF_SN_BASS ? C_KNOB(0) : C_ACC(1)) : FL_INK3);
        }
        p3_nav(P3_UD, 0, P3_BACK);
        break;
    }
    case P3_BASS:
        p3_head("BASS", cs.bass_on ? "ON" : "OFF", cs.bass_on ? C_ACC(0) : FL_INK3);
        snd_num(cf_snd_pos(CF_PART_BASS), b);
        p3_text(X_L, 30, b, C_ACC(0), 2);
        p3_text(X_L, 60, cf_snd[CF_PART_BASS].name, FL_INK, 2);
        p3_draw_list(100, 4);
        p3_nav(P3_UD, cs.bass_on ? "Off(OCT+)" : "On(OCT+)", P3_BACK);
        break;
    case P3_LOOP:
    case P3_DRUMS: p3_draw_loop(); break;
    case P3_BEATS:
        kint(b, cs.bpm, " BPM");
        p3_head("BEATS", b, FL_INK);
        p3_draw_list(24, 8);
        p3_nav(P3_UD, "OK(OCT+)", P3_BACK);
        break;
    case P3_OPT: {
        static const char *const BT[5] = {"Battery empty", "Battery low", "Battery half", "Battery full", "USB power"};
        p3_head("OPTIONS", BT[cf_batt() % 5u], FL_INK3);
        p3_draw_list(24, 8);
        p3_nav(P3_UD, "OK(OCT+)", P3_BACK);
        break;
    }
    case P3_VOL: {
        static const char *const N[4] = {"Treble", "Bass", "Beats", "Layer"};
        int i, m = song.master_q12 * 100 / 4096;
        p3_head("VOLUME", 0, 0);
        str_cpy(b, "MAIN ", sizeof b);
        kint(b + 5, m > 100 ? 100 : m, 0);
        p3_text(X_L, 34, b, FL_INK, 2);
        for (i = 0; i < 4; i++) {
            int v = i == 0 ? cs.level_chord : i == 1 ? cs.bass_level : i == 2 ? cs.level_drums : cs.level_layer;
            p3_text(X_L, 78 + i * 24, N[i], FL_INK2, 1);
            fb_rect(72, 84 + i * 24, 160, 5, FL_BG2);
            fb_rect(72, 84 + i * 24, 160 * v / 127, 5, C_KNOB(i));
        }
        p3_nav("MASTER main", 0, P3_BACK);
        break;
    }
    case P3_MENU:
        p3_head("ORCHID MENU", 0, 0);
        p3_draw_list(24, 8);
        p3_nav(P3_UD, "OK(OCT+)", P3_BACK);
        break;
    default: p3_draw_help(); break;
    }
    if (cu.pop != POP_NONE && !p3_popup())
        draw_popup();
    draw_knobs();
    draw_time();
    return 1;
}
