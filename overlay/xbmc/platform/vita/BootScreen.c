/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
/* Build with -DBOOT_PREVIEW on a PC to write the frames to a pipe: see tools/boot-preview.sh. */
#include "BootScreen.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 960
#define H 544

typedef struct
{
  int w, h;
  const uint8_t* px; /* RGBA, alpha already multiplied */
} Image;
typedef struct
{
  int16_t w, h, x, y, advance, pad;
  uint32_t at;
} Glyph;
typedef struct
{
  const Glyph* g; /* characters 32 to 126 */
  const uint8_t* px;
} Font;

enum { LOGO, SYMBOL, ICON, TITLE, SMALL_LOGO, IMAGES };
static Image images[IMAGES];
static Font fonts[2];
static uint8_t* assets;
static uint32_t *back, *canvas; /* the still background, and the frame being drawn */

static struct
{
  char name[64], detail[96], hint[48];
  float from, to, fraction;
  int count, full;
} state;
static struct
{
  float total, item, since;
  int count;
} shown;

/* ---------- drawing ---------- */

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease(float v) { v = clamp01(v); return v * v * (3 - 2 * v); }
static uint32_t noise(uint32_t v) { v ^= v << 13; v ^= v >> 17; v ^= v << 5; return v * 2654435761u; }

/* One row of an image. mask keeps some of the colours: it makes the coloured shadows of the glitch. */
static void row(const Image* m, int sy, int x, int y, int alpha, uint32_t mask)
{
  if (y < 0 || y >= H || sy < 0 || sy >= m->h)
    return;
  int from = x < 0 ? -x : 0, to = x + m->w > W ? W - x : m->w;
  const uint8_t* s = m->px + (sy * m->w + from) * 4;
  uint32_t* d = canvas + y * W + x + from;
  for (int i = from; i < to; i++, s += 4, d++)
  {
    if (!s[3])
      continue;
    const uint32_t a = s[3] * alpha >> 8, k = 256 - a - (a >> 7), c = *d;
    const uint32_t rb = ((c & 0xff00ff) * k >> 8) & 0xff00ff, g = ((c & 0xff00) * k >> 8) & 0xff00;
    const uint32_t add = (s[0] * alpha >> 8) | (s[1] * alpha >> 8) << 8 | (s[2] * alpha >> 8) << 16;
    *d = (rb | g) + (add & mask);
  }
}

static void image(const Image* m, int x, int y, float alpha)
{
  const int a = (int)(clamp01(alpha) * 256);
  for (int i = 0; a > 0 && i < m->h; i++)
    row(m, i, x, y + i, a, 0xffffff);
}

/* Bands of the picture slip sideways, with cyan and magenta shadows. power: 0 to 1 */
static void glitch(const Image* m, int x, int y, float alpha, float power, int frame)
{
  if (power <= 0.01f)
  {
    image(m, x, y, alpha);
    return;
  }
  int band = 0, slip = 0, lost = 0;
  uint32_t r = noise(frame / 2 * 7919 + 17);
  const int ghost = 3 + (int)(power * 14), a = (int)(clamp01(alpha) * 256);
  for (int i = 0; i < m->h; i++)
  {
    if (--band < 0)
    {
      r = noise(r + i + 1);
      band = 6 + r % 34;
      slip = (r >> 8) % 100 < power * 75 ? (int)(((int)((r >> 16) % 200) - 100) * power) : 0;
      lost = (r >> 24) < power * power * 90;
    }
    if (lost)
      continue;
    row(m, i, x + slip - ghost, y + i, a / 2, 0xffff00);
    row(m, i, x + slip + ghost, y + i, a / 2, 0xff00ff);
    row(m, i, x + slip, y + i, a, 0xffffff);
  }
}

static void blend(int x, int y, uint32_t c, int a)
{
  if (x < 0 || y < 0 || x >= W || y >= H || a <= 0)
    return;
  uint32_t* d = canvas + y * W + x;
  const uint32_t k = 256 - a;
  *d = ((((*d & 0xff00ff) * k + (c & 0xff00ff) * a) >> 8) & 0xff00ff) |
       ((((*d & 0xff00) * k + (c & 0xff00) * a) >> 8) & 0xff00);
}

static void box(int x, int y, int w, int h, uint32_t c, int a)
{
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++)
      blend(i, j, c, a);
}

