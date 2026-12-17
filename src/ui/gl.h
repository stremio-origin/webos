/* GL headers per platform: GLES2 on the TVs, the legacy OpenGL 2.1 profile on the Mac preview
   (it still takes GLSL 1.20 with the GLES2 subset the shaders use). */
#ifndef SB_GL_H
#define SB_GL_H
#if defined(SB_MAC) && defined(SB_LINUX)
#  define GL_GLEXT_PROTOTYPES 1 /* (development: the Linux preview, tools/build.sh linux) */
#  include <GL/gl.h>
#  include <GL/glext.h>
#  define SB_GLSL_PRECISION ""
#elif defined(SB_MAC)
#  define GL_SILENCE_DEPRECATION 1
#  include <OpenGL/gl.h>
#  define SB_GLSL_PRECISION ""
#else
#  include <GLES2/gl2.h>
#  define SB_GLSL_PRECISION "precision mediump float;\n"
#endif
#endif
