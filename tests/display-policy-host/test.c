// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * DisplayPolicy.h and HdmiHpd.h on the host: what ends up on the screen for
 * each way the connectors can behave while the firmware starts.  A hot-plug
 * line is a function of time.  start () follows LcdGraphicsOutputInit: every
 * connector's PreInit, then each is asked in the board's order until one is
 * sure of its sink, then the mode is chosen.
 *
 * In every scene the GOP, turned or not, holds the 80 x 25 characters that
 * GraphicsConsoleDxe asserts on, or there is no GOP.
 */
#include <stdio.h>
#include "DisplayPolicy.h"
#include "HdmiHpd.h"

static int fails, checks;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            fails++;                                                           \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
        }                                                                      \
    } while (0)

/* The hot-plug line: high in [on, off) and again from `again` on. */
struct line { unsigned int on, off, again; };
#define NEVER   0xffffffffu
#define NONE    { NEVER, NEVER, NEVER }
#define ALWAYS  { 0, NEVER, NEVER }

/* The boards' connector orders. */
enum { D, H0, H1, P };                    /* DSI, HDMI0, HDMI1, DisplayPort */
static const struct { const char *name; int n, port[4]; } boards[] = {
    { "TaishanPi 4M", 4, { D, H0, H1, P } },
    { "one HDMI", 1, { H0 } },
    { "two HDMI", 2, { H0, H1 } },
    { "DP first", 2, { P, H0 } },
    { "DP only", 1, { P } },
};
#define BOARDS  ((int)(sizeof(boards) / sizeof(boards[0])))

struct scene {
    const char   *name;
    struct line  hpd;                     /* HDMI0's */
    dsp_u32      edid_w, edid_h;          /* 0: the EDID cannot be read */
    int          ddc;                     /* HDMI0 answers on DDC with the line low */
    int          hdmi1;                   /* HDMI1: a DSP_... sink */
    int          dsi, dp;                 /* a screen, a DP monitor is there */
    int          slow_dp;                 /* its link cannot do 1920x1080 */
    int          no_force;                /* "Force Output" off */
    dsp_u32      set_w, set_h;            /* a mode chosen in setup */
    dsp_u32      set_rotation;            /* "Screen Rotation", 0: the panel's */
};

struct result { int gop, port, detected; dsp_u32 w, h; unsigned int ms; };

static unsigned int now;
static int level(void *c)
{
    const struct line *l = c;
    return (now >= l->on && now < l->off) || now >= l->again;
}
static int ddc;
static int answers(void *c) { (void)c; now += 30; return ddc; }
static void wait_ms(void *c, unsigned int ms) { (void)c; now += ms; }

static struct result start(int board, const struct scene *s)
{
    struct line hpd = s->hpd;
    HPD_OPS ops = { level, wait_ms, answers, &hpd };
    struct result r = { 0 };
    dsp_u32 kinds[4], kind, rotation, src, w = 0, h = 0;
    int kept[4], n = 0, i, seen, pick = 0;
    dsp_u32 best = DSP_NO_SINK;

    now = 0;
    ddc = s->ddc;
    seen = level(&hpd);                   /* DwHdmiQpConnectorPreInit */
    now += 100;                           /* the other connectors, the panel's I2C */

    for (i = 0; i < boards[board].n && best != DSP_SINK; i++) {
        int port = boards[board].port[i], sink;

        kind = port == D ? DSP_DSI : port == P ? DSP_OTHER : DSP_HDMI;
        if (port == H0) {
            dsp_u32 hpd_says = HpdDetect(&ops, seen);

            sink = hpd_says == HPD_ABSENT ? DSP_NO_SINK : hpd_says == HPD_ANSWERS ? DSP_LOW_SINK : DSP_SINK;
        } else {
            sink = port == H1 ? s->hdmi1 : (port == D ? s->dsi : s->dp) ? (int)DSP_SINK : (int)DSP_NO_SINK;
        }
        if (!DspKeep(kind, sink, !s->no_force))
            continue;
        kept[n] = port;
        kinds[n++] = kind;
        if (DspTakes(best, (dsp_u32)sink)) {
            best = (dsp_u32)sink;
            pick = n - 1;
        }
    }
    r.detected = best != DSP_NO_SINK;
    r.ms = now;
    if (n == 0)
        return r;
    i = r.detected ? pick : (int)DspForced(kinds, (dsp_u32)n);
    r.port = kept[i];
    kind = kinds[i];

    if (kind == DSP_DSI)
        w = 800, h = 1280;
    else if (s->set_w)
        w = s->set_w, h = s->set_h;
    else if ((r.port == H0 && (level(&hpd) || s->ddc)) || (r.port == H1 && s->hdmi1) || (r.port == P && s->dp))
        w = s->edid_w, h = s->edid_h;

