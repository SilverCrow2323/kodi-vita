/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#include <vitaGL.h>
#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT GL_BGRA
#endif
#ifndef GL_RGBA16F_EXT
#define GL_RGBA16F_EXT GL_RGBA16F
#endif
#ifndef GL_INVALID_FRAMEBUFFER_OPERATION
#define GL_INVALID_FRAMEBUFFER_OPERATION 0x0506
#endif
#define glValidateProgram(program) ((void)0)
#undef GL_VALIDATE_STATUS
#define GL_VALIDATE_STATUS GL_LINK_STATUS
