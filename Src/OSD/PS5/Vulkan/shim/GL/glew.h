/*
 * Supermodel PS5 (Vulkan): the OpenGL types only.
 *
 * The Vulkan build has no OpenGL. Some headers of the OpenGL renderers are
 * still included by the emulation (Model1Render.h, System32Render.h,
 * SuperAA.h, Render2D.h...) for their classes, which the Vulkan build
 * implements without OpenGL (Src/Graphics/Vulkan/). Their members keep their
 * OpenGL types, so the classes compile unchanged; no OpenGL function is
 * declared, so nothing can call one.
 */
#ifndef SUPERMODEL_PS5_VULKAN_GL_TYPES_H
#define SUPERMODEL_PS5_VULKAN_GL_TYPES_H

#include <cstddef>
#include <cstdint>

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef unsigned int GLbitfield;
typedef char GLchar;
typedef void GLvoid;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

#endif
