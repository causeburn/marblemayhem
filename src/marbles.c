/* Marble Mayhem: a marble-merging game for the Shanling Q2 running Q2 Pod.
 *
 * Drop marbles into the jar. Two of the same kind merge into the next size up; merges that
 * follow each other within half a second build a chain multiplier. Two Sunsets (the biggest)
 * vanish in a flash and a rainbow burst. A marble left above the red line ends the game.
 *
 * Controls (Q2 Pod card-game input):
 *   wheel        move the dropper left and right
 *   Prev/Next    start screen: the sound setting (sound on, music off, sound off)
 *   Centre       drop the marble (and start again after a game over)
 *   Play/Pause   Shake the jar, when a Shake is earned (gameview=1 or audio=1 in q2app)
 *   hold Return  quit
 *
 * One file: raw MIPS o32 syscalls for the screen and input, a software renderer on /dev/fb0
 * (the 375 x 320 landscape view, stored turned clockwise on the 320 x 375 panel) and input as
 * text datagrams on /tmp/q2-marblemayhem.input.sock, the way Q2 Pod's own card games do it.
 * The sound (audio=1: background music, a drop sound, combo jingles) goes out through the Q2's
 * own alsa-lib, so the device binary links its glibc too (tools/q2libs.sh).
 * Built with -DHOST it instead plays a scripted game and writes PPM frames (tools/preview.sh). */

#include "assets.h"
#ifdef HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#endif

#define W 375
#define H 320
#define APP_ID "marblemayhem"
#define INPUT_SOCK "/tmp/q2-" APP_ID ".input.sock"
#define KEY_RETURN 170
#define KEY_PLAY 171
#define KEY_CENTER 218
#define KEY_PREV 222 /* the side buttons: back (left) and forward (right), sent to a game with audio=1 */
#define KEY_NEXT 223

/* layout, as in the approved mockup and tools/gen_assets.py */
#define CX0 124
#define CX1 336
#define CY0 46
#define CY1 311
#define DL 74
#define NEXT_MX 318
#define NEXT_MY 24
#define TITLE_X 12
#define TITLE_Y 3

#define TIERS 11
#define DROP_TIERS 5
static const float RAD[TIERS] = { 8, 11, 14, 18, 21, 24, 29, 34, 38, 45, 51 };
static const int PTS[TIERS] = { 0, 30, 60, 100, 150, 210, 280, 360, 450, 550, 660 };
#define SUNSET_BONUS 1000

/* ---- the art, baked by tools/gen_assets.py ---- */
#define STR2(x) #x
#define STR(x) STR2(x)
extern const unsigned assets_blob[];
__asm__(".section .rodata\n.balign 4\n.globl assets_blob\nassets_blob:\n.incbin \"" STR(ASSETS_BIN) "\"\n.previous\n");

/* ---- the sound, baked by tools/gen_sounds.py: the music loop (stereo, 22050 Hz) and the
 * effects (mono, 44100 Hz), levels baked in. The game queues effects with sfx(); the mixer, on the
 * audio thread, adds the voices up at 44100 Hz stereo. One writer and one reader per variable,
 * so no locks. ---- */
#include "sounds.h"
extern const short sounds_blob[];
__asm__(".section .rodata\n.balign 4\n.globl sounds_blob\nsounds_blob:\n.incbin \"" STR(SOUNDS_BIN) "\"\n.previous\n");
enum { SFX_DROP, SFX_COMBO }; /* SFX_COMBO + 0..3: CHAIN x2, x3, x4, x5 and up */
static const unsigned SFX_OFF[] = { SND_DROP_OFF, SND_COMBO0_OFF, SND_COMBO1_OFF, SND_COMBO2_OFF, SND_COMBO3_OFF };
static const unsigned SFX_LEN[] = { SND_DROP_LEN, SND_COMBO0_LEN, SND_COMBO1_LEN, SND_COMBO2_LEN, SND_COMBO3_LEN };
static volatile int sfx_q[16];
static volatile unsigned sfx_head;     /* written by the game */
static volatile int music_want = 1;    /* the game: 0 while paused */
static volatile int out_gain = 256;    /* /256: a Bluetooth or USB output's volume, which the game applies itself */
static volatile int mono_on, swap_on;  /* the Q2's Mono Audio and Swap L/R */
static volatile int sound_mode;         /* the start screen's setting: 0 sound on, 1 music off, 2 sound off */
static int sound_dirty;                /* changed since saved */
static void sfx(int id) {
    if (sound_mode == 2) return;
    sfx_q[sfx_head & 15] = id;
    __sync_synchronize();
    sfx_head = sfx_head + 1;
}
#define VOICES 6
static struct { const short *p; int n, i; } voice[VOICES];
static unsigned sfx_tail, music_pos; /* music_pos counts 44100 Hz frames, twice the loop's */
static int music_ramp;               /* 0..8192, the music's level x 32: a pause eases it out in 0.19 s, no click */
static void mix(short *out, int frames) {
    while (sfx_tail != sfx_head) {
        __sync_synchronize();
        int id = sfx_q[sfx_tail & 15], v = 0;
        ++sfx_tail;
        for (int k = 1; k < VOICES; ++k) /* a free voice, else the one nearest its end */
            if (voice[v].i < voice[v].n && (voice[k].i >= voice[k].n || voice[k].n - voice[k].i < voice[v].n - voice[v].i)) v = k;
        voice[v].p = sounds_blob + SFX_OFF[id], voice[v].n = (int)SFX_LEN[id], voice[v].i = 0;
    }
    const short *m = sounds_blob + SND_MUSIC_OFF;
    const unsigned N = SND_MUSIC_LEN;
    int target = music_want && sound_mode == 0 ? 8192 : 0, gain = out_gain, mono = mono_on, swap = swap_on;
    for (int f = 0; f < frames; ++f) {
        if (music_ramp != target) music_ramp += music_ramp < target ? 1 : -1;
        unsigned k = music_pos >> 1, k2 = k + 1 < N ? k + 1 : 0;
        int l = m[2 * k], r = m[2 * k + 1];
        if (music_pos & 1) l = (l + m[2 * k2]) >> 1, r = (r + m[2 * k2 + 1]) >> 1; /* halfway: the mean */
        if (++music_pos >= 2 * N) music_pos = 0;
        l = l * (music_ramp >> 5) >> 8, r = r * (music_ramp >> 5) >> 8;
        for (int v = 0; v < VOICES; ++v)
            if (voice[v].i < voice[v].n) {
                int x = voice[v].p[voice[v].i++];
                l += x, r += x;
            }
        if (mono) l = r = (l + r) >> 1;
        if (swap) { int t = l; l = r, r = t; }
        l = l * gain >> 8, r = r * gain >> 8;
        out[2 * f] = (short)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        out[2 * f + 1] = (short)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
}

/* ---- small maths, no libm ---- */
#define PI 3.14159265f
static float fsqrt(float x) { return x > 0 ? __builtin_sqrtf(x) : 0; }
static float absf(float x) { return x < 0 ? -x : x; }
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float fsin(float x) {
    while (x > PI) x -= 2 * PI;
    while (x < -PI) x += 2 * PI;
    float y = 1.27323954f * x - 0.405284735f * x * absf(x);
    return 0.225f * (y * absf(y) - y) + y;
}
static float fcos(float x) { return fsin(x + PI / 2); }
static unsigned rng = 2463534242u;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float frand(void) { return (rnd() & 0xffffff) / 16777216.0f; }
static int irand(int n) { return (int)(rnd() % (unsigned)n); }

/* ---- drawing ---- */
static unsigned canvas[W * H];

static void blit(int id, int x, int y) {
    const unsigned *s = assets_blob + spr_info[id].off;
    int w = spr_info[id].w, h = spr_info[id].h;
    for (int j = 0; j < h; ++j) {
        int yy = y + j;
        if (yy < 0 || yy >= H) continue;
        for (int i = 0; i < w; ++i) {
            int xx = x + i;
            unsigned c = s[j * w + i];
            if (c && xx >= 0 && xx < W) canvas[yy * W + xx] = c & 0xffffff;
        }
    }
}
static void blit_tint(int id, int x, int y, unsigned col) {
    const unsigned *s = assets_blob + spr_info[id].off;
    int w = spr_info[id].w, h = spr_info[id].h;
    for (int j = 0; j < h; ++j) {
        int yy = y + j;
        if (yy < 0 || yy >= H) continue;
        for (int i = 0; i < w; ++i) {
            int xx = x + i;
            if (s[j * w + i] && xx >= 0 && xx < W) canvas[yy * W + xx] = col;
        }
    }
}
static void blit_ghost(int id, int x, int y, int a) { /* see-through, for the drop preview */
    const unsigned *s = assets_blob + spr_info[id].off;
    int w = spr_info[id].w, h = spr_info[id].h;
    for (int j = 0; j < h; ++j) {
        int yy = y + j;
        if (yy < 0 || yy >= H) continue;
        for (int i = 0; i < w; ++i) {
            int xx = x + i;
            unsigned c = s[j * w + i];
            if (c && xx >= 0 && xx < W) {
                unsigned *d = &canvas[yy * W + xx];
                unsigned rb = ((*d & 0xff00ff) * (256 - a) + (c & 0xff00ff) * a) >> 8;
                unsigned g = ((*d & 0x00ff00) * (256 - a) + (c & 0x00ff00) * a) >> 8;
                *d = (rb & 0xff00ff) | (g & 0x00ff00);
            }
        }
    }
}
static void plot(int x, int y, unsigned c) {
    if (x >= 0 && x < W && y >= 0 && y < H) canvas[y * W + x] = c;
}
static unsigned blend(unsigned a, unsigned b, int t) { /* t 0..256 of b over a */
    unsigned rb = ((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8;
    unsigned g = ((a & 0x00ff00) * (256 - t) + (b & 0x00ff00) * t) >> 8;
    return (rb & 0xff00ff) | (g & 0x00ff00);
}
static void plot_blend(int x, int y, unsigned c, int t) {
    if (x >= 0 && x < W && y >= 0 && y < H) canvas[y * W + x] = blend(canvas[y * W + x], c, t);
}
static void fill(int x0, int y0, int x1, int y1, unsigned c) {
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H; ++y)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < W; ++x) canvas[y * W + x] = c;
}
static void shade(int x0, int y0, int x1, int y1, unsigned c, int t) {
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H; ++y)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < W; ++x) canvas[y * W + x] = blend(canvas[y * W + x], c, t);
}
static int text_w(const char *s) { int n = 0; while (s[n]) ++n; return n * 16; }
static void text(int x, int y, const char *s, unsigned col) {
    for (; *s; ++s, x += 16) {
        int c = *s;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < 32 || c > 95 || c == ' ') continue;
        blit_tint(SPR_G32 + (c - 32), x + 1, y + 1, 0x0a0a1e);
        blit_tint(SPR_G32 + (c - 32), x, y, col);
    }
}
static void itoa_(int v, char *out) {
    char t[12];
    int n = 0;
    if (v < 0) v = 0;
    do t[n++] = (char)('0' + v % 10), v /= 10; while (v);
    for (int i = 0; i < n; ++i) out[i] = t[n - 1 - i];
    out[n] = 0;
}
static unsigned hue(float h) { /* 0..1 round the rainbow, full saturation */
    h -= (int)h;
    float r = clampf(absf(h * 6 - 3) - 1, 0, 1), g = clampf(2 - absf(h * 6 - 2), 0, 1), b = clampf(2 - absf(h * 6 - 4), 0, 1);
    return ((unsigned)(r * 255) << 16) | ((unsigned)(g * 255) << 8) | (unsigned)(b * 255);
}

