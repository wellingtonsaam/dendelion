/* SPDX-License-Identifier: GPL-3.0-only
 * CoralFlower: the screens' pictures and the popups, then the frame (cf_ui_draw). Included after cf_ui.c. */

#define fcos_ui(a) fl_fcos(a)                       /* (flora.c's integer sine) */
#define fsin_ui(a) fl_fsin(a)
static char cu_name[16], cu_name_sub[12];        /* the chord shown (it stays after the hands let go) */
static uint8_t cu_name_single;                   /* .. it is single notes (no chord button) */
static uint8_t cu_name_live;

static void name_set(uint32_t root, uint32_t mask, int bass_pc, int single, uint32_t n, const uint8_t *note)
{
    cu_name_live = 1;
    cu_name_single = (uint8_t)single;
    if (single) {
        char a[4];
        int k = 0;
        uint32_t i;
        cu_name[0] = 0;
        for (i = 0; i < n && i < 3u; i++) {
            cf_pc_name(note[i] % 12, &cu_spell, a);
            str_cpy(cu_name + k, a, sizeof cu_name - (uint32_t)k);
            k = (int)str_len(cu_name);
            if (i + 1u < n && i < 2u && k < 14)
                cu_name[k++] = ' ', cu_name[k] = 0;
        }
        cu_name_sub[0] = 0;
        return;
    }
    cf_chord_name((int)root, (uint16_t)mask, bass_pc != (int)root ? bass_pc : -1, &cu_spell, cu_name);
    cu_name_sub[0] = 0;
    if (cs.chord.quantize != CF_Q_OFF)
        cf_numeral(cs.chord.scale, cs.chord.tonic, (int)root, cu_name_sub);
}
/* the chord shown: the keys' while they sound, else the sequencer's CHORDS track's while it plays (0.5, the owner:
 * "то, что играется в секвенсоре я бы хотел, чтобы на главной отображалось на цветочке"); it stays after both let go */
static void name_update(void)
{
    const cf_chord_out_t *o = &cf_sn.out;
    if (o->sounding && o->n)
        name_set(o->root_pc, o->mask, cs.bass_on ? o->bass_pc : -1, o->single, o->n, o->note);
    else if (cf_sn.sq_on && cf_sn.sq_dn)
        name_set(cf_sn.sq_droot % 12u, cf_sn.sq_dmask, cf_sn.sq_bn ? cf_sn.sq_bass[cf_sn.sq_bn - 1u] % 12 : -1,
                 cf_sn.sq_dsingle, cf_sn.sq_dn, cf_sn.sq_dnote);
    else
        cu_name_live = 0;
}

/* a sound's number in its row, "007" */
static void snd_num(uint32_t idx, char *b)
{
    b[0] = (char)('0' + (idx + 1u) / 100u % 10u);
    b[1] = (char)('0' + (idx + 1u) / 10u % 10u);
    b[2] = (char)('0' + (idx + 1u) % 10u);
    b[3] = 0;
}
/* Fit the engine and preset name before the transport indicators. */
static void draw_top_sound(uint32_t part, int xmax)
{
    char nm[13];
    int x = X_L, room = xmax - x;
    uint32_t k;
    str_cpy(nm, cf_snd[part].name, sizeof nm);
    k = (uint32_t)fb_text_w(&CF_FONT_UI, cf_engine_name(cf_snd[part].engine), 1) + 5u;
    if (fb_text_w(&CF_FONT_UI, nm, 1) + (int)k <= room) {
        x += fb_text(&CF_FONT_UI, x, Y_TOP + 1, cf_engine_name(cf_snd[part].engine), C_SEC(1), 1) + 5;
        room -= (int)k;
    }
    for (k = str_len(nm); k && fb_text_w(&CF_FONT_UI, nm, 1) > room; )
        nm[--k] = 0;
    fb_text(&CF_FONT_UI, x, Y_TOP + 1, nm, C_SEC(1), 1);
}