    rotation = s->set_rotation ? s->set_rotation : (kind == DSP_DSI ? 270 : 0);
    src = DspChooseMode(kind, w, h, !(r.port == P && s->slow_dp), &rotation);
    if (src == DSP_MODE_NONE)
        return r;
    if (src == DSP_MODE_FALLBACK)
        w = 1920, h = 1080;
    if (src == DSP_MODE_SMALL)
        w = 640, h = 480;
    r.gop = 1;
    r.w = rotation % 180 ? h : w;
    r.h = rotation % 180 ? w : h;
    CHECK(DspFitsConsole(w, h), "%s, %s: %ux%u while an OS loader runs", boards[board].name, s->name, w, h);
    CHECK(DspFitsConsole(r.w, r.h), "%s, %s: the console gets %ux%u", boards[board].name, s->name, r.w, r.h);
    return r;
}

static struct result expect(int board, struct scene s, int port, dsp_u32 w, dsp_u32 h, int detected)
{
    struct result r = start(board, &s);

    CHECK(r.gop && r.port == port && r.w == w && r.h == h && r.detected == detected,
          "%s, %s: gop %d port %d %ux%u detected %d", boards[board].name, s.name, r.gop, r.port, r.w, r.h, r.detected);
    return r;
}
#define SCENE(...)  ((struct scene){ __VA_ARGS__ })

