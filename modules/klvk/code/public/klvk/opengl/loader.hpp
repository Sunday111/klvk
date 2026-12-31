#pragma once

#include <GL/glcorearb.h>

namespace klvk::gl
{
#define KLVK_GL_PROC(type, name) inline thread_local type name{};
#include "klvk/opengl/functions.inc"
#undef KLVK_GL_PROC
}  // namespace klvk::gl
