/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  iconv per Kodi: quella della libc VitaSDK non contiene nessuna codifica.
 *  Supporta UTF-8, UTF-16, UTF-32 e i charset a un byte. Non i multibyte asiatici.
 */
#include "Charsets.inc"

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { UTF8, U16LE, U16BE, U32LE, U32BE, LATIN1, ASCII, TABLE };
typedef struct { int kind; int bom; const Charset* table; } Enc;
typedef struct { Enc from, to; int translit, ignore, started; } Conv;

static int find(const char* full, Enc* e, int* translit, int* ignore)
{
  static const struct { const char* n; int k; int bom; } fixed[] = {
      {"UTF-8", UTF8, 0}, {"UTF8", UTF8, 0}, {"", UTF8, 0}, {"UTF-8-MAC", UTF8, 0},
      {"UTF-16LE", U16LE, 0}, {"UTF-16BE", U16BE, 0}, {"UTF-16", U16LE, 1},
      {"UCS-2LE", U16LE, 0}, {"UCS-2BE", U16BE, 0}, {"UCS-2", U16LE, 0},
      {"UTF-32LE", U32LE, 0}, {"UTF-32BE", U32BE, 0}, {"UTF-32", U32LE, 1},
      {"UCS-4LE", U32LE, 0}, {"UCS-4BE", U32BE, 0}, {"WCHAR_T", U32LE, 0},
      {"ISO-8859-1", LATIN1, 0}, {"LATIN1", LATIN1, 0}, {"ASCII", ASCII, 0}, {"US-ASCII", ASCII, 0}};
  char n[32];
  const char* s = strstr(full, "//");
  size_t l = s ? (size_t)(s - full) : strlen(full);
  if (l >= sizeof(n))
    return -1;
  memcpy(n, full, l);
  n[l] = 0;
  if (s && strcasestr(s, "//TRANSLIT"))
    *translit = 1;
  if (s && strcasestr(s, "//IGNORE"))
    *ignore = 1;
  e->table = NULL;
  for (size_t i = 0; i < sizeof(fixed) / sizeof(*fixed); i++)
    if (!strcasecmp(n, fixed[i].n))
    {
      e->kind = fixed[i].k;
      e->bom = fixed[i].bom;
      return 0;
    }
  for (size_t i = 0; i < sizeof(g_charsets) / sizeof(*g_charsets); i++)
    for (int k = 0; k < 3 && g_charsets[i].names[k]; k++)
      if (!strcasecmp(n, g_charsets[i].names[k]))
      {
        e->kind = TABLE;
        e->bom = 0;
        e->table = &g_charsets[i];
        return 0;
      }
  return -1;
}

void* vita_iconv_open(const char* to, const char* from)
{
  Conv* c = calloc(1, sizeof(*c));
  int unused = 0;
  if (!c)
    return (void*)-1;
  if (find(to, &c->to, &c->translit, &c->ignore) < 0 || find(from, &c->from, &unused, &unused) < 0)
  {
    free(c);
    errno = EINVAL;
    return (void*)-1;
  }
  return c;
}

int vita_iconv_close(void* cd)
{
  free(cd);
  return 0;
}

/* >0 byte letti, 0 = sequenza incompleta, -1 = non valida */
static int decode(const Enc* e, const unsigned char* p, size_t n, uint32_t* out)
{
  switch (e->kind)
  {
    case UTF8:
    {
      if (p[0] < 0x80)
      {
        *out = p[0];
        return 1;
      }
      const int len = p[0] >= 0xF0 && p[0] <= 0xF4 ? 4 : p[0] >= 0xE0 && p[0] < 0xF0 ? 3 : p[0] >= 0xC2 && p[0] < 0xE0 ? 2 : 0;
      if (!len)
        return -1;
      uint32_t c = p[0] & (0xFF >> (len + 1));
      for (int i = 1; i < len; i++)
      {
        if ((size_t)i >= n)
          return 0;
        if ((p[i] & 0xC0) != 0x80)
          return -1;
        c = c << 6 | (p[i] & 0x3F);
        if (i == 1 && ((p[0] == 0xE0 && p[1] < 0xA0) || (p[0] == 0xED && p[1] > 0x9F) ||
                       (p[0] == 0xF0 && p[1] < 0x90) || (p[0] == 0xF4 && p[1] > 0x8F)))
          return -1;
      }
      *out = c;
      return len;
    }
    case U16LE:
    case U16BE:
    {
      const int b = e->kind == U16BE;
      if (n < 2)
        return 0;
      uint32_t a = p[b] | p[!b] << 8;
      if (a >= 0xDC00 && a < 0xE000)
        return -1;
      if (a >= 0xD800 && a < 0xDC00)
      {
        if (n < 4)
          return 0;
        const uint32_t d = p[2 + b] | p[2 + !b] << 8;
        if (d < 0xDC00 || d > 0xDFFF)
          return -1;
        *out = 0x10000 + ((a - 0xD800) << 10) + (d - 0xDC00);
        return 4;
      }
      *out = a;
      return 2;
    }
    case U32LE:
    case U32BE:
      if (n < 4)
        return 0;
      *out = e->kind == U32LE ? p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24
                              : p[3] | p[2] << 8 | p[1] << 16 | (uint32_t)p[0] << 24;
      return *out > 0x10FFFF || (*out >= 0xD800 && *out < 0xE000) ? -1 : 4;
    case LATIN1:
      *out = p[0];
      return 1;
    case ASCII:
      *out = p[0];
      return p[0] < 0x80 ? 1 : -1;
    default:
      *out = p[0] < 0x80 ? p[0] : e->table->high[p[0] - 0x80];
      return *out || !p[0] ? 1 : -1;
  }
}

