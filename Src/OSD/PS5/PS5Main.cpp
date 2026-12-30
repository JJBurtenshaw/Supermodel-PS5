/*
 * Supermodel PS5 port: process entry point.
 *
 * The upstream SDL main() is compiled as SupermodelMain() (see
 * Makefiles/Makefile.PS5). This wrapper prepares the PS5 environment, builds
 * a command line and calls it:
 *
 *  1. Picks the data root: /data/supermodel if writable, else
 *     /download0/supermodel. Exports it as SUPERMODEL_ROOT.
 *  2. Sends stdout/stderr to <root>/log/console.txt (one file per launch,
 *     previous one kept as console.prev.txt) so console output can be fetched
 *     over FTP.
 *  3. Seeds <root>/config with this version's Games.xml and Music.xml (the old
 *     ones kept as .bak when they differ) and the
 *     Supermodel.ini shipped in the app (/app0/assets/Config) when they are missing.
 *  4. Reads arguments from <root>/args.txt (one per line or space separated,
 *     '#' starts a comment). Without a ROM there, Supermodel shows its ROM
 *     picker (Src/OSD/PS5/PS5Menu.cpp) for the zips in <root>/roms.
 *  5. Exits through sceSystemServiceLoadExec("exit"), which the native
 *     runtime needs instead of a plain return.
 */
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#ifndef SUPERMODEL_PS5_VULKAN
#include <EGL/egl.h>
#endif

#include "PS5IniEdit.h"
#include "OSD/Thread.h"

extern int SupermodelMain(int argc, char **argv);

#ifdef SUPERMODEL_PS5_VULKAN
#include <signal.h>
#include <ucontext.h>
#include <time.h>
void PS5Crumb(const char *msg);

// A crash report in console.txt (StubStation's ps5_crash.c): the signal, the
// faulting address, the last boot step and return addresses found on the
// stack, each also as an offset from PS5Crumb, which the build's
// build-vk/emulator/symbols/supermodel-vk-<version>.elf turns into names.
static char s_lastStep[160] = "start";
static bool s_stepsToConsole = false;   // after the console log is open
static void CrashPut(const char *s)
{
  (void)!write(2, s, strlen(s));
}
static void CrashAddress(const char *label, uintptr_t addr)
{
  char line[160];
  snprintf(line, sizeof(line), "  %s 0x%llx (PS5Crumb%+lld)\n", label, (unsigned long long)addr,
           (long long)((intptr_t)addr - (intptr_t)(uintptr_t)&PS5Crumb));
  CrashPut(line);
}
static void OnCrash(int sig, siginfo_t *info, void *context)
{
  char line[256];
  snprintf(line, sizeof(line), "[ps5] CRASH: signal %d at address %p after step '%s'; PS5Crumb at %p\n", sig,
           info ? info->si_addr : nullptr, s_lastStep, (void *)(uintptr_t)&PS5Crumb);
  CrashPut(line);
  if (ucontext_t *uc = (ucontext_t *)context)
  {
    CrashAddress("rip", (uintptr_t)uc->uc_mcontext.mc_rip);
    uintptr_t *stack = (uintptr_t *)uc->uc_mcontext.mc_rsp;
    uintptr_t lo = (uintptr_t)&PS5Crumb - 0x8000000, hi = (uintptr_t)&PS5Crumb + 0x8000000;
    int found = 0;
    for (int i = 0; i < 1024 && found < 16; ++i)
    {
      if (stack[i] > lo && stack[i] < hi)
      {
        CrashAddress("stack", stack[i]);
        ++found;
      }
    }
  }
  CrashPut("[ps5] END CRASH\n");
  fsync(2);
  signal(sig, SIG_DFL);
  raise(sig);
}
static void InstallCrashReport()
{
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_sigaction = OnCrash;
  sa.sa_flags = SA_SIGINFO;
  sigemptyset(&sa.sa_mask);
  for (int sig : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGSYS })
    sigaction(sig, &sa, nullptr);
}
#endif

