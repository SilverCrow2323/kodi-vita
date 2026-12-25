/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "VideoDrawVita.h"

#include "BootLog.h"
#include "cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.h"
#include "guilib/Shader.h"
#include "rendering/MatrixGL.h"
#include "rendering/gles/RenderSystemGLES.h"

#include <algorithm>
#include <cstddef>

extern "C"
{
#include <libswscale/swscale.h>
extern int vita_video_output; // 0 automatico, 1 GPU, 2 Compatible
int vita_video_failed = 0;    // la GPU ha gia' dato nero in questa sessione: non riprovarci a ogni video
int vita_video_used = 0;      // per il menu: 0 nessun video finora, 1 GPU, 2 Compatible
}

namespace
{
/* Stessa disposizione dei vertici dell'interfaccia: un solo blocco, posizione e coordinate insieme. */
struct Vertex
{
  float x, y, z;
  float u, v;
};
constexpr GLushort INDICES[] = {0, 1, 2, 2, 3, 0};

void Fill(Vertex* q, const CRect& r, const CPoint* dest, float used)
{
  const float u[] = {r.x1, r.x2, r.x2, r.x1}, v[] = {r.y1, r.y1, r.y2, r.y2};
  for (int i = 0; i < 4; i++)
    q[i] = {dest[i].x, dest[i].y, 0.0f, u[i] * used, v[i]};
}

void DrawQuad(const Vertex* q, GLint position, GLint coordinates)
{
  glVertexAttribPointer(position, 3, GL_FLOAT, 0, sizeof(Vertex), reinterpret_cast<const char*>(q) + offsetof(Vertex, x));
  glEnableVertexAttribArray(position);
  glVertexAttribPointer(coordinates, 2, GL_FLOAT, 0, sizeof(Vertex), reinterpret_cast<const char*>(q) + offsetof(Vertex, u));
  glEnableVertexAttribArray(coordinates);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, INDICES);
  glDisableVertexAttribArray(position);
  glDisableVertexAttribArray(coordinates);
}

AVColorSpace Space(const CVideoDrawVita::Image& i)
{
  if (i.space != AVCOL_SPC_UNSPECIFIED && i.space != AVCOL_SPC_RGB)
    return i.space;
  return i.width > 1024 || i.height >= 600 ? AVCOL_SPC_BT709 : AVCOL_SPC_BT470BG;
}
} // namespace

class CVideoDrawVita::Program : public Shaders::CGLSLShaderProgram
{
public:
  Program() : CGLSLShaderProgram("vita_yuv.vert", "vita_yuv.frag") {}
  void OnCompiledAndLinked() override
  {
    const GLuint p = ProgramHandle();
    position = glGetAttribLocation(p, "m_attrpos");
    coordinates = glGetAttribLocation(p, "m_attrcord0");
    projection = glGetUniformLocation(p, "m_proj");
    model = glGetUniformLocation(p, "m_model");
    y = glGetUniformLocation(p, "m_samp0");
    u = glGetUniformLocation(p, "m_samp1");
    v = glGetUniformLocation(p, "m_samp2");
    r = glGetUniformLocation(p, "m_rowR");
    g = glGetUniformLocation(p, "m_rowG");
    b = glGetUniformLocation(p, "m_rowB");
    a = glGetUniformLocation(p, "m_alpha");
  }
  GLint position = -1, coordinates = -1, projection = -1, model = -1, y = -1, u = -1, v = -1, r = -1, g = -1, b = -1, a = -1;
};

CVideoDrawVita::CVideoDrawVita() : m_matrix(std::make_unique<CConvertMatrix>())
{
}

CVideoDrawVita::~CVideoDrawVita()
{
  sws_freeContext(m_sws);
}

void CVideoDrawVita::SetFormat(AVPixelFormat format)
{
  m_onlyCompatible = format != AV_PIX_FMT_YUV420P;
  m_compatible = m_onlyCompatible || vita_video_output == 2 || (vita_video_output == 0 && vita_video_failed);
  m_frames = m_blackChecks = 0;
  m_decided = vita_video_output != 0 || m_compatible;
  vita_video_used = m_compatible ? 2 : 1;
  vita_bootlog("video: %s output, setting %d, format %d", m_compatible ? "compatible" : "GPU", vita_video_output, format);
}

void CVideoDrawVita::SwitchToCompatible(const char* why)
{
  vita_bootlog("video: switching to compatible output: %s", why);
  m_compatible = m_decided = true;
  if (vita_video_output == 0) // non se l'ha scelto l'utente
    vita_video_failed = 1;
  vita_video_used = 2;
}

