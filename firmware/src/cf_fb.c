/* SPDX-License-Identifier: GPL-3.0-only
 * CoralFlower: the screen as an indexed framebuffer.
 *
 * 240 x 240 bytes, one palette index a pixel, in the POOL room gfx.c's canvas had (the two are never used at the
 * same time: gfx.c draws only the crash, update and SAFE MODE screens, after which CoralFlower's UI does not run).
 * Every frame the screens draw the whole picture; cf_present() hashes it in 16 x 16 tiles and sends only the tiles
 * that changed, as RGB565 through two DMA buffers (one converts while the other goes out). The panel's SPI link
 * moves a full screen in ~77 ms; the plant animates its own region and the rest costs nothing while it stays still.
 * A palette change (a colour theme) resends everything.
 *
 * Drawing: rectangles, lines, pixel-font text at 1x or 2x, and the flora canvas blown up 2x. No blending: the
 * look is pixel art. Included after gfx.c (its canvas), lcd.c and flora.
 */
#include "cf_fonts.h"
#include "p3_fonts.h"

#define FB_W 240
#define FB_H 240
#define FB_TS 16
#define FB_TX (FB_W / FB_TS)
#define FB_TY (FB_H / FB_TS)
#define FB_PAL 256                                /* 0..63 the colours, the rest blends of two of them (fb_mix) */
#define FB_BASE 64

_Static_assert(sizeof(cv_px) >= FB_W * FB_H, "cf_fb: the framebuffer lives in gfx.c's canvas (CV_ROWS 120)");
#define fb ((uint8_t *)cv_px)

static uint16_t fb_lut[FB_PAL] __attribute__((section(".pool")));                  /* index -> RGB565, byte-swapped as the panel takes it */
static uint32_t fb_hash[FB_TX * FB_TY];
#define FB_RUN 8                                  /* tiles a blit sends at most: a full row goes as 8 + 7 (0.7.2-rc41:
                                                   * half the buffers, 7 KB of the pool for Bluetooth's) */
static uint16_t fb_dma[2][FB_RUN * FB_TS * FB_TS] __attribute__((section(".pool")));
static uint8_t fb_full = 1;                       /* resend every tile at the next present */
/* the blends: the smooth type's edges, two steps between an ink and what is under it. Each pair gets a palette entry the
 * first time it is drawn and keeps it; when the entries run out the table starts again with the next frame */
static uint32_t fb_rgb[FB_PAL] __attribute__((section(".pool")));
static uint32_t fb_mkey[FB_PAL] __attribute__((section(".pool")));
static uint16_t fb_nmix = FB_BASE;
static uint8_t fb_mix_full;
static uint32_t fb_tiles_sent;                    /* diagnostics: tiles sent since power-on */
static int16_t fb_cx0, fb_cy0, fb_cx1 = FB_W, fb_cy1 = FB_H;   /* the clip rectangle */

#include "cf_render_diag.h"
#ifndef CF_PUMP
#define CF_PUMP() ((void)0)                       /* the keys read between tile rows (cf_ui.c) */
#endif