/* ---- the game ---- */
#define MAXB 160
#define MAXP 220
#define MAXPOP 12

typedef struct { float x, y, x0, y0, vx, vy, age, above; int t, alive; } body;
typedef struct { float x, y, vx, vy, life, max; unsigned col; } particle;
typedef struct { float x, y, life; int pts, kind; } popup; /* kind 0: +points, 1: CHAIN xN! */

typedef struct {
    body b[MAXB];
    int nb;
    particle p[MAXP];
    popup pop[MAXPOP];
    float ax;                 /* the dropper's x */
    int held, next;           /* tiers */
    float cooldown;           /* until the next marble is in the dropper */
    int score, best, best_at_start;
    int chain;
    float since_merge;
    int shakes, shake_next, shake_cost;
    float shake_t;            /* the jar's wobble */
    float flash;              /* Sunset's flash */
    float ring_x, ring_y, ring_t; /* Sunset's rainbow ring */
    float danger;             /* any marble above the line: blink */
    float near;               /* a marble close under the line: warn */
    int mode;                 /* 0: title screen, 1: playing */
    int paused;
    int top[5], rank;         /* the top 5, and this game's place in it (-1: none) */
    int over;
    float over_t;
    float t;                  /* game clock */
    int quit;
    float return_held; int return_down;
    int best_dirty;
} game;

/* the sky: twinkles and shooting stars at random spots and times, never more than two in any
 * 30 s window. It keeps its own clock, so a new game doesn't restart it. */
typedef struct {
    float t, win;              /* clock; start of the current 30 s window */
    float at[2]; int kind[2];  /* this window's events: time, 0 none / 1 twinkle / 2 shooting star */
    float twinkle_t; int tx, ty;
    float shoot_t; int s0x, s0y, s1x, s1y;
} sky;
static sky SKY = { 0, -30, { 0, 0 }, { 0, 0 }, 0, 0, 0, 0, 0, 0, 0, 0 };

static void sky_plan(sky *k) {
    k->win += 30;
    int n = 1 + (rnd() & 1);
    float t1 = 2 + frand() * (n == 2 ? 12 : 26);
    k->at[0] = k->win + t1, k->kind[0] = frand() < 0.65f ? 1 : 2;
    k->at[1] = k->win + t1 + 6 + frand() * (28 - 6 - t1), k->kind[1] = n == 2 ? (frand() < 0.5f ? 1 : 2) : 0;
}
static void sky_twinkle(sky *k) { /* open sky: the band above the jar, or the jar's upper half */
    if (rnd() & 1) k->tx = 210 + irand(90), k->ty = 8 + irand(30);
    else k->tx = CX0 + 8 + irand(CX1 - CX0 - 16), k->ty = DL + 12 + irand(110);
    k->twinkle_t = 1.6f;
}
static void sky_shoot(sky *k) { /* down and to the left, starting top right */
    k->s0x = 230 + irand(70), k->s0y = 6 + irand(120);
    int len = 60 + irand(60);
    float sl = 0.35f + frand() * 0.4f, dx = len / fsqrt(1 + sl * sl);
    k->s1x = k->s0x - (int)dx, k->s1y = k->s0y + (int)(dx * sl);
    if (k->s1x < CX0 + 8) k->s1x = CX0 + 8;
    k->shoot_t = 0.9f;
}
static void sky_step(sky *k, float dt) {
    k->t += dt;
    if (k->t >= k->win + 30) sky_plan(k);
    for (int i = 0; i < 2; ++i)
        if (k->kind[i] && k->t >= k->at[i]) {
            if (k->kind[i] == 1) sky_twinkle(k);
            else sky_shoot(k);
            k->kind[i] = 0;
        }
    if (k->twinkle_t > 0) k->twinkle_t -= dt;
    if (k->shoot_t > 0) k->shoot_t -= dt;
}

static int pick_drop(void) {
    static const int weight[DROP_TIERS] = { 30, 26, 20, 14, 10 };
    int r = irand(100);
    for (int i = 0; i < DROP_TIERS; ++i) {
        if (r < weight[i]) return i;
        r -= weight[i];
    }
    return 0;
}