extern "C" int sceSystemServiceLoadExec(const char *path, char *const *args);
extern "C" int sceSystemServiceHideSplashScreen(void);
#ifdef SUPERMODEL_PS5_VULKAN
// StubStation's shelf (station.o, StubStation-PS5's src/embed.h); weak: absent from a build without the shelf
extern "C" bool station_embedded_unlock(char *error, size_t size) __attribute__((weak));
#endif

// Boot breadcrumbs: raw, unbuffered writes that work before stdio, static
// constructors or our own logging are set up. Each step is numbered and
// written to every candidate path below that the app can write (it is not yet
// known which ones a native title may write on every setup), and to the
// kernel debug log (klog).
//
// Stop points: if /app0/assets/stop.txt (i.e. /data/homebrew/<TITLE>/assets/
// stop.txt over FTP) holds a number N, the app exits cleanly at step N. A clean
// exit instead of an error screen proves the crash comes after step N.
static const char *const kCrumbFiles[] = {
  "/data/supermodel-boot.txt",
  "/data/homebrew/supermodel-boot.txt",
  "/user/data/supermodel-boot.txt",
  "/mnt/usb0/supermodel-boot.txt",
  "/mnt/usb1/supermodel-boot.txt",
  "/download0/supermodel-boot.txt",
};

extern "C" int sceKernelDebugOutText(int channel, const char *text) __attribute__((weak));

static int s_crumbStep = 0;
static int s_crumbStop = -1;

static void CrumbWrite(const char *text)
{
  for (const char *path : kCrumbFiles)
  {
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0)
    {
      write(fd, text, strlen(text));
      close(fd);
    }
  }
  if (sceKernelDebugOutText)
    sceKernelDebugOutText(0, text);
}

void PS5Crumb(const char *msg)
{
  char line[256];
  int step = s_crumbStep++;
#ifdef SUPERMODEL_PS5_VULKAN
  snprintf(s_lastStep, sizeof(s_lastStep), "%s", msg);
  if (s_stepsToConsole)
    printf("[ps5-step] %d: %s\n", step, msg);
#endif
  snprintf(line, sizeof(line), "[supermodel-ps5] step %d: %s\n", step, msg);
  CrumbWrite(line);
  if (step == s_crumbStop)
  {
    CrumbWrite("[supermodel-ps5] stop point reached, exiting cleanly\n");
    sceSystemServiceLoadExec("exit", nullptr);
    for (;;)
      sleep(1);
  }
}

// Priority 1 runs before the C++ runtime's own start-up (iostreams use 100).
__attribute__((constructor(1))) static void PS5EarlyCrumb()
{
  for (const char *path : kCrumbFiles)
    unlink(path);
  int fd = open("/app0/assets/stop.txt", O_RDONLY);
  if (fd >= 0)
  {
    char buf[16] = {};
    if (read(fd, buf, sizeof(buf) - 1) > 0)
      s_crumbStop = atoi(buf);
    close(fd);
  }
  PS5Crumb("first constructor (before C++ runtime start-up)");
}

__attribute__((constructor(101))) static void PS5AfterRuntimeCrumb()
{
  PS5Crumb("C++ runtime start-up done");
}

__attribute__((constructor(65535))) static void PS5LateCrumb()
{
  PS5Crumb("constructors running (Supermodel's own follow)");
}

#ifndef SUPERMODEL_PS5_TITLE_ID
#define SUPERMODEL_PS5_TITLE_ID "PPSA99033"
#endif

// A file of the app's own package (relative to its folder: "assets/...",
// "sce_sys/..."), where it can be read. In the sandbox that's /app0; out of it
// (the storage unlock), /app0 may still be there while its files can't be
// opened (rc20: no param.json, so no 120 Hz), so the title's folder as
// ShadowMountPlus mounts it, then as it is stored, are tried too.
std::string PS5AppFile(const std::string &relative)
{
  static const char *const roots[] = { "/app0/", "/system_ex/app/" SUPERMODEL_PS5_TITLE_ID "/",
                                       "/data/homebrew/" SUPERMODEL_PS5_TITLE_ID "/" };
  for (const char *root : roots)
  {
    const std::string path = root + relative;
    if (FILE *f = fopen(path.c_str(), "rb"))
    {
      fclose(f);
      return path;
    }
  }
  return roots[0] + relative;
}

