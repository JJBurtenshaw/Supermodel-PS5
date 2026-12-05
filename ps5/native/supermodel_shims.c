// Supermodel PS5 port: C runtime fallbacks.
// Based on ps5-opengl native-app/runtime_shims.c (Copyright (C) 2026
// BlackBearReloaded, GPL-3.0-or-later). Every definition is weak, because the
// starter kit also links the payload SDK's libc.a, which has some of them.
// The driver's log redirection is left out: Src/OSD/PS5/PS5Main.cpp writes
// stdout and stderr to <data root>/Log/console.txt instead.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern int sceKernelUsleep(uint32_t microseconds);

// The driver's app_heap.c gives malloc a 128 MiB heap unless the title asks for
// more. Supermodel allocates ~241 MB for the Model 3 board alone, so ask for
// 1 GiB (taken from direct memory; app_heap.c falls back to smaller sizes).
const size_t ps5_opengl_heap_size = (size_t)1 << 30;

__attribute__((weak, noreturn)) void catchReturnFromMain(int status) {
  printf("[ps5] returned from main, status=%d\n", status);
  fflush(NULL);
  for (;;)
    sceKernelUsleep(100000);
}

__attribute__((weak, noreturn)) void __assert(const char *function, const char *file,
                                              int line, const char *expression) {
  fprintf(stderr, "assertion failed: %s (%s:%d, %s)\n", expression, file, line, function);
  fflush(NULL);
  abort();
}

__attribute__((weak)) int mkstemps(char *template_name, int suffix_length) {
  (void)template_name;
  (void)suffix_length;
  errno = ENOSYS;
  return -1;
}

__attribute__((weak)) void openlog(const char *identifier, int option, int facility) {
  (void)identifier;
  (void)option;
  (void)facility;
}

__attribute__((weak)) FILE *popen(const char *command, const char *mode) {
  (void)command;
  (void)mode;
  errno = ENOSYS;
  return NULL;
}

__attribute__((weak)) int pclose(FILE *stream) {
  (void)stream;
  errno = ENOSYS;
  return -1;
}