#include "cf_views.c"                           /* (the heads, the pager, the central pictures) */
#include "cf_seqv.c"                            /* (the SEQUENCER screens' pictures) */
#include "cf_dmv.c"                             /* (the drum machine's, 0.6) */
static int p3_page(void);
static void draw_time(void);
static void draw_title(const char *t, const char *note);
/* ------------------------------------------------------------------- FX --- */
/* the selected effect's own little picture, x0..x0+w along, its foot on yb, at most h tall */
static void draw_fx_graph(uint32_t e, int x0, int yb, int w, int h)
{
    const uint8_t *v = cs.fx.v[e];
    uint8_t c = cfx_is_on(e) ? C_ACC(1) : FL_INK3, c2 = cfx_is_on(e) ? C_ACC(2) : FL_BG3;
    int x, px = -1, py = 0;
    fb_hline(x0, yb, w, FL_BG3);
    for (x = 0; x < w; x++) {
        int32_t y = 0;
        switch (e) {
        case CFX_FILTER: {                       /* the response: flat, the corner (a bump for the resonance), a slope */
            int cx = (int)v[1] * (w - 1) / 99, d = x - cx, bump = (int)v[2] * h / 160;
            int lp = d < 0 ? h * 2 / 3 : h * 2 / 3 - d * h / 28, a = d < 0 ? -d : d;
            if (a < 8)
                lp += bump * (8 - a) / 8;
            if (v[0] == 1)                       /* band pass: both sides fall */
                lp = h * 2 / 3 - a * h / 28 + (a < 8 ? bump * (8 - a) / 8 : 0);
            else if (v[0] == 2)                  /* high pass: the mirror */
                lp = d > 0 ? h * 2 / 3 : h * 2 / 3 + d * h / 28 + (a < 8 ? bump * (8 - a) / 8 : 0);
            y = lp < 0 ? 0 : lp > h ? h : lp;
            break;
        }
        default:
            break;
        }
        if (e == CFX_FILTER) {
            if (px >= 0)
                fb_line(x0 + px, yb - py, x0 + x, yb - (int)y, c);
            px = x;
            py = (int)y;
        }
    }
    if (e == CFX_REVERB || e == CFX_DELAY) {     /* bars: a tail decaying, or the echoes */
        int i, n = e == CFX_REVERB ? 56 : 12, step = e == CFX_REVERB ? 4 : 6 + (int)v[0] * 40 / 100;
        int32_t a = h * 256 * (50 + (int)v[2]) / 150, k = e == CFX_REVERB ? 205 + (int)v[1] * 45 / 100 : 80 + (int)v[1] * 17 / 10;
        for (i = 0; i < n && i * step < w; i++) {
            int bh = (int)(a >> 8);
            if (e == CFX_REVERB)                 /* (a grain of noise in the tail) */
                bh = bh * (12 + (int)((uint32_t)(i * 2654435761u) >> 29)) / 16;
            if (bh > 0)
                fb_rect(x0 + i * step, yb - bh, e == CFX_REVERB ? 2 : 3, bh, i ? c : C_ACC(0));
            a = a * k / 256;
        }
    } else if (e == CFX_DIST) {                  /* the transfer curve: tanh of the driven input */
        int32_t g = CFX_DRIVE[v[0] > 100u ? 100u : v[0]];
        for (x = 0; x < w; x++) {
            int32_t in = (x * 2 - w) * 32768 / w, y = softclip((int32_t)(((int64_t)in * g) >> 8));
            int yy = yb - h / 2 - (int)(y * (h / 2) / 32768);
            if (px >= 0)
                fb_line(x0 + px, py, x0 + x, yy, c);
            px = x;
            py = yy;
        }
    } else if (e == CFX_CHORUS || e == CFX_PHASER) {   /* the sweep: a sine moving with the rate */
        uint32_t ph = (uint32_t)cu.now * (uint32_t)(20 + v[0] * 6) * 1000u;
        int amp = (h / 2 - 1) * (10 + (int)v[1]) / 110;
        for (x = 0; x < w; x++) {
            int yy = yb - h / 2 - (osc_sine(ph + (uint32_t)x * (e == CFX_PHASER ? 60000000u : 28000000u)) * amp) / 32768;
            if (px >= 0)
                fb_line(x0 + px, py, x0 + x, yy, x & 1 ? c : c2);
            px = x;
            py = yy;
        }
    }
}

/* FX: the chain as a row of tiles in its order (on: raised, off: dim), the sound running along it, the selected
 * effect named above and pictured below */
static void draw_fx(void)
{
    uint32_t sel = cu.fx_pos % CFX_N, e = cs.fx.order[sel] % CFX_N, i;
    int x0 = 8, y0 = Y_VIEW + 58, tw = 34, gap = 4, run = 6 * tw + 5 * gap;
    char sub[24];
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    str_cpy(sub, e == CFX_FILTER ? CFX_FTYPE[cs.fx.v[e][0] % 3u] : e == CFX_REVERB ? CFX_RTYPE[cs.fx.v[e][0] % 3u] : "",
            sizeof sub);
    if (sub[0])
        str_cpy(sub + str_len(sub), "  ", 3);
    str_cpy(sub + str_len(sub), cfx_is_on(e) ? "on" : "off", 4);
    draw_title(CFX_NAME[e], sub);
    fb_hline(x0, y0 + 13, run, FL_BG3);          /* the signal's way, a dot running along it */
    {
        int d = (int)((cu.now / 10u) % (uint32_t)run);
        fb_rect(x0 + d, y0 + 12, 2, 3, C_ACC(1));
    }
    for (i = 0; i < CFX_N; i++) {
        uint32_t id = cs.fx.order[i] % CFX_N;
        int x = x0 + (int)i * (tw + gap), on = cfx_is_on(id);
        fb_rbox(x, y0, tw, 26, 2, on ? C_ACC(2) : cf_panel(1));
        if (i == sel)
            fb_rframe(x, y0, tw, 26, C_ACC(1));
        fb_text_c(&CF_FONT_UI, x + tw / 2, y0 + 3, CFX_SHORT[id], on ? FL_INK : FL_INK3, 1);
        fb_rect(x + tw / 2 - 3, y0 + 19, 6, 2, on ? C_ACC(1) : FL_BG3);
    }
    fb_rect(x0 + (int)sel * (tw + gap) + tw / 2 - 1, y0 + 29, 3, 2, C_ACC(1));   /* (under the selected one) */
    draw_fx_graph(e, x0, Y_VIEW + 122, run, 24);
    {
        static const char *const H[4] = {"SELECT", "pick", "ALGO", "move"};
        draw_hints(H, 2);
    }
}