static uint16_t fb_565(uint32_t c)
{
    uint32_t v = ((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu);
    return (uint16_t)(((v >> 8) & 0xFFu) | ((v & 0xFFu) << 8));
}
static void fb_mix_reset(void)
{
    uint32_t i;
    for (i = FB_BASE; i < FB_PAL; i++)
        fb_mkey[i] = 0;
    fb_nmix = FB_BASE;
    fb_mix_full = 0;
    fb_full = 1;                                  /* (the same index may be another colour now) */
}
static void fb_palette(const uint32_t *rgb, uint32_t n)
{
    uint32_t i, ch = 0;
    for (i = 0; i < n && i < FB_BASE; i++) {
        ch |= fb_rgb[i] ^ rgb[i];
        fb_rgb[i] = rgb[i];
        fb_lut[i] = fb_565(rgb[i]);
    }
    if (ch || fb_nmix < FB_BASE)
        fb_mix_reset();
}
/* the palette entry of ink c over colour b at level lv (1: a third, 2: two thirds) */
static uint8_t fb_mix(uint8_t b, uint8_t c, uint32_t lv)
{
    uint32_t key = 0x40000u | lv << 16 | (uint32_t)b << 8 | c, k = FB_BASE + (key * 2654435761u >> 24) % (FB_PAL - FB_BASE), i;
    if (b == c)
        return c;
    for (i = 0; i < FB_PAL - FB_BASE; i++) {
        if (fb_mkey[k] == key)
            return (uint8_t)k;
        if (!fb_mkey[k])
            break;
        k = k + 1u < FB_PAL ? k + 1u : FB_BASE;
    }
    if (fb_nmix >= FB_PAL - 8u) {                 /* (a few entries stay free, so a search ends soon) */
        fb_mix_full = 1;
        return lv > 1u ? c : b;
    }
    fb_nmix++;
    fb_mkey[k] = key;
    {
        uint32_t x = fb_rgb[b], y = fb_rgb[c], o = 0, s;
        for (s = 0; s < 24u; s += 8u)
            o |= (((x >> s) & 255u) * (3u - lv) + ((y >> s) & 255u) * lv) / 3u << s;
        fb_rgb[k] = o;
        fb_lut[k] = fb_565(o);
    }
    return (uint8_t)k;
}

static void fb_clip(int x0, int y0, int x1, int y1)
{
    fb_cx0 = (int16_t)(x0 < 0 ? 0 : x0);
    fb_cy0 = (int16_t)(y0 < 0 ? 0 : y0);
    fb_cx1 = (int16_t)(x1 > FB_W ? FB_W : x1);
    fb_cy1 = (int16_t)(y1 > FB_H ? FB_H : y1);
}
static void fb_unclip(void) { fb_clip(0, 0, FB_W, FB_H); }

static inline void fb_pset(int x, int y, uint8_t c)
{
    if (x >= fb_cx0 && x < fb_cx1 && y >= fb_cy0 && y < fb_cy1)
        fb[y * FB_W + x] = c;
}

static void fb_rect(int x, int y, int w, int h, uint8_t c)
{
    int x1 = x + w, y1 = y + h, i, j;
    if (x < fb_cx0)
        x = fb_cx0;
    if (y < fb_cy0)
        y = fb_cy0;
    if (x1 > fb_cx1)
        x1 = fb_cx1;
    if (y1 > fb_cy1)
        y1 = fb_cy1;
    for (j = y; j < y1; j++) {
        uint8_t *p = fb + j * FB_W;
        for (i = x; i < x1; i++)
            p[i] = c;
    }
}
static void fb_fill(uint8_t c) { fb_rect(0, 0, FB_W, FB_H, c); }
static void fb_hline(int x, int y, int w, uint8_t c) { fb_rect(x, y, w, 1, c); }
static void fb_vline(int x, int y, int h, uint8_t c) { fb_rect(x, y, 1, h, c); }
static void fb_frame(int x, int y, int w, int h, uint8_t c)
{
    fb_hline(x, y, w, c);
    fb_hline(x, y + h - 1, w, c);
    fb_vline(x, y, h, c);
    fb_vline(x + w - 1, y, h, c);
}
/* a pixel-art rounded box: the corner pixels left out (r 1) or a 2-step corner (r 2) */
static void fb_rbox(int x, int y, int w, int h, int r, uint8_t c)
{
    if (r <= 0 || w < 4 || h < 4) {
        fb_rect(x, y, w, h, c);
        return;
    }
    fb_rect(x + r, y, w - 2 * r, h, c);
    fb_rect(x, y + r, r, h - 2 * r, c);
    fb_rect(x + w - r, y + r, r, h - 2 * r, c);
    if (r >= 2) {
        fb_rect(x + 1, y + 1, 1, 1, c);
        fb_rect(x + w - 2, y + 1, 1, 1, c);
        fb_rect(x + 1, y + h - 2, 1, 1, c);
        fb_rect(x + w - 2, y + h - 2, 1, 1, c);
    }
}
static void fb_rframe(int x, int y, int w, int h, uint8_t c)
{
    fb_hline(x + 1, y, w - 2, c);
    fb_hline(x + 1, y + h - 1, w - 2, c);
    fb_vline(x, y + 1, h - 2, c);
    fb_vline(x + w - 1, y + 1, h - 2, c);
}
static void fb_line(int x0, int y0, int x1, int y1, uint8_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        int e2 = 2 * e;                          /* (taken once: both steps test the same error) */
        fb_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        if (e2 >= dy) {
            e += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            e += dx;
            y0 += sy;
        }
    }
}
/* a checkered (50 %) rectangle: a dithered shade over what is there */
static void fb_checker(int x, int y, int w, int h, uint8_t c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x + ((j ^ x) & 1); i < x + w; i += 2)
            fb_pset(i, j, c);
}