static void new_game(game *g, int mode) {
    int top[5];
    for (int i = 0; i < 5; ++i) top[i] = g->top[i];
    for (unsigned i = 0; i < sizeof *g; ++i) ((char *)g)[i] = 0;
    for (int i = 0; i < 5; ++i) g->top[i] = top[i];
    g->best = g->best_at_start = top[0];
    g->mode = mode;
    g->rank = -1;
    g->ax = (CX0 + CX1) / 2.0f;
    g->held = pick_drop();
    g->next = pick_drop();
    g->shake_next = 4000;
    g->shake_cost = 6000;
    g->chain = 1;
    g->since_merge = 99;
}

static float held_y(int t) { return 9 + RAD[t]; }

static void drop(game *g) {
    if (g->over || g->cooldown > 0 || g->nb >= MAXB) return;
    body *b = &g->b[g->nb++];
    float r = RAD[g->held];
    b->x = clampf(g->ax, CX0 + r, CX1 - r);
    b->y = held_y(g->held);
    b->vx = 0, b->vy = 40;
    b->t = g->held, b->alive = 1, b->age = 0, b->above = 0;
    sfx(SFX_DROP);
    g->held = g->next;
    g->next = pick_drop();
    g->cooldown = 0.45f;
}

static void burst(game *g, float x, float y, int n, int rainbow, unsigned col, float speed) {
    for (int k = 0; k < n; ++k) {
        particle *p = 0;
        for (int i = 0; i < MAXP; ++i)
            if (g->p[i].life <= 0) { p = &g->p[i]; break; }
        if (!p) return;
        float a = frand() * 2 * PI, s = speed * (0.4f + 0.6f * frand());
        p->x = x, p->y = y, p->vx = fcos(a) * s, p->vy = fsin(a) * s;
        p->max = p->life = 0.5f + 0.5f * frand();
        p->col = rainbow ? hue(frand()) : col;
    }
}

static void add_popup(game *g, float x, float y, int pts, int kind) {
    int k = 0;
    for (int i = 1; i < MAXPOP; ++i)
        if (g->pop[i].life < g->pop[k].life) k = i;
    for (int tries = 0; tries < 6; ++tries) { /* stack on any popup already there */
        int hit = 0;
        for (int i = 0; i < MAXPOP; ++i) {
            popup *p = &g->pop[i];
            if (i != k && p->life > 0 && absf(p->x - x) < 60 && absf(p->y - y) < 17) hit = 1;
        }
        if (!hit) break;
        y -= 18;
    }
    g->pop[k] = (popup){ x, y, kind ? 1.1f : 0.9f, pts, kind };
}

static void record(game *g) { /* the top 5 */
    g->rank = -1;
    if (g->score <= 0) return;
    for (int i = 0; i < 5; ++i)
        if (g->score > g->top[i]) {
            for (int j = 4; j > i; --j) g->top[j] = g->top[j - 1];
            g->top[i] = g->score, g->rank = i, g->best_dirty = 1;
            break;
        }
    g->best = g->top[0];
}

static void earn(game *g, int pts) {
    g->score += pts;
    while (g->score >= g->shake_next) {
        if (g->shakes < 3) ++g->shakes;
        g->shake_next += g->shake_cost;
        g->shake_cost += 2000;
    }
    if (g->score > g->best) g->best = g->score;
}

static void shake(game *g) {
    if (g->over || g->shakes <= 0) return;
    --g->shakes;
    g->shake_t = 0.6f;
    for (int i = 0; i < g->nb; ++i) {
        body *b = &g->b[i];
        b->vy -= 140 + 160 * frand();
        b->vx += (frand() - 0.5f) * 240;
    }
}

static void merge_pass(game *g) {
    for (int i = 0; i < g->nb; ++i) {
        body *a = &g->b[i];
        if (!a->alive) continue;
        for (int j = i + 1; j < g->nb; ++j) {
            body *b = &g->b[j];
            if (!b->alive || b->t != a->t) continue;
            float dx = b->x - a->x, dy = b->y - a->y, rr = RAD[a->t] * 2 + 1.0f;
            if (dx * dx + dy * dy > rr * rr) continue;
            float mx = (a->x + b->x) / 2, my = (a->y + b->y) / 2;
            g->chain = g->since_merge < 0.5f ? (g->chain < 9 ? g->chain + 1 : 9) : 1;
            if (g->chain > 1) sfx(SFX_COMBO + (g->chain < 5 ? g->chain - 2 : 3)); /* CHAIN x2 and up */
            g->since_merge = 0;
            if (a->t == TIERS - 1) { /* two Sunsets: a flash of light, a rainbow, and they're gone */
                a->alive = b->alive = 0;
                g->flash = 0.6f;
                g->ring_x = mx, g->ring_y = my, g->ring_t = 0.8f;
                burst(g, mx, my, 120, 1, 0, 260);
                earn(g, SUNSET_BONUS * g->chain);
                add_popup(g, mx, my, SUNSET_BONUS * g->chain, 0);
                if (g->chain > 1) add_popup(g, mx, my - 18, g->chain, 1);
            } else {
                int t = a->t + 1;
                b->alive = 0;
                a->t = t;
                a->x = clampf(mx, CX0 + RAD[t], CX1 - RAD[t]);
                a->y = my < CY1 - RAD[t] ? my : CY1 - RAD[t];
                a->vx = (a->vx + b->vx) / 2, a->vy = (a->vy + b->vy) / 2 - 30;
                a->age = 2, a->above = 0;
                burst(g, mx, my, 14 + 2 * t, 0, 0xfff08c, 90);
                earn(g, PTS[t] * g->chain);
                add_popup(g, mx, my - RAD[t], PTS[t] * g->chain, 0);
                if (g->chain > 1) add_popup(g, mx, my - RAD[t] - 18, g->chain, 1);
            }
            break;
        }
    }
    int n = 0;
    for (int i = 0; i < g->nb; ++i)
        if (g->b[i].alive) g->b[n++] = g->b[i];
    g->nb = n;
}

#define GRAV 700.0f
static void physics(game *g, float dt) {
    for (int i = 0; i < g->nb; ++i) {
        body *b = &g->b[i];
        b->vy += GRAV * dt;
        b->vx *= 0.999f, b->vy *= 0.999f;
        float v2 = b->vx * b->vx + b->vy * b->vy;
        if (v2 > 900 * 900) { float k = 900 / fsqrt(v2); b->vx *= k, b->vy *= k; }
        b->x0 = b->x, b->y0 = b->y;
        b->x += b->vx * dt, b->y += b->vy * dt;
    }
    for (int it = 0; it < 6; ++it) {
        for (int i = 0; i < g->nb; ++i) {
            body *a = &g->b[i];
            float ra = RAD[a->t], ma = ra * ra;
            for (int j = i + 1; j < g->nb; ++j) {
                body *b = &g->b[j];
                float rb = RAD[b->t], md = ra + rb;
                float dx = b->x - a->x, dy = b->y - a->y;
                if (dx > md || dx < -md || dy > md || dy < -md) continue;
                float d2 = dx * dx + dy * dy;
                if (d2 >= md * md) continue;
                float dist = fsqrt(d2);
                if (dist < 0.001f) dx = 0.01f, dy = -1, dist = 1;
                float over = (md - dist) / dist * 0.8f, mb = rb * rb, wa = mb / (ma + mb), wb = ma / (ma + mb);
                a->x -= dx * over * wa, a->y -= dy * over * wa;
                b->x += dx * over * wb, b->y += dy * over * wb;
            }
        }
        for (int i = 0; i < g->nb; ++i) {
            body *b = &g->b[i];
            float r = RAD[b->t];
            if (b->x < CX0 + r) b->x = CX0 + r;
            if (b->x > CX1 - r) b->x = CX1 - r;
            if (b->y > CY1 - r) b->y = CY1 - r, b->x = b->x0 + (b->x - b->x0) * 0.96f; /* floor friction */
        }
    }
    for (int i = 0; i < g->nb; ++i) {
        body *b = &g->b[i];
        b->vx = (b->x - b->x0) / dt, b->vy = (b->y - b->y0) / dt;
        b->age += dt;
    }
}

