/*
 * Supermodel PS5 port: process entry point.
 *
 * The upstream SDL main() is compiled as SupermodelMain() (see
 * Makefiles/Makefile.PS5). This wrapper prepares the PS5 environment, builds
 * a command line and calls it:
 *
 *  1. Picks the data root: /data/supermodel if writable, else
 *     /download0/supermodel. Exports it as SUPERMODEL_ROOT.
 *  2. Sends stdout/stderr to <root>/Log/console.txt (one file per launch,
 *     previous one kept as console.prev.txt) so console output can be fetched
 *     over FTP.
 *  3. Seeds <root>/Config with the default Games.xml, Music.xml and
 *     Supermodel.ini shipped in the app (/app0/assets/Config) when they are missing.
 *  4. Reads arguments from <root>/args.txt (one per line or space separated,
 *     '#' starts a comment). Without that file it boots <root>/ROMs/scud.zip
 *     when present, otherwise the built-in ROM picker.
 *  5. Exits through sceSystemServiceLoadExec("exit"), which the native
 *     runtime needs instead of a plain return.
 */
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

extern int SupermodelMain(int argc, char **argv);

extern "C" int sceSystemServiceLoadExec(const char *path, char *const *args);
extern "C" int sceSystemServiceHideSplashScreen(void);

// Boot breadcrumbs: raw, unbuffered writes that work before stdio, static
// constructors or our own logging are set up. Written to both /data and the
// title's /download0 so at least one is reachable over FTP.
static const char *const kCrumbFiles[] = { "/data/supermodel-boot.txt", "/download0/supermodel-boot.txt" };

void PS5Crumb(const char *msg)
{
  for (const char *path : kCrumbFiles)
  {
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0)
    {
      write(fd, msg, strlen(msg));
      write(fd, "\n", 1);
      fsync(fd);
      close(fd);
    }
  }
}

__attribute__((constructor(101))) static void PS5EarlyCrumb()
{
  for (const char *path : kCrumbFiles)
    unlink(path);
  PS5Crumb("1 first constructor");
}

__attribute__((constructor(65535))) static void PS5LateCrumb()
{
  PS5Crumb("2 constructors done (if no Main.cpp statics ran after this)");
}

static bool IsFile(const std::string &path)
{
  struct stat st;
  return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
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
  PS5Crumb("3 main entered");
  std::string root = "/data/supermodel";
  if (!Writable(root))
  {
    root = "/download0/supermodel";
    Writable(root);
  }
  setenv("SUPERMODEL_ROOT", root.c_str(), 1);
  setenv("HOME", root.c_str(), 1);

  const std::string logDir = root + "/Log";
  mkdir(logDir.c_str(), 0777);
  const std::string logFile = logDir + "/console.txt";
  rename(logFile.c_str(), (logDir + "/console.prev.txt").c_str());
  if (freopen(logFile.c_str(), "w", stdout))
    setvbuf(stdout, nullptr, _IOLBF, 0);
  if (freopen(logFile.c_str(), "a", stderr))
    setvbuf(stderr, nullptr, _IONBF, 0);
  printf("[ps5] Supermodel starting, data root %s\n", root.c_str());
  PS5Crumb("4 console log opened");

  if (chdir(root.c_str()) != 0)
    printf("[ps5] chdir(%s) failed: %s\n", root.c_str(), strerror(errno));

  const std::string configDir = root + "/Config";
  mkdir(configDir.c_str(), 0777);
  mkdir((root + "/ROMs").c_str(), 0777);
  for (const char *name : { "Games.xml", "Music.xml", "Supermodel.ini" })
    CopyIfMissing(std::string("/app0/assets/Config/") + name, configDir + "/" + name);
  const std::string assetsDir = root + "/Assets";
  mkdir(assetsDir.c_str(), 0777);
  for (const char *name : { "p1crosshair.bmp", "p2crosshair.bmp" })
    CopyIfMissing(std::string("/app0/assets/Assets/") + name, assetsDir + "/" + name);

  std::vector<std::string> args = { "supermodel" };
  const std::string argsFile = root + "/args.txt";
  if (IsFile(argsFile))
  {
    for (auto &a : ReadArgs(argsFile))
      args.push_back(a);
  }
  else if (IsFile(root + "/ROMs/scud.zip"))
  {
    args.push_back(root + "/ROMs/scud.zip");
  }
  // Relative ROM names in args.txt are looked up in ROMs/.
  for (size_t i = 1; i < args.size(); i++)
  {
    const std::string &a = args[i];
    if (!a.empty() && a[0] != '-' && a[0] != '/' && IsFile(root + "/ROMs/" + a))
      args[i] = root + "/ROMs/" + a;
  }
  // Always full screen on the TV. With no arguments at all upstream shows its
  // ROM picker, which needs argc == 1.
  if (args.size() > 1)
    args.insert(args.begin() + 1, "-fullscreen");

  std::vector<char *> argv;
  for (auto &a : args)
  {
    printf("[ps5] argv: %s\n", a.c_str());
    argv.push_back(const_cast<char *>(a.c_str()));
  }
  argv.push_back(nullptr);

  fflush(stdout);
  PS5Crumb("5 calling Supermodel main");
  int rc = SupermodelMain((int)args.size(), argv.data());
  PS5Crumb("6 Supermodel main returned");
  printf("[ps5] Supermodel exited with %d\n", rc);
  fflush(stdout);
  sceSystemServiceLoadExec("exit", nullptr);
  return rc;
}