/* ------------------------------------------------------------------ HOME --- */
static int str_has(const char *t, char c) { while (*t) if (*t++ == c) return 1; return 0; }
static uint8_t home_key_mark(int n)               /* the key's notes on a keyboard: the tonic, then the scale */
{
    int i, pc = (n - (int)cs.chord.tonic + 120) % 12, sz = cf_scale_size(cs.chord.scale);
    if (!pc)
        return C_PURPLE;
    if (cs.chord.quantize == CF_Q_OFF)
        return 0;
    for (i = 0; i < sz; i++)
        if (cf_scale_step(cs.chord.scale, i) % 12 == pc)
            return C_ACC(1);
    return 0;
}
/* HOME: the chord that sounds, its root big, what follows it at its shoulder, the scale degree in yellow, its notes
 * under it; with nothing sounding, the notes of the key on one octave */
static void draw_home(void)
{
    static char notes[40];
    static uint32_t live_ms;
    char b[20], r[4], a[4];
    int x = X_L, i, n;
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    name_update();
    if (cu_name_live) {
        const cf_chord_out_t *o = &cf_sn.out;
        int seq = !(o->sounding && o->n);
        const uint8_t *nt = seq ? cf_sn.sq_dnote : o->note;
        n = seq ? cf_sn.sq_dn : o->n;
        live_ms = cu.now ? cu.now : 1u;
        notes[0] = 0;
        for (i = 0; i < n && str_len(notes) < 28u; i++) {
            cf_pc_name(nt[i] % 12, &cu_spell, a);
            if (i)
                str_cpy(notes + str_len(notes), " ", 2);
            str_cpy(notes + str_len(notes), a, 4);
            kint(notes + str_len(notes), nt[i] / 12 - 1, 0);
        }
    }
    if (cu_name[0] && live_ms && cu.now - live_ms < 1500u) {   /* (it stays a moment after the hands let go) */
        uint8_t ink = cu_name_live ? FL_INK : FL_INK2;
        n = cu_name_single ? (int)str_len(cu_name) : 1 + (cu_name[1] == '#' || cu_name[1] == 'b');
        str_cpy(r, cu_name, (uint32_t)(n < 3 ? n : 3) + 1u);
        fb_signs(cu_name_single ? cu_name : r, b, sizeof b);
        x += fb_text(&CF_FONT_UI, x, Y_VIEW + 34, b, ink, cu_name_single && n > 5 ? 2 : 3) + 3;
        if (!cu_name_single && cu_name[n]) {
            fb_signs(cu_name + n, b, sizeof b);
            x += fb_text(&CF_FONT_UI, x, Y_VIEW + 28, b, ink, 2) + 5;
        }
        if (cu_name_sub[0]) {
            fb_signs(cu_name_sub, b, sizeof b);
            fb_text(&CF_FONT_UI, x, Y_VIEW + 28, b, C_ACC(0), 2);
        }
        fb_text(&CF_FONT_UI, X_L, Y_VIEW + 84, notes, FL_INK2, 1);
        if (cu_name_single && cu_name_live && !str_has(notes, ' '))
            fb_text(&CF_FONT_UI, X_L + fb_text_w(&CF_FONT_UI, notes, 1), Y_VIEW + 84, " \x86 one key alone", FL_INK2, 1);
    } else {
        fb_text(&CF_FONT_UI, X_L, Y_VIEW + 22, cs.chord.quantize != CF_Q_OFF ? "notes of the key" : "every note, no key",
                C_SEC(1), 1);
        draw_piano(X_L, Y_VIEW + 42, 60, 1, 19, 70, home_key_mark);
        for (i = 0; i < 12; i++)
            if (CV_WI[i] >= 0) {
                b[0] = "C.D.EF.G.A.B"[i];
                b[1] = 0;
                fb_text_c(&CF_FONT_UI, piano_cx(X_L, 60, 19, 60 + i), Y_VIEW + 96, b, FL_BG, 1);
            }
    }
    if (cs.chord.octave) {
        str_cpy(b, "OCT ", sizeof b);
        b[4] = cs.chord.octave > 0 ? '+' : '-';
        b[5] = (char)('0' + (cs.chord.octave > 0 ? cs.chord.octave : -cs.chord.octave));
        b[6] = 0;
        fb_text_r(&CF_FONT_UI, X_R, Y_VIEW + 22, b, C_ACC(1), 1);
    }
}