static bool IsFile(const std::string &path)
{
  struct stat st;
  return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Every folder under the data root is lowercase (config, roms, nvram,
// saves, screenshots, log, cache...). An older build's Config, ROMs, NVRAM,
// Saves, Screenshots, Log, Assets, Analysis and Cache are moved to their
// lowercase names, or merged into them where both are there: anything already
// in the lowercase folder stays, and its older copy is left where it was (the
// old logs and caches: removed).
static void MoveMerge(const std::string &from, const std::string &to, std::vector<std::string> &kept, bool disposable)
{
  struct stat st;
  if (stat(to.c_str(), &st) != 0)
  {
    if (rename(from.c_str(), to.c_str()) != 0)
      kept.push_back(from + " (could not be moved: errno " + std::to_string(errno) + ")");
    return;
  }
  struct stat fst;
  if (!S_ISDIR(st.st_mode) || stat(from.c_str(), &fst) != 0 || !S_ISDIR(fst.st_mode))
  {
    if (disposable && !S_ISDIR(fst.st_mode) && remove(from.c_str()) == 0)
      return;
    kept.push_back(from + " (" + to + " is there already)");
    return;
  }
  if (DIR *d = opendir(from.c_str()))
  {
    while (struct dirent *e = readdir(d))
    {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
        continue;
      MoveMerge(from + "/" + e->d_name, to + "/" + e->d_name, kept, disposable);
    }
    closedir(d);
  }
  rmdir(from.c_str());   // (only once all of it has moved)
}

static std::vector<std::string> LowercaseFolders(const std::string &root)
{
  std::vector<std::string> notes;
  static const char *const old[] = { "Config", "ROMs", "NVRAM", "Saves", "Screenshots", "Log", "Assets", "Analysis", "Cache" };
  for (const char *name : old)
  {
    std::string lower(name);
    for (char &c : lower)
      c = (char)tolower((unsigned char)c);
    const std::string from = root + "/" + name, to = root + "/" + lower;
    struct stat st;
    if (stat(from.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
      continue;
    std::vector<std::string> kept;
    MoveMerge(from, to, kept, !strcmp(name, "Log") || !strcmp(name, "Cache"));
    notes.push_back(std::string(name) + "/ moved to " + lower + "/" + (kept.empty() ? "" : ", but for:"));
    for (const std::string &k : kept)
      notes.push_back("  kept " + k);
  }
  // Supermodel.ini's own paths into them
  const std::string ini = root + "/config/Supermodel.ini";
  std::ifstream in(ini, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  bool changed = false;
  for (const char *name : old)
  {
    std::string lower(name);
    for (char &c : lower)
      c = (char)tolower((unsigned char)c);
    const std::string a = root + "/" + name, b = root + "/" + lower;
    for (size_t at = text.find(a); at != std::string::npos; at = text.find(a, at + b.size()))
    {
      const size_t end = at + a.size();
      if (end < text.size() && text[end] != '/' && text[end] != '"' && text[end] != '\r' && text[end] != '\n' &&
          text[end] != ' ' && text[end] != ';')
        continue;
      text.replace(at, a.size(), b);
      changed = true;
    }
  }
  if (changed)
  {
    std::ofstream out(ini, std::ios::binary | std::ios::trunc);
    out << text;
    notes.push_back("Supermodel.ini's paths changed to the lowercase folders");
  }
  return notes;
}

static bool Writable(const std::string &dir)
{
  mkdir(dir.c_str(), 0777);
  std::string probe = dir + "/.write-test";
  FILE *f = fopen(probe.c_str(), "wb");
  if (!f)
    return false;
  fclose(f);
  unlink(probe.c_str());
  return true;
}

static void CopyIfMissing(const std::string &from, const std::string &to)
{
  if (IsFile(to) || !IsFile(from))
    return;
  std::ifstream in(from, std::ios::binary);
  std::ofstream out(to, std::ios::binary);
  out << in.rdbuf();
}

// Games.xml and Music.xml: the shipped copy whenever it differs from the
// installed one (a new version's game definitions); the old one kept as .bak
static void CopyIfChanged(const std::string &from, const std::string &to)
{
  if (!IsFile(from))
    return;
  auto read = [](const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };
  const std::string shipped = read(from);
  if (IsFile(to))
  {
    if (read(to) == shipped)
      return;
    rename(to.c_str(), (to + ".bak").c_str());
    printf("[ps5] %s updated to this version's (the old one saved as .bak)\n", to.c_str());
  }
  std::ofstream out(to, std::ios::binary);
  out << shipped;
}

static int IniVersion(const std::string &path)
{
  std::ifstream in(path);
  std::string line;
  const std::string tag = "; ps5-ini-version:";
  while (std::getline(in, line))
  {
    if (line.compare(0, tag.size(), tag) == 0)
      return atoi(line.c_str() + tag.size());
  }
  return 1;
}

// The value of "Key = value" in an ini file ([Global] keys are unique), or "".
static std::string IniValue(const std::string &path, const std::string &key)
{
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line))
  {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    size_t eq = line.find('=');
    if (line.empty() || line[0] == ';' || eq == std::string::npos)
      continue;
    std::string name = line.substr(0, eq);
    name.erase(name.find_last_not_of(" \t") + 1);
    if (name != key)
      continue;
    std::string value = line.substr(eq + 1);
    value.erase(0, value.find_first_not_of(" \t\""));
    value.erase(value.find_last_not_of(" \t\"") + 1);
    return value;
  }
  return "";
}

// Asks the driver for 120 Hz output before SDL starts EGL. With VRR on in the
// console's settings, the console turns a 120 Hz output into VRR, so frames
// paced at the arcade's 57.524 Hz are shown as they come. A driver SDK without
// runtime display modes, or a display without 120 Hz, stays at 60 Hz.
static void RequestOutputRate(int hz)
{
#ifdef SUPERMODEL_PS5_VULKAN
  // The Vulkan screen picks its mode itself (VkPresenter): it asks for the
  // 120 Hz mode when SUPERMODEL_VK_HZ says 120. RADV offers that mode only
  // when it can read the package's param.json and finds attribute3's 0x40
  // (PS5_VIDEOOUT_PARAM_JSON; it tries /app0/sce_sys/param.json otherwise).
  setenv("SUPERMODEL_VK_HZ", hz == 120 ? "120" : "60", 1);
  std::string title;
  if (FILE *f = fopen(PS5AppFile("assets/title-id.txt").c_str(), "r"))
  {
    char buf[32] = {};
    if (fgets(buf, sizeof(buf), f))
      title = buf;
    fclose(f);
    while (!title.empty() && (title.back() == '\n' || title.back() == '\r'))
      title.pop_back();
  }
  std::vector<std::string> params;
  if (!title.empty())
    params.push_back("/mnt/sandbox/" + title + "_000/app0/sce_sys/param.json");
  params.push_back("/app0/sce_sys/param.json");
  if (title.empty())
    title = SUPERMODEL_PS5_TITLE_ID;
  params.push_back("/system_ex/app/" + title + "/sce_sys/param.json");
  params.push_back("/data/homebrew/" + title + "/sce_sys/param.json");
  params.push_back(PS5AppFile("assets/param.json"));
  const char *found = nullptr;
  for (const std::string &path : params)
  {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
    {
      printf("[ps5] param.json: %s not readable\n", path.c_str());
      continue;
    }
    char text[4096];
    size_t got = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[got] = '\0';
    const char *at = strstr(text, "\"attribute3\"");
    at = at ? strchr(at, ':') : nullptr;
    unsigned attribute3 = at ? (unsigned)strtoul(at + 1, nullptr, 10) : 0;
    printf("[ps5] param.json for the 120 Hz mode: %s (title %s, attribute3 %u = 0x%x)\n", path.c_str(),
           title.empty() ? "?" : title.c_str(), attribute3, attribute3);
    static std::string chosen;
    chosen = path;
    found = chosen.c_str();
    break;
  }
  if (hz == 120 && found)
    setenv("PS5_VIDEOOUT_PARAM_JSON", found, 1);
  else
    setenv("PS5_VIDEOOUT_PARAM_JSON", "/nonexistent", 1);   // 60 Hz asked for: RADV leaves the output alone
  printf("[ps5] output %d Hz asked of the Vulkan screen%s\n", hz,
         hz == 120 && !found ? " (no readable param.json: RADV won't offer 120 Hz)" : "");
#else
  typedef EGLBoolean (*SetRefresh)(EGLDisplay, EGLint);
  SetRefresh set = (SetRefresh)eglGetProcAddress("eglSetDisplayRefreshPS5");
  EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLBoolean ok = set && display != EGL_NO_DISPLAY ? set(display, hz) : EGL_FALSE;
  printf("[ps5] output %d Hz requested: %s\n", hz,
         !set ? "driver has no runtime display modes" : ok ? "ok" : "refused");
#endif
}

// The TV's resolution, read before the driver opens the video output: a
// port opened and closed here, as the driver does. 0 when unknown.
extern "C" int sceVideoOutOpen(int32_t, int32_t, int32_t, const void *);
extern "C" int sceVideoOutClose(int32_t);
struct PS5ResolutionStatus
{
  uint32_t fullWidth, fullHeight, paneWidth, paneHeight;
  uint64_t refreshRate;
  float screenInches;
  uint32_t reserved[4];
};
static_assert(sizeof(PS5ResolutionStatus) == 48, "SceVideoOutResolutionStatus size");
extern "C" int sceVideoOutGetResolutionStatus(int32_t, PS5ResolutionStatus *);

static unsigned DisplayHeight()
{
  int handle = sceVideoOutOpen(0xff, 0, 0, nullptr);
  if (handle < 0)
  {
    printf("[ps5] display resolution: video out open failed (%08x)\n", (unsigned)handle);
    return 0;
  }
  PS5ResolutionStatus status = {};
  int rc = sceVideoOutGetResolutionStatus(handle, &status);
  sceVideoOutClose(handle);
  printf("[ps5] display resolution: %ux%u (rc %08x)\n", status.fullWidth, status.fullHeight, (unsigned)rc);
  return rc == 0 ? status.fullHeight : 0;
}

static std::vector<std::string> ReadArgs(const std::string &path)
{
  std::vector<std::string> args;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line))
  {
    size_t hash = line.find('#');
    if (hash != std::string::npos)
      line.erase(hash);
    std::istringstream words(line);
    std::string word;
    while (words >> word)
      args.push_back(word);
  }
  return args;
}

int main(int, char **)
{
  Thread::UseIEEEDenormals();   // the PS5 starts threads with flush-to-zero on
  PS5Crumb("main entered");
  std::string root = "/data/supermodel";
  if (!Writable(root))
  {
    root = "/download0/supermodel";
    Writable(root);
  }
  setenv("SUPERMODEL_ROOT", root.c_str(), 1);
  setenv("HOME", root.c_str(), 1);
  const std::vector<std::string> folderNotes = LowercaseFolders(root);

  const std::string logDir = root + "/log";
  mkdir(logDir.c_str(), 0777);
  const std::string logFile = logDir + "/console.txt";
  rename(logFile.c_str(), (logDir + "/console.prev.txt").c_str());
  if (freopen(logFile.c_str(), "w", stdout))
    setvbuf(stdout, nullptr, _IOLBF, 0);
  if (freopen(logFile.c_str(), "a", stderr))
    setvbuf(stderr, nullptr, _IONBF, 0);
  {
    std::string build = "?";
    if (FILE *f = fopen(PS5AppFile("assets/ps5-version.txt").c_str(), "r"))
    {
      char buf[64] = {};
      if (fgets(buf, sizeof(buf), f))
        build = buf;
      fclose(f);
      while (!build.empty() && (build.back() == '\n' || build.back() == '\r'))
        build.pop_back();
    }
    printf("[ps5] Supermodel PS5 build %s\n", build.c_str());
  }
  printf("[ps5] Supermodel starting, data root %s\n", root.c_str());
  for (const std::string &n : folderNotes)
    printf("[ps5] folders: %s\n", n.c_str());
  PS5Crumb("console log opened");
#ifdef SUPERMODEL_PS5_VULKAN
  // Before any thread starts: the unlock the standalone Station apps ask for
  // (a loaded HEN, then the Lapy helper beside eboot.bin). The sandbox
  // refuses fstatfs, so without it the shelf's About > Drives reads nothing
  // and the extended and USB drives aren't found. Sandboxed as before when
  // nothing answers.
  if (station_embedded_unlock)
  {
    char why[256] = {};
    const bool unlocked = station_embedded_unlock(why, sizeof(why));
    printf("[ps5] storage: %s%s%s\n", unlocked ? "unlocked" : "sandboxed", unlocked ? "" : ": ", unlocked ? "" : why);
  }
  InstallCrashReport();
  s_stepsToConsole = true;
#endif

  // Report how much of the heap (ps5/native/supermodel_shims.c asks for 1 GiB)
  // the app really got: the Model 3 object alone needs about 241 MB.
  {
    size_t largest = 0;
    for (size_t mb = 1024; mb >= 64; mb -= 64)
    {
      if (void *p = malloc(mb << 20))
      {
        free(p);
        largest = mb;
        break;
      }
    }
    printf("[ps5] largest heap block: %zu MB\n", largest);
    char crumb[64];
    snprintf(crumb, sizeof(crumb), "heap largest block %zu MB", largest);
    PS5Crumb(crumb);
  }

  // OpenGL driver settings, read when the driver starts (SDL video init).
  // The async driver build (ps5/patches/ps5-opengl-async.patch) queues
  // multi-draws without waiting (PS5_ASYNC_MULTIDRAW) and keeps compiled
  // shaders in a cache; the stock driver ignores all three. A variable that is
  // already set is left alone, and <root>/config/driver-env.txt may hold more
  // NAME=VALUE lines (one per line) for experiments.
  {
    const std::string cacheDir = root + "/cache";
    mkdir(cacheDir.c_str(), 0777);
    mkdir((cacheDir + "/shaders").c_str(), 0777);
    setenv("PS5_SHADER_CACHE_DIR", (cacheDir + "/shaders").c_str(), 0);
    setenv("PS5_ASYNC_MULTIDRAW", "1", 0);
    setenv("PS5_VSYNC_STRICT", "1", 0);
    std::ifstream env(root + "/config/driver-env.txt");
    std::string line;
    while (std::getline(env, line))
    {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      size_t eq = line.find('=');
      if (line.empty() || line[0] == '#' || eq == std::string::npos)
        continue;
      setenv(line.substr(0, eq).c_str(), line.substr(eq + 1).c_str(), 1);
      printf("[ps5] driver env %s\n", line.c_str());
    }
  }

  // chdir() is refused (EPERM) for native titles; every path used is absolute.

  const std::string configDir = root + "/config";
  mkdir(configDir.c_str(), 0777);
  mkdir((root + "/roms").c_str(), 0777);
  for (const char *name : { "Games.xml", "Music.xml" })
    CopyIfChanged(PS5AppFile(std::string("assets/Config/") + name), configDir + "/" + name);
  // Supermodel.ini is replaced when the shipped copy has a newer
  // "; ps5-ini-version:" line; the old one is kept as Supermodel.ini.bak.
  {
    const std::string shipped = PS5AppFile("assets/Config/Supermodel.ini");
    const std::string installed = configDir + "/Supermodel.ini";
    bool upgraded = false;
    if (IsFile(installed) && IniVersion(installed) < IniVersion(shipped))
    {
      rename(installed.c_str(), (installed + ".bak").c_str());
      printf("[ps5] Supermodel.ini updated (old one saved as Supermodel.ini.bak)\n");
      upgraded = true;
    }
    CopyIfMissing(shipped, installed);
    // The settings the in-game menu changes are carried over to the new file.
    if (upgraded)
    {
      std::vector<std::pair<std::string, std::string>> keep;
      // (WideScreen and WideBackground are on from version 6 on: an older file's 0 is not kept)
      const bool keepWide = IniVersion(installed + ".bak") >= 6;   // (0.1.23 shipped version 6 with both on)
      for (const char *key : { "WideScreen", "WideBackground", "Stretch", "RefreshRate", "MusicVolume", "SoundVolume",
                               "Supersampling", "SupersamplingChosen", "UpscaleMode", "CRTcolors", "NFSShare", "NFSROMFolder", "ROMSource",
                               "VideoOutRate", "ShowFrameRate", "Crosshairs", "GunAim", "StartIn", "InvertStickY", "ForceFeedback", "LinkedPlayers", "GunTipsShown" })
      {
        if (!keepWide && (!strcmp(key, "WideScreen") || !strcmp(key, "WideBackground")))
          continue;
        std::string v = PS5Ini::GetGlobal(installed + ".bak", key);
        if (!v.empty())
          keep.push_back({ key, strncmp(key, "NFS", 3) && strcmp(key, "ROMSource") ? v : "\"" + v + "\"" });   // text settings stay quoted
      }
      if (!keep.empty() && PS5Ini::SetGlobal(installed, keep))
        printf("[ps5] kept %zu menu settings from the old Supermodel.ini\n", keep.size());
    }
  }
  // Supersampling follows the TV (2x on a 2160p one) until it is changed in a menu
  {
    const std::string ini = configDir + "/Supermodel.ini";
    if (PS5Ini::GetGlobal(ini, "SupersamplingChosen") != "1")
    {
      unsigned height = DisplayHeight();
      if (height)
      {
        const char *ss = height >= 2160 ? "2" : "1";
        if (PS5Ini::GetGlobal(ini, "Supersampling") != ss && PS5Ini::SetGlobal(ini, { { "Supersampling", ss } }))
          printf("[ps5] Supersampling = %s for a %u-line display\n", ss, height);
      }
    }
  }
  {
    const std::string rate = IniValue(configDir + "/Supermodel.ini", "VideoOutRate");
    if (atoi(rate.c_str()) == 120)
      RequestOutputRate(120);
#ifdef SUPERMODEL_PS5_VULKAN
    else
      RequestOutputRate(60);
#endif
  }
  const std::string assetsDir = root + "/assets";
  mkdir(assetsDir.c_str(), 0777);
  for (const char *name : { "p1crosshair.bmp", "p2crosshair.bmp" })
    CopyIfMissing(PS5AppFile(std::string("assets/Assets/") + name), assetsDir + "/" + name);

  std::vector<std::string> args = { "supermodel" };
  const std::string argsFile = root + "/args.txt";
  if (IsFile(argsFile))
  {
    for (auto &a : ReadArgs(argsFile))
      args.push_back(a);
  }
  // Relative ROM names in args.txt are looked up in ROMs/.
  for (size_t i = 1; i < args.size(); i++)
  {
    const std::string &a = args[i];
    if (!a.empty() && a[0] != '-' && a[0] != '/' && IsFile(root + "/roms/" + a))
      args[i] = root + "/roms/" + a;
  }
  // Always full screen on the TV.
  // The driver's SDL video backend accepts exactly one 1920x1080 window, so the
  // window is always 1080p; Supermodel keeps the game's aspect ratio inside it
  // (set Stretch = 1 or WideScreen = 1 in Supermodel.ini to change that).
  args.insert(args.begin() + 1, "-fullscreen");
  args.insert(args.begin() + 1, "-res=1920,1080");

  std::vector<char *> argv;
  for (auto &a : args)
  {
    printf("[ps5] argv: %s\n", a.c_str());
    argv.push_back(const_cast<char *>(a.c_str()));
  }
  argv.push_back(nullptr);

  fflush(stdout);
  PS5Crumb("calling Supermodel main");
  int rc = SupermodelMain((int)args.size(), argv.data());
  PS5Crumb("Supermodel main returned");
  printf("[ps5] Supermodel exited with %d\n", rc);
  fflush(stdout);
  sceSystemServiceLoadExec("exit", nullptr);
  return rc;
}
