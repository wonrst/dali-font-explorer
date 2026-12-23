// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

// Optional process-local GLES counters for the desktop benchmark only.
// Times are host call durations, not GPU timestamps.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
static double ms()
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1.e6;
}
static __thread unsigned draws, uploads, images;
static __thread double upload, image;
#define RESOLVE(name)                                                                                          \
  static __thread __typeof__(&name) fn;                                                                        \
  if (!fn)                                                                                                     \
  fn = dlsym(RTLD_NEXT, #name)
static void recordSwap(void)
{
  static __thread int printed;
  if (!printed)
  {
    RESOLVE(glGetString);
    if (fn)
      fprintf(stderr, "renderer %s / %s / %s\n", fn(GL_VENDOR), fn(GL_RENDERER), fn(GL_VERSION));
    printed = 1;
  }
  fprintf(stderr, "swap %.3f %u %u %.4f %u %.4f\n", ms(), draws, uploads, upload, images, image);
  draws = uploads = images = 0;
  upload = image = 0;
}
EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s)
{
  RESOLVE(eglSwapBuffers);
  EGLBoolean r = fn(d, s);
  if (r)
    recordSwap();
  return r;
}
// DALi resolves the partial-update entry point at run time.
static _Atomic(PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC) damage;
static EGLBoolean EGLAPIENTRY swapDamage(EGLDisplay d, EGLSurface s, const EGLint* rects, EGLint count)
{
  EGLBoolean r = damage(d, s, rects, count);
  if (r)
    recordSwap();
  return r;
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* name)
{
  RESOLVE(eglGetProcAddress);
  __eglMustCastToProperFunctionPointerType proc = fn(name);
  if (proc && !strcmp(name, "eglSwapBuffersWithDamageKHR"))
  {
    damage = (PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC)proc;
    return (__eglMustCastToProperFunctionPointerType)swapDamage;
  }
  return proc;
}
void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
  RESOLVE(glDrawArrays);
  draws++;
  fn(mode, first, count);
}
void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices)
{
  RESOLVE(glDrawElements);
  draws++;
  fn(mode, count, type, indices);
}
void glTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum type,
                     const void* data)
{
  RESOLVE(glTexSubImage2D);
  uploads++;
  double time = ms();
  fn(t, l, x, y, w, h, f, type, data);
  upload += ms() - time;
}

void glTexImage2D(GLenum t, GLint l, GLint format, GLsizei w, GLsizei h, GLint border, GLenum f, GLenum type,
                  const void* data)
{
  RESOLVE(glTexImage2D);
  images++;
  double time = ms();
  fn(t, l, format, w, h, border, f, type, data);
  image += ms() - time;
}