/* ------------------------------------------------------- the other screens --- */
static void draw_title(const char *t, const char *note)   /* a head with no pages (cf_views.c) */
{
    draw_head(t);
    draw_head_note(note);
}
/* the picture of a paged screen, sliding in after a turn (cv_slide), clipped under the head */
static void draw_view(void (*view)(int))
{
    fb_clip(0, VIEW_Y - 8, FB_W, Y_VIEW + H_VIEW);
    view(12 + cv_slide());
    fb_clip(0, Y_VIEW, FB_W, Y_VIEW + H_VIEW);
}

/* SEL: the chord button's chord on the pitch-class clock, the bass degree marked */
static void draw_sel(void)
{
    const cf_form_t *f = sel_form();
    char lab[8], b[24];
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    if (cf_is_off(&cs.chord, cu.sel_btn)) {
        draw_title("HOLD", "Holds notes after you let go");
    } else {                                     /* the button as its key shows it; its chord in words */
        cf_form_label(f, lab);
        str_cpy(b, cf_type_name(f->type), sizeof b);
        if (f->add) {
            str_cpy(b + str_len(b), " + ", 4);
            str_cpy(b + str_len(b), cf_adds_name(cf_adds_index(f->add)), 10);
        }
        draw_title(lab, b);
    }
    draw_view(view_sel);
    draw_sel_pointer();
    {
        static const char *const H[2] = {"SELECT", "button"};
        draw_hints(H, 1);
    }
}

/* ENV: the envelope's shape, drawn over the plant */
static void draw_env(void)
{
    static const char *const TGT[4] = {"Chord + bass", "Chord", "Bass", "Layer"};
    int a = cf_env_get(env_part(), 0), d = cf_env_get(env_part(), 1), sl = cf_env_get(env_part(), 2);
    int r = cf_env_get(env_part(), 3), x0 = 16, yb = Y_VIEW + H_VIEW - 14, yt = Y_VIEW + 60;
    int xa = x0 + 8 + a * 44 / 99, xd = xa + 8 + d * 44 / 99, xs = xd + 40, xr = xs + 8 + r * 50 / 99;
    int ys = yb - (yb - yt) * sl / 99;
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    draw_head(TGT[cu.env_tgt % 4u]);
    draw_pager((int)(cu.env_tgt % 4u), 4, 1, 0);
    fb_hline(x0, yb, 210, FL_BG3);
    fb_line(x0, yb, xa, yt, C_ACC(1));
    fb_line(xa, yt, xd, ys, C_ACC(1));
    fb_line(xd, ys, xs, ys, C_ACC(1));
    fb_line(xs, ys, xr, yb, C_ACC(1));
    fb_rbox(xa - 2, yt - 2, 5, 5, 1, C_KNOB(0));   /* (each point its knob's colour) */
    fb_rbox(xd - 2, ys - 2, 5, 5, 1, C_KNOB(1));
    fb_rbox(xs - 2, ys - 2, 5, 5, 1, C_KNOB(2));
    fb_rbox(xr - 2, yb - 2, 5, 5, 1, C_KNOB(3));
    {
        static const char *const H[2] = {"SELECT", "sound"};   /* (chord + bass, chord, bass, the LAYER) */
        draw_hints(H, 1);
    }
}

/* EDIT: the sound, the section and its page; FM: the six operators, the carriers below */
static void draw_edit(void)
{
    uint32_t part = cu.edit_part, np = cfe_npages(part, cu.edit_sec);
    char t[24];
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    /* the title: the section (FM: "OP 1", its page's name by the pager), or the VA's page ("OSC 1", its second page
     * the same name). The sound edited: in the top bar, after SOUND (cf_ui_draw) */
    if (cfe_fm6(part)) {
        const char *k = cfe_key_name(part, cu.edit_sec);
        static const char *const FMSEC[2] = {"Pitch", "Voice"};
        if (cu.edit_sec < 6u) {
            str_cpy(t, "OP ", sizeof t);
            t[3] = k[2];
            t[4] = 0;
        } else {
            str_cpy(t, FMSEC[(cu.edit_sec - 6u) & 1u], sizeof t);
        }
        draw_head(t);
        {                                        /* the page's name, without the title's word ("Pitch Rate": Rate) */
            const char *pn = cfe_page_title(part, cu.edit_sec, cu.page[SCR_EDIT]);
            uint32_t n = str_len(t), i;
            for (i = 0; i < n && pn[i] == t[i]; i++)
                ;
            if (i == n && (!pn[n] || pn[n] == ' '))
                pn += pn[n] ? n + 1u : n;
            draw_pager(cu.page[SCR_EDIT], (int)np, 0, pn);
        }
    } else {
        uint32_t n;
        str_cpy(t, cfe_page_title(part, cu.edit_sec, cu.page[SCR_EDIT]), sizeof t);
        n = str_len(t);
        if (n && t[n - 1] == '+')
            t[n - 1] = 0;
        draw_head(t);
        draw_pager(cu.page[SCR_EDIT], (int)np, 0, 0);
#if FELUCCA_VA
        if (cfe_va(part))
            draw_view(view_va);
#endif
    }
    if (cfe_fm6(part))
        draw_view(view_fm);
    {
        static const char *const H[4] = {"SELECT", "page", "KEYS", "section"};
        draw_hints(H, 2);
    }
}