static void dot(float cx, float cy, float r, uint32_t c, float alpha)
{
  for (int y = (int)(cy - r); y <= cy + r + 1; y++)
    for (int x = (int)(cx - r); x <= cx + r + 1; x++)
    {
      const float d = 1 - sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy)) / r;
      if (d > 0)
        blend(x, y, d > 0.55f ? 0xffffff : c, (int)(clamp01(d * 1.6f) * alpha * 256));
    }
}

static int width(const Font* f, const char* s)
{
  int w = 0;
  for (; *s; s++)
    w += f->g[(uint8_t)(*s < 32 || *s > 126 ? '?' : *s) - 32].advance;
  return w;
}

/* y is the baseline. The text ends with "..." where it would pass "limit". */
static void text(const Font* f, int x, int y, const char* s, uint32_t c, float alpha, int limit)
{
  char cut[100];
  if (width(f, s) > limit)
  {
    snprintf(cut, sizeof(cut) - 4, "%s", s);
    size_t n = strlen(cut);
    while (n > 0 && width(f, cut) > limit - width(f, "..."))
      cut[--n] = 0;
    strcat(cut, "...");
    s = cut;
  }
  const int a = (int)(clamp01(alpha) * 256);
  for (; *s; s++)
  {
    const Glyph* g = &f->g[(uint8_t)(*s < 32 || *s > 126 ? '?' : *s) - 32];
    for (int j = 0; j < g->h; j++)
      for (int i = 0; i < g->w; i++)
        blend(x + g->x + i, y + g->y + j, c, f->px[g->at + j * g->w + i] * a >> 8);
    x += g->advance;
  }
}

/* A bar with a bright head. Colours are 0xBBGGRR. */
static void bar(int x, int y, int w, int h, float value, uint32_t c, float alpha)
{
  const int full = (int)(w * clamp01(value));
  box(x, y, w, h, 0xffffff, (int)(alpha * 30));
  box(x, y, full, h, c, (int)(alpha * 256));
  for (int i = 0; i < 46 && i < full; i++)
    box(x + full - 1 - i, y, 1, h, 0xffffff, (int)(alpha * (46 - i) * 3.4f));
}

#define TEAL 0xaea81au
#define CYAN 0xfecA7au
#define GREY 0xb6b0a0u
#define WHITE 0xf0f0f0u

static void background(void)
{
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
    {
      const float dx = (x - 480) / 620.0f, dy = (y - 200) / 400.0f, d = dx * dx + dy * dy;
      float l = d < 1 ? (1 - d) * (1 - d) : 0;
      const float grain = (noise(y * W + x + 1) >> 24) / 255.0f - 0.5f;
      const float line = (x % 48 == 0 || y % 48 == 32) ? 5 : 0;
      const int r = (int)(5 + 6 * l + grain * 2 + line * 0.4f), g = (int)(10 + 38 * l + grain * 2 + line),
                b = (int)(14 + 50 * l + grain * 2 + line);
      back[y * W + x] = 0xff000000u | (b < 0 ? 0 : b) << 16 | (g < 0 ? 0 : g) << 8 | (r < 0 ? 0 : r);
    }
}