/* byte scritti in b, oppure -1 se il carattere non esiste nella codifica */
static int encode(const Enc* e, uint32_t c, unsigned char* b)
{
  switch (e->kind)
  {
    case UTF8:
      if (c < 0x80)
      {
        b[0] = c;
        return 1;
      }
      if (c < 0x800)
      {
        b[0] = 0xC0 | c >> 6;
        b[1] = 0x80 | (c & 63);
        return 2;
      }
      if (c < 0x10000)
      {
        b[0] = 0xE0 | c >> 12;
        b[1] = 0x80 | (c >> 6 & 63);
        b[2] = 0x80 | (c & 63);
        return 3;
      }
      b[0] = 0xF0 | c >> 18;
      b[1] = 0x80 | (c >> 12 & 63);
      b[2] = 0x80 | (c >> 6 & 63);
      b[3] = 0x80 | (c & 63);
      return 4;
    case U16LE:
    case U16BE:
    {
      const int be = e->kind == U16BE;
      uint32_t u[2] = {c, 0};
      int n = 1;
      if (c >= 0x10000)
      {
        u[0] = 0xD800 + ((c - 0x10000) >> 10);
        u[1] = 0xDC00 + ((c - 0x10000) & 0x3FF);
        n = 2;
      }
      for (int i = 0; i < n; i++)
      {
        b[i * 2 + be] = u[i] & 0xFF;
        b[i * 2 + !be] = u[i] >> 8;
      }
      return n * 2;
    }
    case U32LE:
    case U32BE:
      for (int i = 0; i < 4; i++)
        b[e->kind == U32LE ? i : 3 - i] = c >> (8 * i);
      return 4;
    case LATIN1:
    case ASCII:
      b[0] = c;
      return c < (e->kind == ASCII ? 0x80u : 0x100u) ? 1 : -1;
    default:
      b[0] = c;
      if (c < 0x80)
        return 1;
      for (int i = 0; i < 128; i++)
        if (e->table->high[i] == c)
        {
          b[0] = 0x80 + i;
          return 1;
        }
      return -1;
  }
}

size_t vita_iconv(void* cd, char** in, size_t* inLeft, char** out, size_t* outLeft)
{
  Conv* c = cd;
  size_t lossy = 0;
  if (!in || !*in)
  {
    c->started = 0;
    return 0;
  }
  if (!c->started && *inLeft)
  {
    uint32_t first;
    if (c->from.bom)
    {
      const int n = decode(&c->from, (unsigned char*)*in, *inLeft, &first);
      if (n > 0 && first == 0xFEFF)
      {
        *in += n;
        *inLeft -= n;
      }
      else if (c->from.kind == U16LE && *inLeft >= 2 && (unsigned char)(*in)[0] == 0xFE && (unsigned char)(*in)[1] == 0xFF)
      {
        c->from.kind = U16BE;
        *in += 2;
        *inLeft -= 2;
      }
    }
    if (c->to.bom)
    {
      unsigned char b[4];
      const int n = encode(&c->to, 0xFEFF, b);
      if (*outLeft < (size_t)n)
      {
        errno = E2BIG;
        return (size_t)-1;
      }
      memcpy(*out, b, n);
      *out += n;
      *outLeft -= n;
    }
    c->started = 1;
  }
  while (*inLeft)
  {
    uint32_t ch;
    unsigned char b[4];
    const int r = decode(&c->from, (const unsigned char*)*in, *inLeft, &ch);
    if (r <= 0)
    {
      errno = r ? EILSEQ : EINVAL;
      return (size_t)-1;
    }
    int w = encode(&c->to, ch, b);
    if (w < 0)
    {
      if (c->translit)
        w = encode(&c->to, '?', b);
      else if (c->ignore)
        w = 0;
      else
      {
        errno = EILSEQ;
        return (size_t)-1;
      }
      lossy++;
    }
    if (*outLeft < (size_t)w)
    {
      errno = E2BIG;
      return (size_t)-1;
    }
    memcpy(*out, b, w);
    *in += r;
    *inLeft -= r;
    *out += w;
    *outLeft -= w;
  }
  return lossy;
}
