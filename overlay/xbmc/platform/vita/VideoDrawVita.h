/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "system_gl.h"
#include "utils/Geometry.h"

#include <memory>
#include <vector>

extern "C"
{
#include <libavutil/pixfmt.h>
}

class CRenderSystemGLES;
class CConvertMatrix;
struct SwsContext;

/* Disegno del video sulla Vita. vitaGL segnala "compilati" anche gli shader che non lo sono, quindi quelli
 * di Kodi (matrici, conversione dei colori, deinterlacciamento) potevano lasciare lo schermo nero in silenzio.
 *  GPU:        tre piani YUV e uno shader minimo, scritto come quelli dell'interfaccia
 *  Compatible: conversione sul processore (NEON) e disegno con lo shader stesso dell'interfaccia
 * In automatico si parte dalla GPU, si rilegge un pezzo di schermo e se e' nero si passa all'altro. */
class CVideoDrawVita
{
public:
  struct Image
  {
    unsigned char* plane[3];
    int stride[3];
    int width, height;
    AVPixelFormat format;
    AVColorSpace space;
    bool fullRange;
  };

  CVideoDrawVita();
  ~CVideoDrawVita();

  void SetFormat(AVPixelFormat format);
  bool IsCompatible() const { return m_compatible; }

  /* Solo per Compatible: converte e carica il fotogramma nella casella "index". */
  bool Upload(int index, const Image& image);

  /* "yuv": texture dei tre piani (GPU). "rect": parte da mostrare, 0-1. "dest": i quattro angoli sullo schermo.
   * Restituisce true se si e' appena passati a Compatible: i fotogrammi vanno ricaricati. */
  bool Draw(CRenderSystemGLES* render, int index, const GLuint* yuv, const Image& image, const CRect& rect,
            const CPoint* dest, float alpha, float black, float contrast, bool limitedOutput);
  void Release();

private:
  struct Slot
  {
    GLuint texture = 0;
    int width = 0, height = 0;
    float used = 1;
    bool valid = false;
  };
  class Program;

  bool DrawGpu(const GLuint* yuv, const Image& image, const CRect& rect, const CPoint* dest, float alpha,
               float black, float contrast, bool limitedOutput);
  bool DrawCompatible(CRenderSystemGLES* render, int index, const CRect& rect, const CPoint* dest, float alpha);
  bool IsBlack(const Image& image, const CRect& rect, const CPoint* dest);
  void SwitchToCompatible(const char* why);

  std::unique_ptr<Program> m_program;
  std::unique_ptr<CConvertMatrix> m_matrix;
  std::vector<Slot> m_slots;
  std::vector<unsigned char> m_memory;
  SwsContext* m_sws = nullptr;
  bool m_compatible = false;
  bool m_onlyCompatible = false;
  int m_frames = 0;
  int m_blackChecks = 0;
  bool m_decided = false;
};