static void draw_generic(void)
{
    static const char *const PG_GLO[GLO_NPAGE] = {"Interface", "Display", "MIDI", "OTG & BLE", "Channels", "Play", "Reset"};
    fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    switch (cu.scr) {
    case SCR_GLO: {
        static const char *const H[2] = {"SELECT", "page"};
        static void (*const V[GLO_NPAGE])(int) = {view_face, view_display, view_midi, view_usb, view_midi, view_play, view_reset}; /* (MIDI and
                                                                                               * Channels: one picture) */
        uint32_t p = cu.page[SCR_GLO] % GLO_NPAGE;
        draw_head(PG_GLO[p]);
        draw_pager((int)p, GLO_NPAGE, 1, 0);
        draw_view(V[p]);
        if (p == GLO_OTG) {
            static const char *const BT_H[4] = {"SAVE", "hold", "SELECT", "page"};
            draw_hints(BT_H, 2);
        } else draw_hints(H, 1);
        break;
    }
    case SCR_BASS: {
        char b[16], a[4];
        int i;
        b[0] = 0;
        for (i = 0; i < cf_sn.nb && i < 2; i++) {   /* the bass's notes now, "C2  C3" */
            cf_pc_name(cf_sn.bass[i] % 12u, &cu_spell, a);
            str_cpy(b + str_len(b), a, 4);
            kint(b + str_len(b), cf_sn.bass[i] / 12 - 1, 0);
            if (i + 1 < cf_sn.nb)
                str_cpy(b + str_len(b), "  ", 3);
        }
        draw_title(cf_snd[CF_PART_BASS].name, b);
        draw_view(view_bass);
        break;
    }
    case SCR_SEQ: {
        char b[12], s2[8];
        kint(b, cs.bpm, " BPM");
        kint(s2, cs.beats, 0);
        str_cpy(s2 + str_len(s2), cs.beats == 6 ? "/8" : "/4", 4);
        draw_title(b, s2);
        /* where SEQ goes from here (0.6: the SEQUENCER or the rhythm machine): two cards under the head (rc6) */
        dm_draw_carousel();
        {
            static const char *const H[2] = {"PLAY", "start"};   /* (the click sounds only while the beat runs) */
            static const char *const H2[2] = {"PLAY", "stop"};
            draw_hints(cf_sn.running ? H2 : H, 1);
        }
        break;
    }
    case SCR_ARP: {                              /* the mode; Pattern and Feel; the pattern pictured */
        static const char *const PG[2] = {"Pattern", "Feel"};
        static const char *const H[2] = {"SELECT", "page"};
        draw_head(CF_ARP_NAME[cs.arp.mode % CF_ARP_NMODES]);
        draw_pager(cu.page[SCR_ARP] & 1, 2, 1, PG[cu.page[SCR_ARP] & 1]);
        fb_text_r(&CF_FONT_UI, X_R, HEAD_LINE, cu.arp_on ? (cf_grid_shown() ? "on the beat" : "on") : "off",
                  cu.arp_on ? C_SEC(1) : FL_INK3, 1);
        draw_view(view_arp);
        draw_hints(H, 1);
        break;
    }
    case SCR_SAVE: {                             /* the name being given, its letter under edit; Chord / Bass / Layer */
        static const char *const PG[3] = {"Chord", "Bass", "Layer"};
        static const char *const H[4] = {"SELECT", "part", "SAVE", "hold"};
        uint32_t part = cf_save_part();
        char pre[13];
        draw_head(cu.save_name[0] ? cu.save_name : " ");
        str_cpy(pre, cu.save_name, (uint32_t)cu.save_cur + 1u);
        fb_rect(X_L + fb_text_w(&CF_FONT_UI, pre, 2), HEAD_Y + 26, 13, 2, C_ACC(0));   /* (under the letter K3 sets) */
        draw_pager((int)part, 3, 1, PG[part]);
        if (cu.edited[part])
            fb_text_r(&CF_FONT_UI, X_R, HEAD_LINE, "edited", C_ACC(1), 1);
        draw_view(view_save);
        draw_hints(H, 2);
        break;
    }
    default: break;
    }
}

