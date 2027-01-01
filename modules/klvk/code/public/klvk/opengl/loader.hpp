#pragma once

#include <GL/glcorearb.h>

namespace klvk::gl
{
// The driver supplies these entry points separately for each thread.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
#define KLVK_GL_PROC(type, name) inline thread_local type name{};
#include "klvk/opengl/functions.inc"
#undef KLVK_GL_PROC
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
}  // namespace klvk::gl
