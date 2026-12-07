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

/* geteuid/getegid (linked with --wrap): the real IDs. Mesa's disk shader cache
 * is off when they differ from getuid/getgid, as they may after a jailbreak
 * (tattoohanz/Supermodel-PS5's PS5App.cpp). */
#include <unistd.h>
uid_t __wrap_geteuid(void) { return getuid(); }
gid_t __wrap_getegid(void) { return getgid(); }

/* libnfs (PacBrew) names these; the PS5's libc has none. Each fails as on a
 * system without the databases: libnfs then uses its defaults. */
#include <netdb.h>
#include <pwd.h>
struct protoent *getprotobyname(const char *name) { (void)name; return NULL; }
struct servent *getservbyport(int port, const char *proto) { (void)port; (void)proto; return NULL; }
struct passwd *getpwnam(const char *name) { (void)name; return NULL; }

/*
 * gethostbyname and getnameinfo only live in libScePosixForWebKit, and
 * importing that library stops the title from launching. These versions
 * handle numeric IPv4/IPv6 addresses only, which is all the netboard and
 * NFS settings use on the PS5.
 */
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

struct hostent *gethostbyname(const char *name)
{
  static struct hostent h;
  static struct in_addr addr;
  static char *addrs[2];
  static char *aliases[1];
  static char hname[256];
  if (!name || inet_pton(AF_INET, name, &addr) != 1)
    return NULL;
  snprintf(hname, sizeof(hname), "%s", name);
  addrs[0] = (char *)&addr;
  addrs[1] = NULL;
  aliases[0] = NULL;
  h.h_name = hname;
  h.h_aliases = aliases;
  h.h_addrtype = AF_INET;
  h.h_length = sizeof(addr);
  h.h_addr_list = addrs;
  return &h;
}

int getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host,
                size_t hostlen, char *serv, size_t servlen, int flags)
{
  (void)flags;
  if (!sa)
    return EAI_FAIL;
  const void *src;
  unsigned port;
  if (sa->sa_family == AF_INET && salen >= (socklen_t)sizeof(struct sockaddr_in)) {
    const struct sockaddr_in *in = (const struct sockaddr_in *)sa;
    src = &in->sin_addr;
    port = ntohs(in->sin_port);
  } else if (sa->sa_family == AF_INET6 && salen >= (socklen_t)sizeof(struct sockaddr_in6)) {
    const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)sa;
    src = &in6->sin6_addr;
    port = ntohs(in6->sin6_port);
  } else {
    return EAI_FAMILY;
  }
  if (host && hostlen && !inet_ntop(sa->sa_family, src, host, (socklen_t)hostlen))
    return EAI_OVERFLOW;
  if (serv && servlen)
    snprintf(serv, servlen, "%u", port);
  return 0;
}

/*
 * fprintf to stderr, queued (ps5/vulkan/build-vk.sh links with
 * --wrap=fprintf). RADV's PS5 winsys prints "radv/ps5 submissions: window ..."
 * from inside vkQueueSubmit every 10 s, and that write held the submit for
 * ~80 ms (a frame lost every 10 s). Once the screen is open, stderr text goes
 * to VkVideo's log thread instead; other streams are untouched.
 */
#include <stdbool.h>
extern bool PS5VkQueueText(const char *text) __attribute__((weak));
extern bool g_ps5PerfLog __attribute__((weak));   /* Main.cpp; absent in the bring-up test */


int __wrap_fprintf(FILE *stream, const char *format, ...)
{
  va_list ap;
  int n;
  if (stream == stderr)
  {
    char text[1024];
    va_start(ap, format);
    n = vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    if (n >= 0 && !(&g_ps5PerfLog && g_ps5PerfLog) && !strncmp(text, "radv/ps5 submissions", 20))
      return n;   /* RADV's timing line every 10 s: only with PerfLog */
    if (n >= 0 && PS5VkQueueText && PS5VkQueueText(text))
      return n;
  }
  va_start(ap, format);
  n = vfprintf(stream, format, ap);
  va_end(ap);
  return n;
}