bool CVideoDrawVita::Upload(int index, const Image& image)
{
  if (index >= static_cast<int>(m_slots.size()))
    m_slots.resize(index + 1);
  Slot& slot = m_slots[index];
  const int width = (image.width + 15) & ~15; // le routine NEON lavorano a gruppi di 16
  // se in memoria c'e' spazio oltre il bordo si converte la larghezza piena: e' il caso veloce
  const int converted = image.stride[0] >= width && image.stride[1] >= width / 2 ? width : image.width;
  m_sws = sws_getCachedContext(m_sws, converted, image.height, image.format, converted, image.height,
                               AV_PIX_FMT_RGBA, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
  if (!m_sws)
    return false;
  int* oldIn;
  int* oldOut;
  int inRange, outRange, brightness, contrast, saturation;
  if (sws_getColorspaceDetails(m_sws, &oldIn, &inRange, &oldOut, &outRange, &brightness, &contrast, &saturation) >= 0)
  {
    const int* table = sws_getCoefficients(Space(image) == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_ITU601);
    if (inRange != image.fullRange || oldIn[0] != table[0])
      sws_setColorspaceDetails(m_sws, table, image.fullRange, table, 1, brightness, contrast, saturation);
  }
  const size_t size = static_cast<size_t>(width) * image.height * 4 + 64;
  if (m_memory.size() < size)
    m_memory.resize(size);
  unsigned char* out = reinterpret_cast<unsigned char*>((reinterpret_cast<uintptr_t>(m_memory.data()) + 31) & ~31u);
  uint8_t* target[4] = {out};
  int targetStride[4] = {width * 4};
  const uint8_t* source[4] = {image.plane[0], image.plane[1], image.plane[2]};
  int sourceStride[4] = {image.stride[0], image.stride[1], image.stride[2]};
  sws_scale(m_sws, source, sourceStride, 0, image.height, target, targetStride);

  if (!slot.texture)
    glGenTextures(1, &slot.texture);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, slot.texture);
  if (slot.width != width || slot.height != image.height)
  {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    slot.width = width;
    slot.height = image.height;
  }
  else
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, out);
  glBindTexture(GL_TEXTURE_2D, 0);
  slot.used = static_cast<float>(image.width) / width;
  slot.valid = true;
  return true;
}

bool CVideoDrawVita::DrawGpu(const GLuint* yuv, const Image& image, const CRect& rect, const CPoint* dest,
                             float alpha, float black, float contrast, bool limitedOutput)
{
  if (!m_program)
  {
    m_program = std::make_unique<Program>();
    const bool ok = m_program->CompileAndLink();
    vita_bootlog("video: GPU program %s, attributes %d %d, matrices %d %d, planes %d %d %d, colours %d %d %d %d",
                 ok ? "linked" : "NOT linked", m_program->position, m_program->coordinates, m_program->projection,
                 m_program->model, m_program->y, m_program->u, m_program->v, m_program->r, m_program->g,
                 m_program->b, m_program->a);
    if (!ok)
      return false;
  }
  Program& p = *m_program;

  for (int i = 0; i < 3; i++)
  {
    glActiveTexture(GL_TEXTURE0 + i);
    glBindTexture(GL_TEXTURE_2D, yuv[i]);
  }
  glActiveTexture(GL_TEXTURE0);

  m_matrix->SetSourceColorPrimaries(AVCOL_PRI_BT709).SetDestinationColorPrimaries(AVCOL_PRI_BT709);
  m_matrix->SetSourceColorSpace(Space(image)).SetSourceBitDepth(8).SetSourceLimitedRange(!image.fullRange).SetSourceTextureBitDepth(8);
  m_matrix->SetDestinationContrast(contrast).SetDestinationBlack(black).SetDestinationLimitedRange(limitedOutput);
  Matrix4 matrix = m_matrix->GetYuvMat();
  const float* m = matrix.ToRaw(); // per colonne

  if (m_frames == 1)
    vita_bootlog("video: colours R %.3f %.3f %.3f %.3f, G %.3f %.3f %.3f %.3f, B %.3f %.3f %.3f %.3f", m[0], m[4], m[8],
                 m[12], m[1], m[5], m[9], m[13], m[2], m[6], m[10], m[14]);
  if (!p.Enable())
    return false;
  glUniform1i(p.y, 0);
  glUniform1i(p.u, 1);
  glUniform1i(p.v, 2);
  glUniformMatrix4fv(p.projection, 1, GL_FALSE, glMatrixProject.Get());
  glUniformMatrix4fv(p.model, 1, GL_FALSE, glMatrixModview.Get());
  glUniform4f(p.r, m[0], m[4], m[8], m[12]);
  glUniform4f(p.g, m[1], m[5], m[9], m[13]);
  glUniform4f(p.b, m[2], m[6], m[10], m[14]);
  glUniform1f(p.a, alpha);

  Vertex quad[4];
  Fill(quad, rect, dest, 1.0f);
  DrawQuad(quad, p.position, p.coordinates);
  p.Disable();
  for (int i = 2; i >= 0; i--)
  {
    glActiveTexture(GL_TEXTURE0 + i);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  return true;
}

bool CVideoDrawVita::DrawCompatible(CRenderSystemGLES* render, int index, const CRect& rect, const CPoint* dest, float alpha)
{
  if (index >= static_cast<int>(m_slots.size()) || !m_slots[index].valid)
    return false;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_slots[index].texture);
  render->EnableGUIShader(alpha < 1.0f ? ShaderMethodGLES::SM_TEXTURE : ShaderMethodGLES::SM_TEXTURE_NOBLEND);
  if (alpha < 1.0f)
    glUniform4f(render->GUIShaderGetUniCol(), 1.0f, 1.0f, 1.0f, alpha);
  Vertex quad[4];
  Fill(quad, rect, dest, m_slots[index].used);
  DrawQuad(quad, render->GUIShaderGetPos(), render->GUIShaderGetCoord0());
  render->DisableGUIShader();
  glBindTexture(GL_TEXTURE_2D, 0);
  return true;
}