/* ---------------------------------------------------------------- popups --- */
static void draw_pop_sound(uint32_t part)
{
    int x = 16, y = Y_VIEW + 26, w = 208, h = 94, i;
    uint32_t n = cf_snd_count(part), pos = cf_snd_pos(part);
    char a[4], b[4], t[12];
    draw_panel(x, y, w, h);
    fb_text(&CF_FONT_UI, x + 8, y + 5, part == 2u ? "LAYER SOUND" : part ? "BASS SOUND" : "CHORD SOUND", C_ACC(0), 1);
    snd_num(pos, a);
    snd_num(n ? n - 1u : 0u, b);
    str_cpy(t, a, sizeof t);
    str_cpy(t + 3, " / ", 4);
    str_cpy(t + 6, b, 4);
    fb_text_r(&CF_FONT_UI, x + w - 8, y + 5, t, FL_INK2, 1);
    for (i = -2; i <= 2; i++) {
        uint32_t idx = n ? (pos + n * 2u + (uint32_t)(i + 2) - 2u) % n : 0u, e, pp;
        char nm[13], num[4];
        int yy = y + 22 + (i + 2) * 14;
        cf_snd_at(part, idx, &e, &pp);
        pool_name(e, pp, nm);
        snd_num(idx, num);
        if (!i)
            fb_rbox(x + 4, yy, w - 8, 14, 2, C_ACC(2));
        if (i && idx == 0u)                      /* the row starts again here */
            fb_hline(x + 8, yy - 2, w - 16, C_ACC(3));
        fb_text(&CF_FONT_UI, x + 8, yy, num, i ? FL_INK3 : FL_INK2, 1);
        fb_text(&CF_FONT_UI, x + 38, yy, cf_engine_name(e), i ? FL_INK3 : C_SEC(0), 1);
        fb_text(&CF_FONT_UI, x + 64, yy, nm, i ? FL_INK2 : FL_INK, 1);
    }
}

static void draw_pop_algo(void)
{
    int x = 14, y = Y_VIEW + 36, w = 212, h = 80, k;
    draw_panel(x, y, w, h);
    fb_text(&CF_FONT_UI, x + 8, y + 5, "CHORD ALGORITHM", C_ACC(0), 1);
    fb_text_r(&CF_FONT_UI, x + w - 8, y + 5, ALG_NAME[cs.chord.algo], FL_INK, 1);
    /* the keyboard in small: chord buttons in the accent, roots in grey */
    for (k = 0; k < CF_NKEYS; k++) {
        int kx, ky, kw, kh, role = cf_key_role(cs.chord.algo, k, 0);
        key_box(k, &kx, &ky, &kw, &kh);
        kx = x + 15 + kx * 3 / 4;
        ky = y + 30 + (ky - Y_KEYS) * 3 / 4;
        fb_rbox(kx, ky, kw * 3 / 4, kh * 3 / 4, 1, role == CF_ROLE_BUTTON ? C_ACC(1) : FL_BG3);
    }
    fb_text(&CF_FONT_UI, x + 8, y + h - 18, cs.chord.algo & 1 ? "buttons latch" : "hold the buttons", FL_INK2, 1);
}

static void draw_popup(void)
{
    if (cu.pop != POP_NONE && cu.scr == SCR_HOME)
        fb_rect(0, Y_VIEW, FB_W, H_VIEW, FL_BG);
    switch (cu.pop) {
    case POP_SOUND_CHORD: draw_pop_sound(CF_PART_CHORD); break;
    case POP_SOUND_BASS: draw_pop_sound(CF_PART_BASS); break;
    case POP_SOUND_LAYER: draw_pop_sound(CF_PART_LAYER); break;
    case POP_ALGO: draw_pop_algo(); break;
    case POP_OCTAVE: {
        char b[12];
        draw_panel(60, Y_VIEW + 52, 120, 44);
        str_cpy(b, "OCT ", 12);
        b[4] = cs.chord.octave > 0 ? '+' : cs.chord.octave < 0 ? '-' : ' ';
        b[5] = (char)('0' + (cs.chord.octave < 0 ? -cs.chord.octave : cs.chord.octave));
        b[6] = 0;
        fb_text_c(&CF_FONT_UI, 120, Y_VIEW + 59, b, FL_INK, 2);
        break;
    }
    case POP_MSG: {                              /* one line, or two (a '\n'); a button's name as a chip */
        char a[64];
        int i;
        str_cpy(a, cu.msg, sizeof a);
        for (i = 0; a[i] && a[i] != '\n'; i++)
            ;
        if (a[i]) {
            a[i] = 0;
            draw_panel(14, Y_VIEW + 50, 212, 48);
            draw_chip_text_c(Y_VIEW + 59, a, FL_INK);
            draw_chip_text_c(Y_VIEW + 75, a + i + 1, FL_INK);
        } else {
            draw_panel(20, Y_VIEW + 56, 200, 36);
            draw_chip_text_c(Y_VIEW + 67, a, FL_INK);
        }
        break;
    }
    default: break;
    }
}

