/*
 * PS5 replacement for GLEW.
 *
 * The PS5 OpenGL 4.6 SDK links every OpenGL 4.6 Core command statically, so no
 * runtime loader is needed: this header exposes the prototypes from
 * glcorearb.h and turns the few GLEW calls Supermodel makes into no-ops.
 * It is found before Src/Pkgs/GL/glew.h because Makefile.PS5 puts its
 * directory first on the include path.
 */
#ifndef SUPERMODEL_PS5_GLEW_SHIM_H
#define SUPERMODEL_PS5_GLEW_SHIM_H

#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/glcorearb.h>

/* A few compatibility-profile tokens some shared code still names. */
#ifndef GL_CLAMP
#define GL_CLAMP 0x2900
#endif

#define GLEW_OK 0
#define GLEW_VERSION_4_1 1

typedef unsigned int GLenum_glew;

static inline GLenum glewInit(void) { return GLEW_OK; }
static inline const GLubyte *glewGetErrorString(GLenum) { return (const GLubyte *)"no error"; }
static inline GLboolean glewIsSupported(const char *) { return GL_TRUE; }
static inline GLboolean glewIsExtensionSupported(const char *) { return GL_TRUE; }

#endif