static void step(game *g, float dt) {
    g->t += dt;
    /* the sky */
    sky_step(&SKY, dt);
    if (g->flash > 0) g->flash -= dt;
    if (g->ring_t > 0) g->ring_t -= dt;
    for (int i = 0; i < MAXP; ++i) {
        particle *p = &g->p[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        p->x += p->vx * dt, p->y += p->vy * dt;
        p->vy += 120 * dt;
    }
    for (int i = 0; i < MAXPOP; ++i)
        if (g->pop[i].life > 0) g->pop[i].life -= dt, g->pop[i].y -= 22 * dt;
    if (g->return_down) {
        g->return_held += dt;
        if (g->return_held >= 0.7f) g->quit = 1;
    }
    if (g->mode == 0 || g->paused) return;
    if (g->over) { g->over_t += dt; return; }
    if (g->cooldown > 0) g->cooldown -= dt;
    if (g->shake_t > 0) g->shake_t -= dt;
    g->since_merge += dt;
    if (g->since_merge > 0.5f && g->since_merge - dt <= 0.5f) g->chain = 1;
    physics(g, dt);
    merge_pass(g);
    /* the red line: a settled marble above it for half a second ends the game */
    int any = 0, near = 0;
    for (int i = 0; i < g->nb; ++i) {
        body *b = &g->b[i];
        if (b->age > 1.5f && b->y - RAD[b->t] < DL + 20) near = 1;
        float sp2 = b->vx * b->vx + b->vy * b->vy;
        if (b->age > 1.5f && b->y - RAD[b->t] < DL && sp2 < 80 * 80) {
            any = 1;
            b->above += dt;
            if (b->above > 0.5f) {
                if (!g->over) record(g);
                g->over = 1, g->over_t = 0;
#ifdef HOST
                fprintf(stderr, "over at %.1f: tier %d y %.1f vy %.1f age %.1f n %d\n", g->t, b->t, b->y, b->vy, b->age, g->nb);
#endif
            }
        } else b->above = 0;
    }
    g->danger = any ? g->danger + dt : 0;
    g->near = near ? g->near + dt : 0;
}

/* ---- input ---- */
static void key(game *g, int down, int code) {
    if (code == KEY_RETURN) { /* a tap pauses (or leaves a finished game); a hold quits, in step() */
        if (!down && g->return_down && g->return_held < 0.7f) {
            if (g->mode == 1 && g->over) new_game(g, 0);
            else if (g->mode == 1) g->paused = !g->paused;
        }
        g->return_down = down;
        if (!down) g->return_held = 0;
        return;
    }
    if (!down) return;
    if (code == KEY_CENTER) {
        if (g->mode == 0 || g->over) new_game(g, 1);
        else if (g->paused) g->paused = 0;
        else drop(g);
    } else if (code == KEY_PLAY && g->mode == 1 && !g->paused) shake(g);
    else if ((code == KEY_PREV || code == KEY_NEXT) && g->mode == 0) { /* the start screen's sound setting */
        sound_mode = (sound_mode + (code == KEY_NEXT ? 1 : 2)) % 3;
        sound_dirty = 1;
    }
}
static void wheel(game *g, int n) { /* 200 a turn, rising anticlockwise: clockwise goes right */
    if (g->over || g->mode == 0 || g->paused) return;
    float r = RAD[g->held];
    g->ax = clampf(g->ax - n * 0.9f, CX0 + r, CX1 - r);
}
static int parse_int(const char **s) {
    while (**s == ' ') ++*s;
    int neg = 0, v = 0;
    if (**s == '-') neg = 1, ++*s;
    while (**s >= '0' && **s <= '9') v = v * 10 + (*(*s)++ - '0');
    return neg ? -v : v;
}
static void input(game *g, const char *m) {
    if (m[0] == 'w' && m[1] == ' ') {
        const char *s = m + 2;
        wheel(g, parse_int(&s));
    } else if (m[0] == 'k' && m[1] == ' ' && (m[2] == 'd' || m[2] == 'u')) {
        const char *s = m + 3;
        key(g, m[2] == 'd', parse_int(&s));
    } else if (m[0] == 'v' && m[1] == ' ') { /* the Q2's volume: "v LEVEL", then "NN" (a gain we apply) or "hNN" (shown only) on Bluetooth or USB */
        const char *s = m + 2;
        parse_int(&s);
        while (*s == ' ') ++s;
        if (*s >= '0' && *s <= '9') out_gain = parse_int(&s) * 256 / 100;
        else out_gain = 256;
    }
}

/* ---- the frame ---- */
static void draw_stars(game *g) {
    const sky *K = &SKY;
    (void)g;
    if (K->twinkle_t > 0) {
        float k = 1 - K->twinkle_t / 1.6f; /* 0..1 */
        int len = (int)(1 + 5 * fsin(k * PI));
        int x = K->tx, y = K->ty;
        int in = x >= CX0 && x < CX1 && y >= CY0;
        unsigned w = in ? 0xa0a6b0 : 0xffffff, bl = in ? 0x6a86a8 : 0x96c8ff;
        for (int d = 1; d <= len; ++d) {
            unsigned c = d < 3 ? w : bl;
            plot(x + d, y, c), plot(x - d, y, c), plot(x, y + d, c), plot(x, y - d, c);
        }
        plot(x, y, w);
        if (len > 2) plot(x + 1, y + 1, bl), plot(x - 1, y + 1, bl), plot(x + 1, y - 1, bl), plot(x - 1, y - 1, bl);
    }
    if (K->shoot_t > 0) {
        const int s[4] = { K->s0x, K->s0y, K->s1x, K->s1y };
        float k = 1 - K->shoot_t / 0.9f;
        float hx = s[0] + (s[2] - s[0]) * k, hy = s[1] + (s[3] - s[1]) * k;
        float dx = s[0] - s[2], dy = s[1] - s[3], len = fsqrt(dx * dx + dy * dy);
        dx /= len, dy /= len;
        int fade = k > 0.75f ? (int)(256 * (1 - k) / 0.25f) : 256;
        for (int i = 0; i < 40; ++i) {
            float t = i / 40.0f;
            int x = (int)(hx + dx * i), y = (int)(hy + dy * i);
            int a = (int)((1 - t) * fade);
            if (x >= CX0 && x < CX1 && y >= CY0) a = a * 9 / 10;
            plot_blend(x, y, t < 0.3f ? 0xffffdc : 0x8ca0ff, a);
        }
        plot_blend((int)hx, (int)hy, 0xffffff, fade);
        plot_blend((int)hx + 1, (int)hy, 0xffffff, fade / 2), plot_blend((int)hx - 1, (int)hy, 0xffffff, fade / 2);
        plot_blend((int)hx, (int)hy + 1, 0xffffff, fade / 2), plot_blend((int)hx, (int)hy - 1, 0xffffff, fade / 2);
    }
}

static void draw_marble(int t, float x, float y) {
    int r = (int)RAD[t];
    blit(SPR_M0 + t, (int)(x + 0.5f) - r - 1, (int)(y + 0.5f) - r - 1);
}

static void centred(int y, const char *s, unsigned col) { text((CX0 + CX1) / 2 - text_w(s) / 2, y, s, col); }

static void render_title(game *g) {
    const unsigned *ts = assets_blob + spr_info[SPR_TITLE_SCREEN].off;
    for (int i = 0; i < W * H; ++i) canvas[i] = ts[i] & 0xffffff;
    draw_stars(g);
    /* the sound setting: the side buttons (Prev, Next) change it, Centre starts */
    static const char *const SOUND_NAME[] = { "SOUND ON", "MUSIC OFF", "SOUND OFF" };
    static const unsigned SOUND_COL[] = { 0x8cff8c, 0xffc83c, 0xff7878 };
    const char *sn = SOUND_NAME[sound_mode];
    int sw = text_w(sn), sx = W / 2 - sw / 2, sy = 230;
    shade(sx - 30, sy - 5, sx + sw + 29, sy + 20, 0x0a0a28, 190);
    for (int i = 0; i < 7; ++i) { /* arrows either side, for the Prev and Next buttons */
        fill(sx - 22 + i, sy + 7 - i, sx - 22 + i, sy + 8 + i, 0xffe650);
        fill(sx + sw + 21 - i, sy + 7 - i, sx + sw + 21 - i, sy + 8 + i, 0xffe650);
    }
    text(sx, sy, sn, SOUND_COL[sound_mode]);
    if (((int)(g->t * 2.5f) & 1) == 0) text(W / 2 - text_w("PRESS CENTRE") / 2, 258, "PRESS CENTRE", 0xffe650);
    if (g->top[0] > 0) {
        char s[20] = "BEST ";
        itoa_(g->top[0], s + 5);
        text(W / 2 - text_w(s) / 2, 284, s, 0x78dcff);
    }
}

static void render(game *g) {
    if (g->mode == 0) { render_title(g); return; }
    const unsigned *bg = assets_blob + spr_info[SPR_BG].off;
    for (int i = 0; i < W * H; ++i) canvas[i] = bg[i] & 0xffffff;
    draw_stars(g);
    if (!g->over) {
        if (g->danger > 0) { /* over the line: fast white flash */
            if ((int)(g->danger * 8) & 1) for (int x = CX0; x < CX1; x += 6) fill(x, DL - 1, x + 3, DL + 1, 0xffffff);
        } else if (g->near > 0 && ((int)(g->near * 3) & 1)) /* close under it: the line glows */
            for (int x = CX0; x < CX1; x += 6) fill(x, DL - 1, x + 3, DL + 1, 0xff3c50);
    }

    int sx = 0, sy = 0;
    if (g->shake_t > 0) {
        sx = (int)(fsin(g->t * 70) * 3 * g->shake_t / 0.6f + 0.5f);
        sy = (int)(fcos(g->t * 55) * 2 * g->shake_t / 0.6f);
    } else if (!g->over && !g->paused && (g->danger > 0 || g->near > 0)) /* the jar trembles */
        sx = (int)(fsin(g->t * (g->danger > 0 ? 60 : 35)) * 1.6f);
    for (int i = 0; i < g->nb; ++i) draw_marble(g->b[i].t, g->b[i].x + sx, g->b[i].y + sy);

    for (int i = 0; i < MAXPOP; ++i) {
        popup *p = &g->pop[i];
        if (p->life <= 0) continue;
        char s[20] = "+";
        if (p->kind == 1) { s[0] = 'C', s[1] = 'H', s[2] = 'A', s[3] = 'I', s[4] = 'N', s[5] = ' ', s[6] = 'X'; itoa_(p->pts, s + 7); }
        else itoa_(p->pts, s + 1);
        if (p->kind == 1) { int n = 0; while (s[n]) ++n; s[n] = '!', s[n + 1] = 0; }
        int w = text_w(s), x = (int)p->x - w / 2;
        if (x < CX0 + 2) x = CX0 + 2;
        if (x + w > CX1 - 2) x = CX1 - 2 - w;
        text(x, (int)p->y - 16, s, p->kind == 1 ? 0xff8ce6 : 0xffff78);
    }

    blit(SPR_TITLE, TITLE_X, TITLE_Y);

    if (!g->over) { /* the delivery arm rides over the title */
        int ax = (int)(g->ax + 0.5f);
        fill(ax - 9, 4, ax + 9, 7, 0xffc83c);
        fill(ax - 2, 0, ax + 2, 3, 0xff7828);
        if (g->cooldown <= 0) {
            int t = g->held;
            float hy = held_y(t);
            float r = RAD[t];
            float x = clampf(g->ax, CX0 + r, CX1 - r);
            /* where it would land: the first marble its circle meets on the way down, or the floor */
            float land = CY1 - r;
            int hit = -1;
            for (int i = 0; i < g->nb; ++i) {
                body *b = &g->b[i];
                float rr = RAD[b->t] + r, dx = x - b->x;
                if (absf(dx) < rr) {
                    float cy = b->y - fsqrt(rr * rr - dx * dx);
                    if (cy < land) land = cy, hit = i;
                }
            }
            int match = hit >= 0 && g->b[hit].t == t;
            if (land > hy + 2 * r) {
                unsigned c1 = match ? 0x78ff8c : 0xffffff, c2 = match ? 0x28b450 : 0xa0a0dc;
                for (int y = (int)(hy + r + 4); y < (int)(land - r) - 2; y += 5) plot((int)(x + 0.5f), y, c1), plot((int)(x + 0.5f), y + 1, c2);
                int ri = (int)RAD[t];
                blit_ghost(SPR_M0 + t, (int)(x + 0.5f) - ri - 1, (int)(land + 0.5f) - ri - 1, match ? 120 : 80);
            }
            draw_marble(t, x, hy);
        }
    }

    char s[14];
    itoa_(g->score, s);
    text(14, 105, s, 0xffffff);
    itoa_(g->best, s);
    text(14, 151, s, 0xffffff);
    s[0] = 'X', itoa_(g->chain, s + 1);
    if (g->chain > 1) { int n = 0; while (s[n]) ++n; s[n] = '!', s[n + 1] = 0; }
    text(14, 197, s, g->chain > 1 ? 0xffff78 : 0x8c78a0);
    for (int i = 0; i < 3; ++i) blit(i < g->shakes ? SPR_BOLT_ON : SPR_BOLT_OFF, 64 + (i - 1) * 32 - 8, 248);
    draw_marble(g->next, NEXT_MX, NEXT_MY);

    if (g->flash > 0) { /* Sunset's flash of light */
        int a = (int)(256 * g->flash / 0.6f);
        shade(0, 0, W - 1, H - 1, 0xffffff, a > 230 ? 230 : a);
    }
    if (g->ring_t > 0) { /* Sunset's rainbow ring, wider each frame */
        float k = 1 - g->ring_t / 0.8f, rad = 8 + 150 * k;
        int a = (int)(256 * (1 - k));
        int n = (int)(rad * 6) + 16;
        for (int i = 0; i < n; ++i) {
            float ang = i * 2 * PI / n;
            unsigned c = hue(ang / (2 * PI) + k);
            for (int w = 0; w < 4; ++w) {
                int x = (int)(g->ring_x + fcos(ang) * (rad - w)), y = (int)(g->ring_y + fsin(ang) * (rad - w));
                if (x >= CX0 && x < CX1 && y >= CY0 - 40 && y < CY1) plot_blend(x, y, c, a);
            }
        }
    }
    for (int i = 0; i < MAXP; ++i) {
        particle *p = &g->p[i];
        if (p->life <= 0) continue;
        int a = (int)(256 * p->life / p->max), x = (int)p->x, y = (int)p->y;
        plot_blend(x, y, p->col, a);
        plot_blend(x + 1, y, p->col, a), plot_blend(x, y + 1, p->col, a), plot_blend(x + 1, y + 1, p->col, a);
    }
    if (g->over) { /* game over: the score, and the top 5 */
        shade(CX0, CY0, CX1 - 1, CY1 - 1, 0x0a0a28, 190);
        centred(94, "GAME OVER", 0xff5a5a);
        itoa_(g->score, s);
        centred(116, s, 0xffffff);
        if (g->rank == 0 && ((int)(g->over_t * 3) & 1) == 0) centred(138, "NEW BEST!", 0x78dcff);
        centred(162, "TOP 5", 0xffc83c);
        for (int i = 0; i < 5; ++i) {
            char line[16];
            line[0] = (char)('1' + i), line[1] = ' ';
            if (g->top[i] > 0) itoa_(g->top[i], line + 2);
            else line[2] = '-', line[3] = 0;
            int lit = i == g->rank;
            if (lit && ((int)(g->over_t * 3) & 1)) continue;
            text((CX0 + CX1) / 2 - 64, 184 + i * 18, line, lit ? 0x78dcff : 0xdcdcf0);
        }
        centred(276, "CENTRE", 0xffc83c);
        centred(294, "TO PLAY", 0xffc83c);
    } else if (g->paused) {
        shade(CX0, CY0, CX1 - 1, CY1 - 1, 0x0a0a28, 170);
        centred(130, "PAUSED", 0xffffff);
        centred(170, "CENTRE", 0xffc83c);
        centred(190, "TO RESUME", 0xffc83c);
    }
}

static game G;

#ifdef HOST
/* ---- host preview: a scripted game written out as PPM frames ---- */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void save_ppm(const char *dir, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; ++i) {
        unsigned c = canvas[i];
        unsigned char px[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

static int sky_log[200];
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    float total = argc > 2 ? (float)atof(argv[2]) : 120;
    rng = argc > 3 ? (unsigned)atoi(argv[3]) : 12345u;
    G.top[0] = 31920, G.top[1] = 18400, G.top[2] = 9120;
    new_game(&G, 0);
    for (int i = 0; i < 120; ++i) step(&G, 1 / 120.0f);
    render(&G), save_ppm(dir, "title");
    input(&G, "k d 218"), input(&G, "k u 218");
    float dt = 1 / 120.0f, next_drop = 0.5f, target = G.ax;
    int frame = 0, steps = 0, sunset_done = 0, shook = 0;
    float shot[] = { 3, 10, 20, 31, 45, 60, 90, 121, 180, 240, 300, 400 };
    int ns = sizeof shot / sizeof *shot, si = 0;
    for (float t = 0; t < total; t += dt, ++steps) {
        /* the "player": aims at a random spot, preferring a marble of the same kind */
        if (!G.over && t >= next_drop) {
            float rr = RAD[G.held];
            target = clampf(target, CX0 + rr, CX1 - rr);
            float d = target - G.ax;
            if (absf(d) > 1) { char m[32]; snprintf(m, sizeof m, "w %d", d > 0 ? -2 : 2); input(&G, m); }
            else {
                input(&G, "k d 218"), input(&G, "k u 218");
                next_drop = t + 0.9f;
                target = CX0 + 10 + frand() * (CX1 - CX0 - 20);
                for (int i = 0; i < G.nb; ++i)
                    if (G.b[i].t == G.next && frand() < 0.7f) { target = G.b[i].x; break; }
                if (getenv("CLUMSY")) target = CX0 + 20 + (frand() < 0.5f ? 0 : 130);
            }
        }
        if (G.over && G.over_t > 3.4f) { /* 3.4 s: the new score is in the lit half of its blink */ char name[32]; snprintf(name, sizeof name, "over_%03d", frame); render(&G); save_ppm(dir, name); input(&G, "k d 218"); ++frame; }
        if (t > 40 && t < 40 + dt) { /* a Return tap pauses; Centre carries on */
            input(&G, "k d 170"), input(&G, "k u 170");
            render(&G), save_ppm(dir, "paused");
            input(&G, "k d 218"), input(&G, "k u 218");
        }
        if (!shook && G.shakes > 0 && t > 50) { input(&G, "k d 171"); shook = 1; render(&G); }
        if (!sunset_done && t > 100 && G.nb + 2 < MAXB && !G.over) { /* show off the Sunset flash */
            body *a = &G.b[G.nb++], *b = &G.b[G.nb++];
            *a = (body){ 180, 120, 180, 120, 0, 0, 2, 0, TIERS - 1, 1 };
            *b = (body){ 243, 120, 243, 120, 0, 0, 2, 0, TIERS - 1, 1 };
            sunset_done = 1;
        }
        int tw0 = SKY.twinkle_t > 0, sh0 = SKY.shoot_t > 0;
        step(&G, dt);
        if (SKY.twinkle_t > 1.59f && !tw0) sky_log[(int)(SKY.t / 30)]++;
        if (SKY.shoot_t > 0.89f && !sh0) sky_log[(int)(SKY.t / 30)]++;
        if (shook == 1 && G.shake_t > 0.45f && G.shake_t < 0.5f) { render(&G); save_ppm(dir, "shake"); shook = 2; }
        if (sunset_done == 1 && G.flash > 0 && G.flash < 0.45f) { render(&G); save_ppm(dir, "sunset_flash"); sunset_done = 2; }
        if (si < ns && t >= shot[si]) {
            char name[32];
            snprintf(name, sizeof name, "t%04d", (int)shot[si]);
            render(&G), save_ppm(dir, name);
            printf("%s score %d marbles %d over %d chain %d shakes %d\n", name, G.score, G.nb, G.over, G.chain, G.shakes);
            ++si;
        }
    }
    /* a frame with both sky effects, for checking them */
    sky_twinkle(&SKY), sky_shoot(&SKY), SKY.twinkle_t = 0.8f, SKY.shoot_t = 0.5f;
    render(&G), save_ppm(dir, "sky");
    printf("steps %d final score %d\nsky events per 30 s:", steps, G.score);
    for (int i = 0; i < (int)(total / 30); ++i) printf(" %d", sky_log[i]);
    printf("\n");
    return 0;
}

#else
/* ---- the device: raw MIPS o32 syscalls ---- */
long sc(long n, long a, long b, long c, long d, long e, long f);
__asm__(".text\n.set noreorder\n.globl sc\nsc:\n"
        "move $2, $4\nmove $4, $5\nmove $5, $6\nmove $6, $7\n"
        "lw $7, 16($29)\nlw $8, 20($29)\nlw $9, 24($29)\n"
        "addiu $29, $29, -32\nsw $8, 16($29)\nsw $9, 20($29)\n"
        "syscall\naddiu $29, $29, 32\n"
        "beqz $7, 1f\nnop\nsubu $2, $0, $2\n1: jr $31\nnop\n.set reorder\n");

/* Linked against the Q2's own glibc and alsa-lib (tools/q2libs.sh), for the sound. The Q2's glibc
 * is nan2008, which no packaged crt1.o is, so this is the program's entry: it hands main to
 * __libc_start_main as crt1.o would. The loader leaves its rtld_fini in $2; o32 passes the first
 * four arguments in $4-$7 and the rest at 16($sp) on. */
int __libc_start_main(int (*)(int, char **, char **), int, char **, void (*)(void), void (*)(void), void (*)(void), void *);
__asm__(".text\n.set noreorder\n.globl __start\n__start:\n"
        "lui $28, %hi(_gp)\naddiu $28, $28, %lo(_gp)\n"        /* the GOT pointer */
        "move $31, $0\n"                                           /* the outermost frame */
        "lw $5, 0($29)\naddiu $6, $29, 4\n"                       /* argc, argv */
        "li $8, -8\nand $29, $29, $8\naddiu $29, $29, -32\n"     /* 8-aligned, room for the args */
        "lui $4, %hi(main)\naddiu $4, $4, %lo(main)\nmove $7, $0\n" /* main; no init */
        "sw $0, 16($29)\nsw $2, 20($29)\nsw $29, 24($29)\n"     /* no fini, rtld_fini, the stack's end */
        "lw $25, %call16(__libc_start_main)($28)\njalr $25\nnop\n"
        "1: b 1b\nnop\n.set reorder\n");
const int _IO_stdin_used = 0x20001; /* crt1.o's mark: glibc's current stdio, for alsa-lib's messages */

#define SYS_read 4003
#define SYS_write 4004
#define SYS_open 4005
#define SYS_close 4006
#define SYS_unlink 4010
#define SYS_rename 4038
#define SYS_mkdir 4039
#define SYS_ioctl 4054
#define SYS_mmap 4090
#define SYS_bind 4169
#define SYS_recv 4175
#define SYS_socket 4183
#define SYS_poll 4188
#define SYS_clock_gettime 4263
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOPAN_DISPLAY 0x4606
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0x100
#define O_TRUNC 0x200
#define O_CLOEXEC 0x80000
#define MSG_DONTWAIT 0x40

/* ---- the device's sound: alsa-lib, as Q2 Pod hands it to a game with audio=1 in its q2app
 * (q2-pod docs/librespot.md, "card games"): argv[1] is the output, plughw:0,0 (the headphone
 * jack), plug:bluealsa or usb (the card /proc/asound/cards names USB-Audio), and on Bluetooth or
 * USB argv[2] is the volume, NN for a gain the game applies or hNN to show only. The player lets
 * go of the output a moment after the firmware stops it, so the open is retried; on the jack the
 * DAC's mute and PCM mode are cleared after it, and the mute set again at the end. ---- */
typedef struct snd_pcm snd_pcm_t;
int snd_pcm_open(snd_pcm_t **, const char *, int, int);
int snd_pcm_set_params(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
long snd_pcm_writei(snd_pcm_t *, const void *, unsigned long);
int snd_pcm_recover(snd_pcm_t *, int, int);
int snd_pcm_drop(snd_pcm_t *);
int snd_pcm_close(snd_pcm_t *);
int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
int pthread_join(unsigned long, void **);
int setenv(const char *, const char *, int);
int usleep(unsigned);
#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_FORMAT_S16_LE 2
#define SND_PCM_ACCESS_RW_INTERLEAVED 3
#define EBUSY 16
#define DAC_PCM 0xc0044d1bu  /* 0: PCM mode, as the player sets it for each PCM track */
#define DAC_MUTE 0xc0044d1fu
#define PERIOD 256           /* frames: 5.8 ms; four of them buffered */
static snd_pcm_t *pcm;
static int on_jack;
static unsigned long audio_thread_id;
static volatile int audio_run;
#ifdef SELFTEST
static volatile int periods_out; /* the self-test's count */
#endif

static void dac_set(unsigned req, int v) {
    int fd = (int)sc(SYS_open, (long)"/dev/shanling_dac", O_RDWR | O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return;
    sc(SYS_ioctl, fd, req, (long)&v, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
}
static int read_flag(const char *path) { /* the firmware's int files, 1 when on; native-endian ints */
    int v = 0, fd = (int)sc(SYS_open, (long)path, O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return 0;
    long n = sc(SYS_read, fd, (long)&v, sizeof v, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    return n == sizeof v && v > 0;
}
static void usb_device(char *out) { /* "N [id]: USB-Audio - name" in /proc/asound/cards: plughw:N,0 */
    char b[1024];
    int fd = (int)sc(SYS_open, (long)"/proc/asound/cards", O_CLOEXEC, 0, 0, 0, 0), card = 1;
    long n = fd >= 0 ? sc(SYS_read, fd, (long)b, sizeof b - 1, 0, 0, 0) : 0;
    if (fd >= 0) sc(SYS_close, fd, 0, 0, 0, 0, 0);
    b[n > 0 ? n : 0] = 0;
    for (char *p = b; *p; ++p) {
        const char *k = ": USB-Audio - ", *q = p;
        while (*k && *q == *k) ++q, ++k;
        if (*k) continue;
        while (p > b && p[-1] != '\n') --p;
        const char *t = p;
        card = parse_int(&t);
        break;
    }
    const char *pre = "plughw:";
    int i = 0;
    for (; *pre; ++pre) out[i++] = *pre;
    itoa_(card, out + i);
    while (out[i]) ++i;
    out[i++] = ',', out[i++] = '0', out[i] = 0;
}
static int same(const char *a, const char *b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }
static char audio_dev[64];
/* the audio thread: opens the output (which can take seconds, so the game draws meanwhile), then
 * mixes and writes a period at a time until the game ends */
static void *audio_main(void *arg) {
    (void)arg;
    const char *dev = audio_dev;
    int err = -1;
    for (int i = 0; audio_run && i < (on_jack ? 20 : 50) && (err = snd_pcm_open(&pcm, dev, SND_PCM_STREAM_PLAYBACK, 0)); ++i)
        pcm = 0, usleep(100000);
    if (err) { pcm = 0; return 0; }
    for (int i = 0; audio_run && (err = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2,
                                                           SND_RATE, 1, 4 * PERIOD * 1000000u / SND_RATE)) == -EBUSY &&
                    !on_jack && i < 50; ++i)
        usleep(100000); /* bluealsa claims its PCM here, busy until then */
    if (err) { snd_pcm_close(pcm), pcm = 0; return 0; }
    if (on_jack) dac_set(DAC_PCM, 0), dac_set(DAC_MUTE, 0);
    short buf[PERIOD * 2];
    for (unsigned n = 0; audio_run; ++n) {
        if (n % 170 == 0) mono_on = read_flag("/tmp/q2mono"), swap_on = read_flag("/tmp/q2swap"); /* about once a second */
        mix(buf, PERIOD);
        long w = snd_pcm_writei(pcm, buf, PERIOD);
        if (w < 0 && snd_pcm_recover(pcm, (int)w, 1) < 0) break;
#ifdef SELFTEST
        if (w > 0) ++periods_out;
#endif
    }
    snd_pcm_drop(pcm);
    snd_pcm_close(pcm);
    pcm = 0;
    if (on_jack) dac_set(DAC_MUTE, 1); /* quiet until the firmware powers the DAC off */
    return 0;
}
static void audio_start(const char *dev, const char *vol) {
    if (same(dev, "usb")) usb_device(audio_dev);
    else { int i = 0; for (; dev[i] && i < 63; ++i) audio_dev[i] = dev[i]; audio_dev[i] = 0; }
    on_jack = same(audio_dev, "plughw:0,0");
    if (vol && *vol >= '0' && *vol <= '9') { const char *v = vol; out_gain = parse_int(&v) * 256 / 100; }
    setenv("LIBASOUND_THREAD_SAFE", "0", 1); /* the Q2's alsa-lib 1.1.6 deadlocks without it (q2video, Groovebox) */
    audio_run = 1;
    if (pthread_create(&audio_thread_id, 0, audio_main, 0)) audio_run = 0;
}
static void audio_stop(void) {
    if (!audio_run) return;
    audio_run = 0;
    pthread_join(audio_thread_id, 0);
}

static long long now_ms(void) {
    long ts[2];
    sc(SYS_clock_gettime, 1, (long)ts, 0, 0, 0, 0); /* CLOCK_MONOTONIC */
    return (long long)ts[0] * 1000 + ts[1] / 1000000;
}

/* the top 5, in <app dir>/userdata/scores, one a line (v1 kept one number in userdata/best);
 * userdata is kept out of every release */
static char dir_path[220], scores_path[240], scores_new[240], best_path[240], settings_path[240], settings_new[240];
static void cat(char *d, const char *a, const char *b) {
    int n = 0;
    for (; *a && n < 200; ++a) d[n++] = *a;
    for (; *b; ++b) d[n++] = *b;
    d[n] = 0;
}
static void load_scores(int *top) {
    char c[96];
    int fd = (int)sc(SYS_open, (long)scores_path, O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) fd = (int)sc(SYS_open, (long)best_path, O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return;
    long n = sc(SYS_read, fd, (long)c, sizeof c - 1, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    if (n <= 0) return;
    c[n] = 0;
    const char *p = c;
    for (int i = 0; i < 5 && *p; ++i) {
        top[i] = parse_int(&p);
        while (*p == '\n' || *p == '\r') ++p;
    }
}
/* the sound setting, in <app dir>/userdata/settings as "sound N" (0 on, 1 music off, 2 off) */
static void load_settings(void) {
    char c[64];
    int fd = (int)sc(SYS_open, (long)settings_path, O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return;
    long n = sc(SYS_read, fd, (long)c, sizeof c - 1, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    if (n < 7) return;
    c[n] = 0;
    const char *k = "sound ", *p = c;
    while (*k && *p == *k) ++p, ++k;
    if (*k) return;
    int v = parse_int(&p);
    if (v >= 0 && v <= 2) sound_mode = v;
}
static void save_settings(void) {
    char c[] = "sound 0\n";
    c[6] = (char)('0' + sound_mode);
    sc(SYS_mkdir, (long)dir_path, 0755, 0, 0, 0, 0);
    int fd = (int)sc(SYS_open, (long)settings_new, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644, 0, 0, 0);
    if (fd < 0) return;
    long w = sc(SYS_write, fd, (long)c, 8, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    if (w == 8) sc(SYS_rename, (long)settings_new, (long)settings_path, 0, 0, 0, 0);
    sound_dirty = 0;
}
static void save_scores(const int *top) {
    char c[96];
    int n = 0;
    for (int i = 0; i < 5; ++i) {
        itoa_(top[i], c + n);
        while (c[n]) ++n;
        c[n++] = '\n';
    }
    sc(SYS_mkdir, (long)dir_path, 0755, 0, 0, 0, 0);
    int fd = (int)sc(SYS_open, (long)scores_new, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644, 0, 0, 0);
    if (fd < 0) return;
    long w = sc(SYS_write, fd, (long)c, n, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    if (w == n) sc(SYS_rename, (long)scores_new, (long)scores_path, 0, 0, 0, 0);
}

void (*signal(int, void (*)(int)))(int);
static void on_term(int n) { (void)n; G.quit = 1; }

#ifdef SELFTEST
/* qemu-mipsel check of the device build: plays, renders and writes the last frame. With no
 * argument it also writes the game's mix, 90 s of it, to selftest_mix.raw (44100 Hz stereo s16);
 * given an ALSA device (tools/selftest.sh passes "null") it plays through alsa-lib instead and
 * checks that periods went out. */
int main(int argc, char **argv) {
    G.top[0] = 100;
    int mixfd = -1;
    if (argc > 1) audio_start(argv[1], argc > 2 ? argv[2] : 0);
    else mixfd = (int)sc(SYS_open, (long)"selftest_mix.raw", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    new_game(&G, 1);
    static short buf[368 * 2];
    for (int i = 0; i < 120 * 90; ++i) {
        if (i % 110 == 0) input(&G, "k d 218"), input(&G, "k u 218");
        if (i % 37 == 0) input(&G, (i / 37) % 3 ? "w -9" : "w 15");
        if (i == 120 * 60) input(&G, "k d 171");
        if (i == 120 * 30) input(&G, "k d 170"), input(&G, "k u 170"); /* pause for 2 s: the music eases out */
        if (i == 120 * 32) input(&G, "k d 218"), input(&G, "k u 218");
        step(&G, 1 / 120.0f);
        music_want = !G.paused;
        if (G.over) input(&G, "k d 218");
        if (i % 10 == 0) render(&G);
        if (mixfd >= 0) { /* 44100 / 120 = 367.5 frames a step */
            int n = 367 + (i & 1);
            mix(buf, n);
            sc(SYS_write, mixfd, (long)buf, n * 4, 0, 0, 0);
        } else if (i % 120 == 0) usleep(20000); /* give the audio thread time */
    }
    if (mixfd >= 0) sc(SYS_close, mixfd, 0, 0, 0, 0, 0);
    int fd = (int)sc(SYS_open, (long)"selftest.raw", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    sc(SYS_write, fd, (long)canvas, sizeof canvas, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    audio_stop();
    if (argc > 1 && periods_out < 10) return 3;
    return G.score > 0 ? 0 : 2;
}
#else
int main(int argc, char **argv) {
    unsigned var[40], fix[17];
    int fb = (int)sc(SYS_open, (long)"/dev/fb0", O_RDWR | O_CLOEXEC, 0, 0, 0, 0);
    if (fb < 0 || sc(SYS_ioctl, fb, FBIOGET_VSCREENINFO, (long)var, 0, 0, 0) ||
        sc(SYS_ioctl, fb, FBIOGET_FSCREENINFO, (long)fix, 0, 0, 0))
        return 1;
    unsigned line = fix[11] / 4, y0 = var[5], back = y0 ? 0 : W;
    /* the Q2's panel: 320 x 375 portrait, 32 bpp, red at 16, two pages */
    if (var[0] != H || var[1] != W || var[3] < 2 * W || var[6] != 32 || var[8] != 16 || line < H ||
        2 * W * line * 4 > fix[5])
        return 1;
    unsigned *mem = (unsigned *)sc(SYS_mmap, 0, (long)fix[5], 3, 1, fb, 0); /* RW, MAP_SHARED */
    if ((long)mem < 0 && (long)mem > -4096) return 1;

    struct { unsigned short family; char path[108]; } addr = { 1, INPUT_SOCK }; /* AF_UNIX */
    int sock = (int)sc(SYS_socket, 1, 1, 0, 0, 0, 0); /* SOCK_DGRAM, MIPS numbering */
    sc(SYS_unlink, (long)INPUT_SOCK, 0, 0, 0, 0, 0);
    if (sock >= 0) sc(SYS_bind, sock, (long)&addr, sizeof addr, 0, 0, 0);
    signal(15, on_term); /* SIGTERM: the firmware's quit; end the frame, close the sound */
    if (argc > 1) audio_start(argv[1], argc > 2 ? argv[2] : 0); /* no arguments: firmware without audio=1, music plays on */

    /* Q2_APP_DIR from the environment, else the binary's own folder */
    const char *app = 0;
    for (char **e = argv + argc + 1; *e; ++e) {
        const char *v = *e, *k = "Q2_APP_DIR=";
        while (*k && *v == *k) ++v, ++k;
        if (!*k) app = v;
    }
    char own[200];
    if (!app) {
        int n = 0, slash = -1;
        const char *a0 = argc > 0 ? argv[0] : "";
        for (; a0[n] && n < 199; ++n) { own[n] = a0[n]; if (a0[n] == '/') slash = n; }
        own[slash > 0 ? slash : 0] = 0;
        if (slash < 0) own[0] = '.', own[1] = 0;
        app = own;
    }
    cat(dir_path, app, "/userdata");
    cat(best_path, app, "/userdata/best");
    cat(settings_path, app, "/userdata/settings");
    cat(settings_new, app, "/userdata/settings.new");
    cat(scores_path, app, "/userdata/scores");
    cat(scores_new, app, "/userdata/scores.new");

    rng ^= (unsigned)now_ms() * 2654435761u;
    if (!rng) rng = 1;
    load_scores(G.top);
    load_settings();
    new_game(&G, 0);
    long long last = now_ms(), acc = 0, next = last;
    while (!G.quit) {
        long long t = now_ms();
        int wait = next > t ? (int)(next - t) : 0;
        struct { int fd; short events, revents; } p = { sock, 1, 0 };
        sc(SYS_poll, (long)&p, sock >= 0, wait, 0, 0, 0);
        char msg[64];
        for (long n; sock >= 0 && (n = sc(SYS_recv, sock, (long)msg, sizeof msg - 1, MSG_DONTWAIT, 0, 0)) > 0;)
            msg[n] = 0, input(&G, msg);
        t = now_ms();
        if (t < next) continue;
        acc += t - last, last = t;
        if (acc > 100) acc = 100; /* after a stall, no catching up in one go */
        for (; acc >= 8; acc -= 8) step(&G, 0.008f);
        if (G.best_dirty) save_scores(G.top), G.best_dirty = 0;
        if (sound_dirty && G.mode == 1) save_settings(); /* the start screen's choice, once a game starts */
        music_want = !G.paused;
        render(&G);
        /* turned clockwise onto the portrait panel: view (x, y) is panel (H-1-y, x) */
        unsigned *page = mem + back * line;
        for (int py = 0; py < W; ++py) {
            unsigned *row = page + py * line;
            const unsigned *src = canvas + (H - 1) * W + py;
            for (int px = 0; px < H; ++px, src -= W) row[px] = *src | 0xff000000u; /* opaque: the panel's layer reads alpha */
        }
        var[5] = back;
        sc(SYS_ioctl, fb, FBIOPAN_DISPLAY, (long)var, 0, 0, 0);
        back = back ? 0 : W;
        next = t + 16;
    }
    audio_stop();
    if (G.best_dirty) save_scores(G.top);
    if (sound_dirty) save_settings();
    if (var[5] != y0) var[5] = y0, sc(SYS_ioctl, fb, FBIOPAN_DISPLAY, (long)var, 0, 0, 0);
    sc(SYS_unlink, (long)INPUT_SOCK, 0, 0, 0, 0, 0);
    return 0;
}
#endif
#endif
