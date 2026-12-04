#pragma once

// Normal builds use generated GLAD 2 OpenGL 3.3 core entry points.
// GLEW is retained only as an opt-in offline validation fallback.
#ifdef VOXEL_RENDERER_GLEW_FALLBACK
#include <GL/glew.h>
#else
#include <glad/gl.h>
#endif