/* Cerca il punto piu' chiaro del fotogramma e guarda se sullo schermo, li', c'e' qualcosa. */
bool CVideoDrawVita::IsBlack(const Image& image, const CRect& rect, const CPoint* dest)
{
  int best = 0;
  float bx = 0, by = 0;
  for (int j = 1; j < 12; j++)
    for (int i = 1; i < 16; i++)
    {
      const float fx = i / 16.0f, fy = j / 12.0f;
      const int x = std::clamp(static_cast<int>((rect.x1 + (rect.x2 - rect.x1) * fx) * image.width), 2, image.width - 3);
      const int y = std::clamp(static_cast<int>((rect.y1 + (rect.y2 - rect.y1) * fy) * image.height), 2, image.height - 3);
      const float sx = dest[0].x + (dest[2].x - dest[0].x) * fx, sy = dest[0].y + (dest[2].y - dest[0].y) * fy;
      if (sx < 4 || sy < 4 || sx > 955 || sy > 539)
        continue;
      int low = 255; // il piu' scuro di una zona: evita bordi e puntini
      for (int k = -2; k <= 2; k += 2)
        for (int l = -2; l <= 2; l += 2)
          low = std::min<int>(low, image.plane[0][(y + k) * image.stride[0] + x + l]);
      if (low > best)
      {
        best = low;
        bx = sx;
        by = sy;
      }
    }
  if (best < 70)
    return false; // scena scura: non si puo' dire, si riprova piu' avanti

  unsigned char pixels[4 * 4 * 4] = {};
  glReadPixels(static_cast<int>(bx) - 2, 544 - static_cast<int>(by) - 2, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int seen = 0;
  for (int i = 0; i < 64; i++)
    if (i % 4 != 3)
      seen = std::max<int>(seen, pixels[i]);
  vita_bootlog("video: check at %d,%d: expected brightness %d, on screen %d", static_cast<int>(bx), static_cast<int>(by), best, seen);
  if (seen >= best / 4)
  {
    m_decided = true;
    vita_bootlog("video: GPU output works");
    return false;
  }
  return true;
}

bool CVideoDrawVita::Draw(CRenderSystemGLES* render, int index, const GLuint* yuv, const Image& image,
                          const CRect& rect, const CPoint* dest, float alpha, float black, float contrast,
                          bool limitedOutput)
{
  m_frames++;
  // la scelta del menu vale subito, anche a video in corso
  const bool forced = m_onlyCompatible || vita_video_output == 2;
  if (forced && !m_compatible)
  {
    SwitchToCompatible("chosen in the menu");
    return true;
  }
  if (vita_video_output == 1 && m_compatible && !m_onlyCompatible)
  {
    vita_bootlog("video: GPU output chosen in the menu");
    m_compatible = false;
    m_decided = true;
    vita_video_used = 1;
    return true;
  }

  if (m_compatible)
    DrawCompatible(render, index, rect, dest, alpha);
  else if (!DrawGpu(yuv, image, rect, dest, alpha, black, contrast, limitedOutput))
  {
    SwitchToCompatible("GPU program not available");
    return true;
  }
  else if (!m_decided && alpha >= 1.0f && m_frames > 10 && m_frames % 10 == 0 && image.plane[0] &&
           IsBlack(image, rect, dest) && ++m_blackChecks >= 2)
  {
    SwitchToCompatible("the picture stays black");
    return true;
  }
  if (m_frames == 1)
    vita_bootlog("video: first frame %dx%d, area %d,%d - %d,%d", image.width, image.height, static_cast<int>(dest[0].x),
                 static_cast<int>(dest[0].y), static_cast<int>(dest[2].x), static_cast<int>(dest[2].y));
  return false;
}

void CVideoDrawVita::Release()
{
  for (auto& s : m_slots)
    if (s.texture)
      glDeleteTextures(1, &s.texture);
  m_slots.clear();
  m_program.reset();
  std::vector<unsigned char>().swap(m_memory);
}

/* Per OpenGL il nome 0 non e' mai una texture. vitaGL risponde di si' (tiene li' quella predefinita): Kodi credeva
 * gia' create quelle del video, non le creava e saltava ogni fotogramma. Si aggancia con --wrap. */
extern "C" GLboolean __real_glIsTexture(GLuint texture);
extern "C" GLboolean __wrap_glIsTexture(GLuint texture)
{
  return texture ? __real_glIsTexture(texture) : GL_FALSE;
}
