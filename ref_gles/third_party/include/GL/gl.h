/*
 * Minimal legacy GL type/enum compatibility header for the shared Kingpin renderer sources.
 * The Android ref_gles target implements these legacy operations in its GLES bridge; this header
 * only imports GLES 3 types and supplies the GL 1.x tokens required to compile shared code.
 */
#pragma once
#include <GLES3/gl3.h>

typedef double GLdouble;
typedef double GLclampd;

#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST 0x0BC0
#define GL_ALPHA_TEST_FUNC 0x0BC1
#define GL_ALPHA_TEST_REF 0x0BC2
#endif
#ifndef GL_BACK_LEFT
#define GL_BACK_LEFT 0x0402
#define GL_BACK_RIGHT 0x0403
#endif
#ifndef GL_BLEND_DST
#define GL_BLEND_DST 0x0BE0
#define GL_BLEND_SRC 0x0BE1
#endif
#ifndef GL_CLIENT_VERTEX_ARRAY_BIT
#define GL_CLIENT_VERTEX_ARRAY_BIT 0x00000002
#define GL_COLOR_ARRAY 0x8076
#define GL_CURRENT_BIT 0x00000001
#define GL_ENABLE_BIT 0x00002000
#endif
#ifndef GL_EXP
#define GL_EXP 0x0800
#define GL_FOG 0x0B60
#define GL_FOG_COLOR 0x0B66
#define GL_FOG_DENSITY 0x0B62
#define GL_FOG_END 0x0B64
#define GL_FOG_HINT 0x0C54
#define GL_FOG_MODE 0x0B65
#define GL_FOG_START 0x0B63
#endif
#ifndef GL_FILL
#define GL_FILL 0x1B02
#define GL_FLAT 0x1D00
#endif
#ifndef GL_INTENSITY8
#define GL_INTENSITY8 0x804B
#define GL_LUMINANCE8 0x8040
#endif
#ifndef GL_MODELVIEW
#define GL_MODELVIEW 0x1700
#define GL_MODELVIEW_MATRIX 0x0BA6
#define GL_MODULATE 0x2100
#define GL_NORMAL_ARRAY 0x8075
#define GL_POINT_SMOOTH 0x0B10
#define GL_POLYGON 0x0009
#define GL_PROJECTION 0x1701
#define GL_PROJECTION_MATRIX 0x0BA7
#define GL_SHADE_MODEL 0x0B54
#define GL_SMOOTH 0x1D01
#define GL_TEXTURE0_ARB 0x84C0
#define GL_TEXTURE1_ARB 0x84C1
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_TEXTURE_ENV 0x2300
#define GL_TEXTURE_ENV_MODE 0x2200
#define GL_TEXTURE_MATRIX 0x0BA8
#define GL_VERTEX_ARRAY 0x8074
#endif
#ifndef GL_QUADS
#define GL_QUADS 0x0007
#define GL_QUAD_STRIP 0x0008
#endif
#ifndef GL_TEXTURE_HEIGHT
#define GL_TEXTURE_HEIGHT 0x1001
#define GL_TEXTURE_WIDTH 0x1000
#endif