/* three pixels in four of the area to c (a deeper dimming than fb_checker's half) */
static void fb_veil(int x, int y, int w, int h, uint8_t c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if ((i | j) & 1)
                fb_pset(i, j, c);
}

/* ------------------------------------------------------------------ text --- */
/* CoralFlower's two pixel faces are asked for as before; the UI face is drawn with dendelion's smooth ones: JetBrains
 * Mono at 1x (the same 7 px pitch, the same cell), Inter Tight at 2x, its big cut at 3x and 4x. The micro face stays */
static const p3_glyph_t *p3_glyph(const p3_font_t *f, uint8_t ch)
{
    return ch >= f->first && ch <= f->last && f->g[ch - f->first].adv ? &f->g[ch - f->first] : 0;
}
static const p3_font_t *p3_face(uint8_t ch, int s)
{
    return s >= 3 && p3_glyph(&P3_BIG, ch) ? &P3_BIG : s >= 2 ? &P3_TITLE : &P3_TEXT;
}
static int p3_draw(const p3_font_t *f, uint8_t ch, int x, int yb, uint8_t c)   /* yb: the baseline */
{
    const p3_glyph_t *g = p3_glyph(f, ch);
    const uint8_t *b;
    int i, j, rb;
    if (!g)
        return 0;
    b = f->bits + g->off;
    rb = (g->w + 3) >> 2;
    x += g->x;
    yb += g->y;
    for (j = 0; j < g->h; j++, b += rb) {
        uint8_t *p;
        if (yb + j < fb_cy0 || yb + j >= fb_cy1)
            continue;
        p = fb + (yb + j) * FB_W + x;
        for (i = 0; i < g->w; i++) {
            uint32_t v = (b[i >> 2] >> (6 - 2 * (i & 3))) & 3u;
            if (!v || x + i < fb_cx0 || x + i >= fb_cx1)
                continue;
            p[i] = v == 3u ? c : fb_mix(p[i], c, v);
        }
    }
    return g->adv;
}
static int fb_adv(const cf_font_t *f, uint8_t ch, int s)
{
    int a;
    if (f == &CF_FONT_UI) {
        const p3_glyph_t *g = p3_glyph(p3_face(ch, s), ch);
        return ch == ' ' && s >= 3 ? 12 : g ? g->adv : 0;
    }
    a = f->g[ch].adv;
    if (!a && ch >= 'a' && ch <= 'z')             /* the micro face has few lower-case letters */
        a = f->g[ch - 32].adv;
    return a * s;
}
static int fb_glyph(const cf_font_t *f, uint8_t ch, int x, int y, uint8_t c, int s)
{
    const cf_glyph_t *g;
    const uint8_t *b;
    int r, i;
    if (f == &CF_FONT_UI) {
        const p3_font_t *p = p3_face(ch, s);
        if (ch == ' ')
            return fb_adv(f, ch, s);
        return p3_draw(p, ch, x, y + 11 * s, c);
    }
    g = &f->g[ch];
    if (!g->adv && ch >= 'a' && ch <= 'z')
        g = &f->g[ch - 32];
    if (!g->adv)
        return 0;
    b = f->bits + g->off;
    for (r = 0; r < f->h; r++) {
        uint8_t row = b[r];
        for (i = 0; row; i++, row = (uint8_t)(row << 1))
            if (row & 0x80u)
                fb_rect(x + i * s, y + r * s, s, s, c);
    }
    return g->adv * s;
}
/* text at (x, y = the top of the font's cell); '#' and 'b' after a note letter can be drawn as sharp and flat signs
 * by passing them as 0x80 / 0x81. Returns the width */