#include "cf_p3v.c"                             /* (the P3 interface's pictures: dendelion) */

/* -------------------------------------------------------------- the frame --- */
static int cf_intro_draw(uint32_t dt);
/* the ring round the picture: what the time is doing here */
static void draw_time(void)
{
    const sq_pat_t *p = &sq_st.pat[(cf_sn.sq_on ? cf_sn.sq_pat : squ.pat) % SQ_NPAT];
    int bt = cf_sn.sq_bt ? (int)(cf_sn.sq_t * 256u / cf_sn.sq_bt) : 0, seq = sq_screen(cu.scr);
    ring_span(0, 960, FL_BG);
    if (seq && squ.sel_down && !squ.cpy) {       /* SEL held: the seconds left, emptying */
        uint32_t t = cu.now - squ.sel_down;
        draw_ring(1, 0, t >= SQ_CLEAR_MS ? 0 : 256 - (int)(t * 256u / SQ_CLEAR_MS), C_RED);
    } else if (cf_sn.sq_on && cf_sn.sq_rec != 0xFFu && cf_sn.sq_cin) {   /* the count-in, a beat a piece */
        draw_ring(cs.beats, 0, cs.beats * 256 - (int)cf_sn.sq_cin * 256 / 96, C_ACC(0));
    } else if (cf_sn.sq_on && cf_sn.sq_rec != 0xFFu) {   /* a take: its bars */
        int n = sqk.on ? (int)sqk.lim : (int)sq_len(p);
        draw_ring(n, 0, ((int)cf_sn.sq_n % n) * 256 + bt, C_RED);
    } else if (cf_sn.sq_on && !cf_sn.dm_on) {    /* a pattern or the song plays: the pattern's bars */
        int n = (int)sq_len(p);
        draw_ring(n, 0, ((int)cf_sn.sq_n % (n ? n : 1)) * 256 + bt, C_SEC(1));
    } else if (cf_sn.running) {                  /* the beat alone (the metronome, a rhythm): its beats */
        uint32_t len = cs.bpm ? 60000u / cs.bpm : 600u, t = cf_sn.now_ms - cf_sn.beat_ms;
        draw_ring(cs.beats, 0, ((cf_sn.beat + cs.beats - 1) % cs.beats) * 256 + (int)(t >= len ? 255u : t * 256u / len),
                  C_ACC(0));
    } else if (cu.scr == SCR_SQED) {             /* it stands, a track open: the bar the frame is in */
        int n = (int)sq_len(p), b = (int)squ.bar;
        n = b >= n ? b + 1 : n;
        draw_ring(n, b, (b + 1) * 256, C_ACC(1));
    } else if (cu.scr == SCR_SQ && squ.pat < SQ_NPAT) {
        draw_ring((int)sq_len(p), 0, -1, 0);
    } else if (cu.scr == SCR_SQ) {               /* the song: a piece a block, the one picked lit */
        int n = sq_st.song.n;
        if (n)
            draw_ring(n, squ.slot, (squ.slot + 1) * 256, C_ACC(1));
    } else if (cu.scr == SCR_SEQ || cu.scr == SCR_DRUM) {
        draw_ring(cs.beats, 0, -1, 0);
    }
}
static void cf_ui_draw(void)
{
    char top[24];
    CFU_MARK(CFU_DRAW);
    fb_unclip();
    if (cf_intro_draw(cu.frame_dt)) {
        CFU_MARK(CFU_IDLE);
        return;
    }
    if (!cu.upd_left && p3_page()) {
        cf_present();
        CFU_MARK(CFU_IDLE);
        return;
    }
    if (cu.scr == SCR_HOME) {
        /* the sound at the left; the layout's name with a padlock for the Lock ones, and the key, at the right. What
         * plays (a pattern, the song, a rhythm, a take) and the arpeggiator are chips on the line under them */
        const char *an = cs.chord.algo == CF_ALG_ORCHID ? "Orchid" : cs.chord.algo >= CF_ALG_SIDE ? "Side" : "Top";
        int lk = cs.chord.algo == CF_ALG_TOP_LOCK || cs.chord.algo == CF_ALG_SIDE_LOCK, xr = 207;
        char k2[8];
        draw_topbar("", 0);
        if (cs.chord.quantize != CF_Q_OFF) {
            kpc(k2, cs.chord.tonic);
            str_cpy(top, k2, sizeof top);
            str_cpy(top + str_len(top), " ", 2);
            str_cpy(top + str_len(top), CF_SCALES[cs.chord.scale].shrt, 8);
        } else {
            str_cpy(top, "CHROM", sizeof top);
        }
        {
            char sg[24];
            fb_signs(top, sg, sizeof sg);
            xr -= fb_text_w(&CF_FONT_UI, sg, 1);
            fb_text(&CF_FONT_UI, xr, Y_TOP + 1, sg, C_ACC(0), 1);
        }
        xr -= 6;
        if (lk) {
            xr -= 8;
            draw_lock(xr, Y_TOP + 3, FL_INK3);
            xr -= 3;
        }
        fb_text_r(&CF_FONT_UI, xr, Y_TOP + 1, an, FL_INK3, 1);
        draw_top_sound(CF_PART_CHORD, xr - fb_text_w(&CF_FONT_UI, an, 1) - 5);
        (void)top;
    } else {
        draw_topbar(cu.scr == SCR_SQED ? (squ.trk == SQ_DRUMS ? "DRUMS" : squ.trk == SQ_BASS ? "BASS" :
                                          squ.trk == SQ_LAYER ? "LAYER" : "CHORDS") :
                    SCR_NAME[cu.scr], 0);
        if (cu.scr == SCR_EDIT)                  /* the sound edited, after SOUND */
            fb_text(&CF_FONT_UI, X_L + fb_text_w(&CF_FONT_UI, SCR_NAME[cu.scr], 1) + 7, Y_TOP + 1,
                    cf_snd[cu.edit_part].name, FL_INK3, 1);
    }
    cu_hints = 0;                                /* (the screen names its hints while it draws: draw_hints) */
    fb_clip(0, Y_VIEW, FB_W, Y_VIEW + H_VIEW);
    if (cu.scr == SCR_HOME) {
        char b[24];
        uint32_t kind = dm_plaque(b, sizeof b);
        int x = X_R;
        draw_home();
        if (kind != DMP_NONE)
            x = dm_plaque_chip_at(x, Y_VIEW + 1, b, kind) - 4;
        if (cu.arp_on) {                         /* the arpeggiator plays */
            x -= 27;
            fb_rbox(x, Y_VIEW + 2, 27, 12, 2, C_ACC(1));
            fb_text(&CF_FONT_UI, x + 3, Y_VIEW + 1, "ARP", FL_BG, 1);
        }
    }
    else if (cu.scr == SCR_SEL)
        draw_sel();
    else if (cu.scr == SCR_ENV)
        draw_env();
    else if (cu.scr == SCR_EDIT)
        draw_edit();
    else if (cu.scr == SCR_FX)
        draw_fx();
    else if (sq_screen(cu.scr))
        draw_seq();
    else if (cu.scr == SCR_DRUM)
        draw_drum();
    else
        draw_generic();
    draw_popup();
    fb_unclip();
    if (cu.scr == SCR_SQED) {                    /* the open track and its sound (PRESETS turns it) */
        const char *tn = squ.trk == SQ_DRUMS ? "DRUMS" : squ.trk == SQ_BASS ? "BASS" : squ.trk == SQ_LAYER ? "LAYER" :
                         "CHORDS";
        const char *sn = squ.trk == SQ_DRUMS ? sq_kit_name(sq_cur()) : cf_snd[squ.trk == SQ_LAYER ? CF_PART_LAYER :
                         squ.trk == SQ_BASS ? CF_PART_BASS : CF_PART_CHORD].name;
        int x = X_L + fb_text_w(&CF_FONT_UI, tn, 1) + 7;
        fb_text(&CF_FONT_UI, x, Y_TOP + 1, sn, FL_INK3, 1);
        if (!dm_plaque_top())                    /* (a rhythm plays, a take: the plaque instead, cf_dmv.c) */
            draw_top_hints(x + fb_text_w(&CF_FONT_UI, sn, 1));
    } else if (cu.scr != SCR_HOME && !dm_plaque_top())   /* (the plaque in the PLAY hint's place: cf_dmv.c) */
        draw_top_hints(X_L + fb_text_w(&CF_FONT_UI, SCR_NAME[cu.scr], 1) +
                       (cu.scr == SCR_EDIT ? 7 + fb_text_w(&CF_FONT_UI, cf_snd[cu.edit_part].name, 1) : 0));
    if (cu.upd_left) {                           /* the update gesture: a countdown over everything */
        char b[2];
        b[0] = (char)('0' + cu.upd_left % 10u);
        b[1] = 0;
        fb_fill(FL_BG);
        fb_text_c(&CF_FONT_UI, 120, 74, b, C_ACC(0), 4);
        fb_text_c(&CF_FONT_UI, 120, 140, cu.upd_stub ? "update mode" : "USB boot", FL_INK, 1);
        fb_text_c(&CF_FONT_UI, 120, 156, "let go to cancel", FL_INK2, 1);
        cf_present();
        CFU_MARK(CFU_IDLE);
        return;
    }
    fb_rect(0, Y_VIEW + H_VIEW, FB_W, Y_KEYS - Y_VIEW - H_VIEW, FL_BG);   /* the gap over the keys: the intro's plant
                                                  * (cf_splash.c, 4 px lower) left its stem's foot there, and no
                                                  * screen draws it (the owner saw it over the m6 key, 2026-10-19) */
    draw_keys();
    draw_knobs();
    draw_time();
    cf_present();
    CFU_MARK(CFU_IDLE);
}