static void draw(float t, float dt, int frame, int leaving)
{
  memcpy(canvas, back, W * H * 4);
  const float change = 2.5f; /* seconds: from the SPDW Factory logo to Codi on Vita */

  if (t < change + 0.35f)
  {
    const float in = clamp01(t / 0.75f), out = clamp01((t - change) / 0.35f);
    float power = (1 - ease(in)) + out;
    if (t > 1.55f && t < 1.72f)
      power += 0.35f;
    const Image* m = &images[LOGO];
    glitch(m, (W - m->w) / 2, 205 - m->h / 2, ease(t / 0.3f) * (1 - out), power, frame);
  }
  if (t > change)
  {
    const float in = ease((t - change) / 0.6f);
    const Image *k = &images[ICON], *n = &images[TITLE];
    const int cx = 480, cy = 134;
    image(k, cx - k->w / 2, cy - k->h / 2, in);
    glitch(n, cx - n->w / 2, 252 + (int)((1 - in) * 22), in, 1 - clamp01((t - change) / 0.45f), frame);
    for (int i = 0; i < 90; i++) /* the orbit, then the particle and its tail */
      dot(cx + cosf(i * 0.0698f) * 118, cy + sinf(i * 0.0698f) * 118, 1.3f, CYAN, in * 0.35f);
    for (int i = 13; i >= 0; i--)
    {
      const float a = t * 2.6f - i * 0.085f;
      dot(cx + cosf(a) * 118, cy + sinf(a) * 118, 11 - i * 0.65f, CYAN, in * (i ? 0.55f - i * 0.036f : 1));
    }
    image(&images[SYMBOL], 40, 24, in * 0.95f);
    image(&images[SMALL_LOGO], W - 40 - images[SMALL_LOGO].w, 22, in * 0.95f);
  }

  /* the element */
  if (state.count != shown.count)
  {
    shown.count = state.count;
    shown.item = shown.since = 0;
  }
  shown.since += dt;
  const float quick = clamp01(dt * 9);
  const float item = state.full ? 1 : state.fraction >= 0 ? state.fraction : 0.92f * (1 - expf(-shown.since / 2.2f));
  shown.item += (item - shown.item) * quick;
  const float total = state.full ? 1 : state.from + (state.to - state.from) * item;
  if (total > shown.total)
    shown.total += (total - shown.total) * quick;

  const float a = ease((t - 0.25f) / 0.5f);
  const int x = 130, w = W - 2 * x;
  char percent[24];
  snprintf(percent, sizeof(percent), "%d%%", (int)(shown.item * 100 + 0.5f));
  text(&fonts[1], x, 398, state.name, WHITE, a, w - 80);
  text(&fonts[0], x + w - width(&fonts[0], percent), 398, percent, CYAN, a, 100);
  bar(x, 408, w, 5, shown.item, CYAN, a);
  text(&fonts[0], x, 433, state.detail, GREY, a, w);

  snprintf(percent, sizeof(percent), "%d%%", (int)(shown.total * 100 + 0.5f));
  text(&fonts[0], x, 471, leaving ? "Ready" : "Loading Codi", GREY, a, w);
  text(&fonts[1], x + w - width(&fonts[1], percent), 471, percent, WHITE, a, 100);
  bar(x, 481, w, 12, shown.total, TEAL, a);
  text(&fonts[0], x + w - width(&fonts[0], state.hint), 520, state.hint, GREY, a, w);
}

static int load(const char* path)
{
  FILE* f = fopen(path, "rb");
  uint32_t head[2] = {0, 0};
  if (!f)
    return 0;
  if (fread(head, 4, 2, f) != 2 || head[0] != 0x31425053 || head[1] > 8u << 20 || !(assets = malloc(head[1])) ||
      fread(assets, 1, head[1], f) != head[1])
  {
    fclose(f);
    free(assets);
    assets = NULL;
    return 0;
  }
  fclose(f);
  const uint8_t* p = assets;
  for (int i = 0; i < IMAGES; i++)
  {
    const int32_t* size = (const int32_t*)p;
    images[i] = (Image){size[0], size[1], p + 8};
    p += 8 + size[0] * size[1] * 4;
  }
  for (int i = 0; i < 2; i++)
  {
    const uint32_t bytes = *(const uint32_t*)p;
    fonts[i] = (Font){(const Glyph*)(p + 4), p + 4 + 95 * sizeof(Glyph)};
    p += 4 + 95 * sizeof(Glyph) + bytes;
  }
  back = malloc(W * H * 4);
  canvas = malloc(W * H * 4);
  if (back && canvas)
    background();
  return back && canvas;
}

static void setStep(int percent, const char* name)
{
  state.from = state.to;
  state.to = percent / 100.0f;
  if (state.to < state.from)
    state.to = state.from;
  state.fraction = -1;
  state.detail[0] = 0;
  snprintf(state.name, sizeof(state.name), "%s", name);
  state.count++;
}

#ifdef BOOT_PREVIEW
/* a made-up start of about 12 seconds */
int main(int argc, char** argv)
{
  static const struct { float at; int to; const char *name, *detail; } s[] = {
      {0, 3, "Console settings", ""}, {0.6f, 8, "Network", ""}, {1.2f, 22, "Core services", "pvr.iptvsimple"},
      {3.2f, 28, "Graphics", ""}, {4, 38, "Databases", "MyVideos131"}, {5, 58, "Checking repositories", "repository.xbmc.org"},
      {7, 70, "Updating add-ons and dependencies", "Pluto TV 0.7.13 - downloading"}, {9, 84, "Skin", "Home.xml"},
      {10.5f, 97, "TV channels", ""}};
  if (argc < 2 || !load(argv[1]))
    return 1;
  unsigned next = 0;
  for (int i = 0; i < 25 * 12.6f; i++)
  {
    const float t = i / 25.0f;
    if (next < sizeof(s) / sizeof(*s) && t >= s[next].at)
    {
      setStep(s[next].to, s[next].name);
      snprintf(state.detail, sizeof(state.detail), "%s", s[next].detail);
      snprintf(state.hint, sizeof(state.hint), "%s", next == 5 || next == 6 ? "Circle: skip the update" : "");
      next++;
    }
    if (next == 7)
      state.fraction = clamp01((t - 7) / 1.8f);
    if (t > 12)
      state.full = 1;
    draw(t, 0.04f, i, state.full);
    fwrite(canvas, 4, W * H, stdout);
  }
  return 0;
}
#else
#include "BootLog.h"