int main(void)
{
    struct result r;
    int b;

    for (b = 0; b < BOARDS - 1; b++) {        /* every board with HDMI */
        r = expect(b, SCENE(.name = "nothing", .hpd = NONE), H0, 1920, 1080, 0);
        CHECK(r.ms <= 130, "nothing: %u ms, no wait without a monitor", r.ms);
        /* What stopped the board: 640x480 became 480x640. */
        expect(b, SCENE(.name = "nothing, turned", .hpd = NONE, .set_rotation = 90), H0, 1080, 1920, 0);
        expect(b, SCENE(.name = "nothing, 640x480 turned", .hpd = NONE, .set_w = 640, .set_h = 480, .set_rotation = 270), H0, 640, 480, 0);

        r = expect(b, SCENE(.name = "HDMI", .hpd = ALWAYS, .edid_w = 2560, .edid_h = 1440), H0, 2560, 1440, 1);
        CHECK(r.ms == 100, "HDMI: %u ms, a steady sink costs nothing", r.ms);
        expect(b, SCENE(.name = "HDMI without EDID", .hpd = ALWAYS), H0, 1920, 1080, 1);

        r = expect(b, SCENE(.name = "high, then low for good", .hpd = { 0, 50, NEVER }, .edid_w = 2560, .edid_h = 1440), H0, 1920, 1080, 0);
        CHECK(r.ms <= 2130, "high, then low: %u ms", r.ms);
        r = expect(b, SCENE(.name = "high, low, high", .hpd = { 0, 50, 600 }, .edid_w = 2560, .edid_h = 1440), H0, 2560, 1440, 1);
        CHECK(r.ms <= 850, "high, low, high: %u ms", r.ms);
        expect(b, SCENE(.name = "back at the last moment", .hpd = { 0, 50, 2050 }, .edid_w = 2560, .edid_h = 1440), H0, 2560, 1440, 0);

        /* A monitor with its line low after a restart: used at once, in its own mode. */
        r = expect(b, SCENE(.name = "low, but answers", .hpd = NONE, .ddc = 1, .edid_w = 2560, .edid_h = 1440), H0, 2560, 1440, 1);
        CHECK(r.ms <= 130, "answers on DDC: %u ms", r.ms);
        r = expect(b, SCENE(.name = "gone low, but answers", .hpd = { 0, 50, NEVER }, .ddc = 1, .edid_w = 2560, .edid_h = 1440), H0, 2560, 1440, 1);
        CHECK(r.ms <= 130, "gone low, answers on DDC: %u ms", r.ms);

        expect(b, SCENE(.name = "640x480 turned", .hpd = ALWAYS, .set_w = 640, .set_h = 480, .set_rotation = 90), H0, 640, 480, 1);
        expect(b, SCENE(.name = "800x600 turned", .hpd = ALWAYS, .set_w = 800, .set_h = 600, .set_rotation = 270), H0, 800, 600, 1);
        expect(b, SCENE(.name = "800x600 upside down", .hpd = ALWAYS, .set_w = 800, .set_h = 600, .set_rotation = 180), H0, 800, 600, 1);
        expect(b, SCENE(.name = "480x320 monitor", .hpd = ALWAYS, .edid_w = 480, .edid_h = 320), H0, 1920, 1080, 1);
        expect(b, SCENE(.name = "480x800 monitor", .hpd = ALWAYS, .edid_w = 480, .edid_h = 800, .set_rotation = 90), H0, 1080, 1920, 1);

        r = start(b, &SCENE(.name = "nothing, not forced", .hpd = NONE, .no_force = 1));
        CHECK(!r.gop, "%s: a GOP with nothing to show it on", boards[b].name);
    }

    /* A DSI screen wins, and HDMI is not waited for. */
    r = expect(0, SCENE(.name = "DSI", .hpd = NONE, .dsi = 1), D, 1280, 800, 1);
    CHECK(r.ms == 100, "DSI: %u ms", r.ms);
    r = expect(0, SCENE(.name = "DSI, HDMI comes and goes", .hpd = { 0, 50, 600 }, .dsi = 1), D, 1280, 800, 1);
    CHECK(r.ms == 100, "DSI: %u ms", r.ms);
    expect(0, SCENE(.name = "DSI, 640x480 set for HDMI", .hpd = NONE, .dsi = 1, .set_w = 640, .set_h = 480), D, 1280, 800, 1);

    /* A lost HDMI sink does not hide a monitor on USB-C. */
    expect(0, SCENE(.name = "HDMI lost, DP there", .hpd = { 0, 50, NEVER }, .dp = 1, .edid_w = 1920, .edid_h = 1200), P, 1920, 1200, 1);
    expect(4, SCENE(.name = "DP without EDID", .hpd = NONE, .dp = 1), P, 1920, 1080, 1);
    expect(4, SCENE(.name = "slow DP without EDID, turned", .hpd = NONE, .dp = 1, .slow_dp = 1, .set_rotation = 90), P, 640, 480, 1);
    expect(4, SCENE(.name = "DP forced", .hpd = NONE, .set_rotation = 90), P, 1080, 1920, 0);

    /* HDMI0's monitor is off or shows another input, but answers: one that is on wins. */
    for (b = 0; b < 3; b += 2) {
        expect(b, SCENE(.name = "HDMI0 low but answers, HDMI1 on", .hpd = NONE, .ddc = 1, .hdmi1 = DSP_SINK, .edid_w = 1920, .edid_h = 1200), H1, 1920, 1200, 1);
        expect(b, SCENE(.name = "the same, not forced", .hpd = NONE, .ddc = 1, .hdmi1 = DSP_SINK, .edid_w = 1920, .edid_h = 1200, .no_force = 1), H1, 1920, 1200, 1);
        expect(b, SCENE(.name = "both low, both answer", .hpd = NONE, .ddc = 1, .hdmi1 = DSP_LOW_SINK, .edid_w = 1920, .edid_h = 1200), H0, 1920, 1200, 1);
        expect(b, SCENE(.name = "HDMI0 on, HDMI1 low", .hpd = ALWAYS, .hdmi1 = DSP_LOW_SINK, .edid_w = 1920, .edid_h = 1200), H0, 1920, 1200, 1);
        expect(b, SCENE(.name = "only HDMI1, low", .hpd = NONE, .hdmi1 = DSP_LOW_SINK, .edid_w = 1920, .edid_h = 1200), H1, 1920, 1200, 1);
    }
    expect(0, SCENE(.name = "HDMI0 low but answers, DP on", .hpd = NONE, .ddc = 1, .dp = 1, .edid_w = 1920, .edid_h = 1200), P, 1920, 1200, 1);
    expect(0, SCENE(.name = "HDMI0 low but answers, DSI", .hpd = NONE, .ddc = 1, .dsi = 1), D, 1280, 800, 1);

    /* The rules on their own. */
    CHECK(!DspKeep(DSP_DSI, 0, 1) && DspKeep(DSP_HDMI, 0, 1) && DspKeep(DSP_OTHER, 0, 1) && !DspKeep(DSP_HDMI, 0, 0) && DspKeep(DSP_DSI, 1, 0), "DspKeep");
    CHECK(DspForced((dsp_u32[]){ DSP_OTHER, DSP_HDMI }, 2) == 1 && DspForced((dsp_u32[]){ DSP_OTHER }, 1) == 0, "DspForced");
    {
        dsp_u32 w, h, rot, kind;
        int carries;

        for (kind = DSP_OTHER; kind <= DSP_DSI; kind++)
            for (carries = 0; carries < 2; carries++)
                for (w = 0; w <= 2000; w += 5)
                    for (h = 0; h <= 2000; h += 5)
                        for (rot = 0; rot <= 270; rot += 90) {
                            dsp_u32 turn = rot, src = DspChooseMode(kind, w, h, carries, &turn), x = w, y = h;

                            if (src == DSP_MODE_NONE) {
                                CHECK(kind == DSP_DSI && !DspFitsConsole(w, h), "no GOP for %ux%u", w, h);
                                continue;
                            }
                            if (src == DSP_MODE_FALLBACK)
                                x = 1920, y = 1080;
                            if (src == DSP_MODE_SMALL)
                                x = 640, y = 480;
                            CHECK(src != DSP_MODE_FALLBACK || carries, "1920x1080 on a slow link");
                            CHECK(turn == rot || turn == 0, "rotation %u became %u", rot, turn);
                            CHECK(DspFitsConsole(x, y) && (turn % 180 == 0 || DspFitsConsole(y, x)), "kind %u %ux%u rotation %u", kind, w, h, rot);
                        }
    }

    printf("display-policy-host: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
