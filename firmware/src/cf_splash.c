/* SPDX-License-Identifier: GPL-3.0-only
 * CoralFlower: the power-on splash. The name comes in while the ring fills. Played by main.c while it boots (IRQs still off: a busy-wait clock, the panel by polled DMA). SAFE MODE
 * shows its notice instead. Included after cf_screens.c. */

#define CF_SPLASH_MS 1400u

static void cf_splash_frame(uint32_t t)
{
    static const char *const NAME = "dendelion";
    int i, n = (int)str_len(NAME), shown = t < 150u ? 0 : 1 + (int)((t - 150u) / 60u), x;
    fb_fill(FL_BG);
    draw_ring(4, 0, (int)(t * 1024u / CF_SPLASH_MS), C_ACC(1));
    x = 120 - fb_text_w(&CF_FONT_UI, NAME, 2) / 2;
    for (i = 0; i < n; i++) {                    /* letter by letter, each one brightening */
        char ch[2] = {NAME[i], 0};
        int age = shown - 1 - i;                  /* (-1: not in yet) */
        if (age >= 0)
            fb_text(&CF_FONT_UI, x, 92, ch, age > 3 ? FL_INK : age > 1 ? C_ACC(1) : C_ACC(2), 2);
        x += fb_text_w(&CF_FONT_UI, ch, 2);
    }
    if (t > 700u) {
        fb_text_c(&CF_FONT_UI, 120, 124, "made from CoralFlower", FL_INK2, 1);
        fb_text_c(&CF_FONT_UI, 120, 212, FELUCCA_VERSION, FL_INK3, 1);
    }
}

/* main.c's splash (IRQs off): the first picture only, the scene before the seed sprouts; the UI's first frames grow it
 * (cf_intro_draw) while the instrument already plays */
static void cf_splash(void)
{
    cs_defaults(&cs);
    cf_settings_load();                          /* (what was set before the power-off, unless SAFE MODE) */
    cf_palette_build();
    fb_full = 1;
    if (cr_safe) {
        fb_fill(FL_BG);
        fb_text_c(&CF_FONT_UI, 120, 90, "SAFE MODE", C_ACC(0), 2);
        fb_text_c(&CF_FONT_UI, 120, 130, "settings and sounds", FL_INK2, 1);
        fb_text_c(&CF_FONT_UI, 120, 144, "are not loaded", FL_INK2, 1);
        cf_present();
        return;
    }
    cf_splash_frame(0);                          /* (nothing has grown yet: the scene alone) */
    cf_present();
}

/* the intro: the UI's first CF_SPLASH_MS, the seed grows into a flower and the name comes in. Any key, button or
 * knob ends it at once (the plant stays: it is HOME's) */
static uint8_t cf_intro_on = 1;
static uint32_t cf_intro_t;
static int cf_intro_draw(uint32_t dt)
{
    if (!cf_intro_on)
        return 0;
    if (!cf_intro_t) {
        if (cs.boot_sound && !cr_safe)
            cf_boot_go = 1;                      /* (the bells strum a wide chord as the flower opens; cf_fx.c) */
    }
    /* (a step at most 40 ms: the first frame comes long after the boot began, and a jump there showed the name's
     * first letter at once, alone over the bare seed) */
    cf_intro_t += dt ? (dt > 40u ? 40u : dt) : 1u;
    if (cf_intro_t >= CF_SPLASH_MS || cu.idle_ms < cf_intro_t / 2u) {
        cf_intro_on = 0;
        fb_full = 1;
        return 0;
    }
    cf_splash_frame(cf_intro_t);
    cf_present();
    return 1;
}