#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#define FRAME_BYTES 0x200000
static SceUID thread = -1, memory = -1, lock = -1;
static uint8_t* frames;
static volatile int leaving, stop;

static void drawLoop(void)
{
  const uint64_t begin = sceKernelGetProcessTimeWide();
  uint64_t before = begin, end = 0, busy = 0;
  int frame = 0;
  for (; !stop; frame++)
  {
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (leaving && !end)
      end = now + 350000; /* time for the bars to fill */
    if (end && now >= end)
      break;
    if (lock >= 0)
      sceKernelWaitSema(lock, 1, NULL);
    draw((now - begin) / 1e6f, (now - before) / 1e6f, frame, leaving);
    if (lock >= 0)
      sceKernelSignalSema(lock, 1);
    before = now;
    uint8_t* to = frames + (frame & 1) * FRAME_BYTES;
    memcpy(to, canvas, W * H * 4);
    busy += sceKernelGetProcessTimeWide() - now;
    const SceDisplayFrameBuf fb = {sizeof(fb), to, W, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, W, H};
    if (!stop)
      sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStartMulti(2); /* 30 frames a second at most */
  }
  vita_bootlog("boot screen: %d frames, %d ms each", frame, frame ? (int)(busy / 1000 / frame) : 0);
}

static int run(SceSize size, void* data)
{
  (void)size;
  (void)data;
  drawLoop();
  return sceKernelExitThread(0);
}

void vita_boot_start(void)
{
  if (!load("app0:media/boot.bin"))
  {
    vita_bootlog("boot screen: no pictures");
    return;
  }
  memory = sceKernelAllocMemBlock("boot screen", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * FRAME_BYTES, NULL);
  if (memory < 0 || sceKernelGetMemBlockBase(memory, (void**)&frames) < 0)
  {
    vita_bootlog("boot screen: no memory, 0x%08X", memory);
    vita_boot_free();
    return;
  }
  lock = sceKernelCreateSema("boot screen", 0, 1, 1, NULL);
  thread = sceKernelCreateThread("Boot screen", run, 143, 64 * 1024, 0, 0, NULL);
  if (thread >= 0)
    sceKernelStartThread(thread, 0, NULL);
}

static int take(void) { return thread >= 0 && lock >= 0 && sceKernelWaitSema(lock, 1, NULL) >= 0; }
static void give(void) { sceKernelSignalSema(lock, 1); }

void vita_boot_step(int percent, const char* name)
{
  vita_bootlog("loading: %s", name);
  if (!take())
    return;
  setStep(percent, name);
  give();
}

void vita_boot_item(float fraction, const char* detail)
{
  if (!take())
    return;
  if (fraction >= 0)
    state.fraction = clamp01(fraction);
  if (detail)
    snprintf(state.detail, sizeof(state.detail), "%s", detail);
  give();
}

void vita_boot_hint(const char* text)
{
  if (!take())
    return;
  snprintf(state.hint, sizeof(state.hint), "%s", text);
  give();
}

static void end(void)
{
  if (thread < 0)
    return;
  const SceUID t = thread;
  if (t != sceKernelGetThreadId())
    sceKernelWaitThreadEnd(t, NULL, NULL);
  thread = -1;
  sceKernelDeleteThread(t);
}

void vita_boot_finish(void)
{
  if (take())
  {
    state.full = 1;
    state.detail[0] = 0;
    give();
  }
  leaving = 1;
  end();
}

void vita_boot_stop(void)
{
  stop = 1;
  end();
}

int vita_boot_free(void)
{
  if (thread >= 0)
    return 0;
  SceDisplayFrameBuf fb = {sizeof(fb)};
  if (memory >= 0 && frames && sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) >= 0 &&
      (uint8_t*)fb.base >= frames && (uint8_t*)fb.base < frames + 2 * FRAME_BYTES)
    return 0; /* still on the display */
  if (memory >= 0)
    sceKernelFreeMemBlock(memory);
  if (lock >= 0)
    sceKernelDeleteSema(lock);
  memory = lock = -1;
  free(assets);
  free(back);
  free(canvas);
  assets = NULL;
  back = canvas = NULL;
  return 1;
}
#endif
