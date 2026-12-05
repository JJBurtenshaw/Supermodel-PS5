/*
 * Supermodel PS5 (Vulkan): small stand-ins for symbols the PS5 libraries don't
 * export, after StubStation-PS5's src/platform/ps5_shims.c (GPL-3.0-or-later).
 */
#include <stddef.h>

/* libiconv (pulled in by SDL2) expects FreeBSD's MB_CUR_MAX function. */
int ___mb_cur_max(void)
{
  return 1;
}

/* PacBrew's SDL2 supports USB keyboards and the on-screen keyboard through
 * libSceKeyboard and libSceImeDialog. Importing those modules stops a title
 * from launching ("Can't start the game or app": StubStation's finding), and
 * Supermodel needs neither: each reports failure, so SDL runs without them. */
#define SCE_UNAVAILABLE ((int)0x80020016)

int sceKeyboardInit(void) { return SCE_UNAVAILABLE; }
int sceKeyboardOpen(int user, int type, int index, void *param)
{
  (void)user; (void)type; (void)index; (void)param;
  return SCE_UNAVAILABLE;
}
int sceKeyboardClose(int handle) { (void)handle; return SCE_UNAVAILABLE; }
int sceKeyboardReadState(int handle, void *data) { (void)handle; (void)data; return SCE_UNAVAILABLE; }
int sceImeDialogInit(const void *param, void *extended) { (void)param; (void)extended; return SCE_UNAVAILABLE; }
int sceImeDialogGetStatus(void) { return 0; }
int sceImeDialogGetResult(void *result) { (void)result; return SCE_UNAVAILABLE; }
int sceImeDialogTerm(void) { return SCE_UNAVAILABLE; }

/* strcasestr and mkstemp exist on the PS5 only in libScePosixForWebKit, the
 * browser's library, which a title can't use (StubStation's finding):
 * defining them here keeps the linker from importing that module. RADV calls
 * mkstemp only to print shader assembly. */
#include <ctype.h>
#include <errno.h>

char *strcasestr(const char *haystack, const char *needle)
{
  if (!*needle)
    return (char *)haystack;
  for (; *haystack; ++haystack)
  {
    const char *h = haystack, *n = needle;
    while (*h && *n && tolower((unsigned char)*h) == tolower((unsigned char)*n))
      ++h, ++n;
    if (!*n)
      return (char *)haystack;
  }
  return NULL;
}

int mkstemp(char *path)
{
  (void)path;
  errno = ENOSYS;
  return -1;
}

/* libc functions the console leaves unresolved for a title although the SDK's
 * stubs name them (tattoohanz/Supermodel-PS5's import report, XPSemu
 * Chihiro's): calling one would jump to address 0. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

char *strdup(const char *s)
{
  size_t n = strlen(s) + 1;
  char *p = (char *)malloc(n);
  if (p)
    memcpy(p, s, n);
  return p;
}

char *strndup(const char *s, size_t max)
{
  size_t n = strnlen(s, max);
  char *p = (char *)malloc(n + 1);
  if (p)
  {
    memcpy(p, s, n);
    p[n] = 0;
  }
  return p;
}

int vasprintf(char **out, const char *fmt, va_list ap)
{
  va_list copy;
  va_copy(copy, ap);
  int n = vsnprintf(NULL, 0, fmt, copy);
  va_end(copy);
  *out = NULL;
  if (n < 0)
    return -1;
  char *p = (char *)malloc((size_t)n + 1);
  if (!p)
    return -1;
  vsnprintf(p, (size_t)n + 1, fmt, ap);
  *out = p;
  return n;
}

int asprintf(char **out, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int n = vasprintf(out, fmt, ap);
  va_end(ap);
  return n;
}

ssize_t readlink(const char *path, char *buf, size_t size)
{
  (void)path; (void)buf; (void)size;
  errno = EINVAL;
  return -1;
}