static int fb_text(const cf_font_t *f, int x, int y, const char *s, uint8_t c, int scale)
{
    int x0 = x;
    while (*s)
        x += fb_glyph(f, (uint8_t)*s++, x, y, c, scale);
    return x - x0;
}
static int fb_text_w(const cf_font_t *f, const char *s, int scale)
{
    int w = 0;
    for (; *s; s++)
        w += fb_adv(f, (uint8_t)*s, scale);
    return w;
}
static int fb_text_c(const cf_font_t *f, int cx, int y, const char *s, uint8_t c, int scale)
{
    return fb_text(f, cx - fb_text_w(f, s, scale) / 2, y, s, c, scale);
}
static int fb_text_r(const cf_font_t *f, int xr, int y, const char *s, uint8_t c, int scale)
{
    return fb_text(f, xr - fb_text_w(f, s, scale), y, s, c, scale);
}
/* (CoralFlower's halo kept its text readable over the plant; here the ground is black) */
static int fb_text_halo(const cf_font_t *f, int x, int y, const char *s, uint8_t c, uint8_t halo, int scale)
{
    (void)halo;
    return fb_text(f, x, y, s, c, scale);
}

/* a note name with real sharp / flat signs ("F#" -> F + 0x80) into b (8 bytes) */
static void fb_signs(const char *in, char *b, uint32_t n)
{
    uint32_t k = 0;
    int i;
    for (i = 0; in[i] && k + 1 < n; i++) {
        char ch = in[i];
        if (i > 0 && ch == '#')
            ch = (char)0x80;
        else if (i > 0 && ch == 'b' && (in[i - 1] == 'b' || (in[i - 1] >= 'A' && in[i - 1] <= 'G')))
            ch = (char)0x81;
        b[k++] = ch;
    }
    b[k] = 0;
}

/* ------------------------------------------------------------- present --- */
static uint32_t fb_tile_hash(int tx, int ty)
{
    const uint8_t *p = fb + ty * FB_TS * FB_W + tx * FB_TS;
    uint32_t h = 2166136261u;
    int r, k;
    for (r = 0; r < FB_TS; r++, p += FB_W) {
        const uint8_t *q = p;
        for (k = 0; k < FB_TS; k += 4, q += 4) {
            uint32_t w = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
            /* (the rotation brings each word's high byte down: with the multiply alone a change there only ever
             * reached the hash's top byte, where two rows' changes could cancel, and a tile's right column was then
             * not sent: a stale line on the panel) */
            h = (h ^ w) * 16777619u;
            h = h << 13 | h >> 19;
        }
    }
    return h;
}

static void cf_present(void)
{
    int tx, ty, which = 0;
    CFR_COMPOSE_END();
    for (ty = 0; ty < FB_TY; ty++) {
        uint16_t dirty = 0;
#if CF_EVENT_DIAG
        uint16_t changed = 0;
#endif
        for (tx = 0; tx < FB_TX; tx++) {
            uint32_t h = fb_tile_hash(tx, ty);
#if CF_EVENT_DIAG
            /* Strictly inside HOME's flora: rows16..143. No keycap/popup
             * refresh counted as animation, and no second pixel-hash pass. */
            if (ty >= 1 && ty < 9 && h != fb_hash[ty * FB_TX + tx])
                changed |= (uint16_t)(1u << tx);
#endif
            if (fb_full || h != fb_hash[ty * FB_TX + tx]) {
                fb_hash[ty * FB_TX + tx] = h;
                dirty |= (uint16_t)(1u << tx);
            }
        }
        tx = 0;
        while (dirty && tx < FB_TX) {
            int t0, t1, x0, w, r, i;
            uint16_t *d;
            if (!((dirty >> tx) & 1u)) {
                tx++;
                continue;
            }
            t0 = tx;
            while (tx < FB_TX && ((dirty >> tx) & 1u) && tx - t0 < FB_RUN)
                tx++;
            t1 = tx;
            x0 = t0 * FB_TS;
            w = (t1 - t0) * FB_TS;
            d = fb_dma[which];
            which ^= 1;
            for (r = 0; r < FB_TS; r++) {
                const uint8_t *s = fb + (ty * FB_TS + r) * FB_W + x0;
                for (i = 0; i < w; i++)
                    *d++ = fb_lut[s[i]];
            }
            lcd_blit((uint32_t)x0, (uint32_t)(ty * FB_TS), (uint32_t)w, FB_TS, fb_dma[which ^ 1]);
#if CF_EVENT_DIAG
            if (changed & (((1u << (t1 - t0)) - 1u) << t0)) CFR_SUBMITTED();
#endif
            fb_tiles_sent += (uint32_t)(t1 - t0);
        }
        if (dirty)
            CF_PUMP();
    }
    fb_full = 0;
    if (fb_mix_full)
        fb_mix_reset();
    CFR_FRAME_END();
}
