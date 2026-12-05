/*
 * Supermodel PS5 port: ROM sets on an NFS share. See PS5Nfs.h.
 */
#include "PS5Nfs.h"

#include <cstdio>
#include <cstring>
#include <sys/time.h>
#include <nfsc/libnfs.h>
#include <nfsc/libnfs-raw-mount.h>
#include <nfsc/libnfs-raw-nfs.h>

namespace
{
  nfs_context *s_nfs = nullptr;
  std::string s_server, s_export, s_base;   // s_base: folder under the export ("" or "/a/b")
  std::string s_url;

  std::vector<std::string> Split(const std::string &path)
  {
    std::vector<std::string> parts;
    size_t i = 0;
    while (i < path.size())
    {
      size_t j = path.find('/', i);
      if (j == std::string::npos)
        j = path.size();
      if (j > i)
        parts.push_back(path.substr(i, j - i));
      i = j + 1;
    }
    return parts;
  }

  std::string Join(const std::vector<std::string> &parts, size_t from, size_t to)
  {
    std::string s;
    for (size_t i = from; i < to; i++)
      s += "/" + parts[i];
    return s;
  }

  std::string Full(const std::string &path)
  {
    std::string p = s_base;
    for (auto &part : Split(path))
      p += "/" + part;
    return p.empty() ? std::string("/") : p;
  }

  bool TryMount(const std::string &exportPath, std::string *error)
  {
    nfs_context *nfs = nfs_init_context();
    if (!nfs)
    {
      *error = "could not start the NFS client";
      return false;
    }
    nfs_set_timeout(nfs, 8000);
    int rc = nfs_mount(nfs, s_server.c_str(), exportPath.c_str());
    if (rc != 0)
    {
      *error = std::string(nfs_get_error(nfs) ? nfs_get_error(nfs) : "mount failed");
      nfs_destroy_context(nfs);
      return false;
    }
    s_nfs = nfs;
    return true;
  }
}

bool PS5Nfs::Connect(const std::string &url, std::string *error)
{
  if (s_nfs && url == s_url)
    return true;
  Disconnect();

  const std::string prefix = "nfs://";
  if (url.compare(0, prefix.size(), prefix) != 0)
  {
    *error = "the share must start with nfs://";
    return false;
  }
  std::string rest = url.substr(prefix.size());
  size_t slash = rest.find('/');
  s_server = rest.substr(0, slash);
  std::vector<std::string> parts = Split(slash == std::string::npos ? std::string() : rest.substr(slash));
  if (s_server.empty() || parts.empty())
  {
    *error = "the share needs a server and an export, e.g. nfs://192.168.1.10/volume1/share/";
    return false;
  }

  // The export is the longest one the server lists that the path starts
  // with; if the list can't be had, the path is tried from longest to shortest.
  std::vector<size_t> candidates;
  if (exportnode *exports = mount_getexports_timeout(s_server.c_str(), 8000))
  {
    size_t best = 0;
    for (exportnode *e = exports; e; e = e->ex_next)
    {
      std::vector<std::string> ex = Split(e->ex_dir ? e->ex_dir : "");
      if (ex.empty() || ex.size() > parts.size() || ex.size() <= best)
        continue;
      bool match = true;
      for (size_t i = 0; i < ex.size() && match; i++)
        match = ex[i] == parts[i];
      if (match)
        best = ex.size();
    }
    mount_free_export_list(exports);
    if (best)
      candidates.push_back(best);
  }
  for (size_t n = parts.size(); n >= 1; n--)
    if (candidates.empty() || n != candidates[0])
      candidates.push_back(n);

  std::string lastError;
  for (size_t n : candidates)
  {
    s_export = Join(parts, 0, n);
    if (TryMount(s_export, &lastError))
    {
      s_base = Join(parts, n, parts.size());
      s_url = url;
      printf("[ps5-nfs] mounted %s:%s, folder \"%s\"\n", s_server.c_str(), s_export.c_str(), s_base.c_str());
      fflush(stdout);
      return true;
    }
    printf("[ps5-nfs] mount %s:%s failed: %s\n", s_server.c_str(), s_export.c_str(), lastError.c_str());
  }
  fflush(stdout);
  *error = "could not mount " + url + ": " + lastError;
  return false;
}

bool PS5Nfs::Connected()
{
  return s_nfs != nullptr;
}

void PS5Nfs::Disconnect()
{
  if (s_nfs)
  {
    nfs_umount(s_nfs);
    nfs_destroy_context(s_nfs);
    s_nfs = nullptr;
  }
  s_url.clear();
}

std::string PS5Nfs::Describe()
{
  return s_server + ":" + s_export + s_base;
}

bool PS5Nfs::List(const std::string &path, std::vector<Entry> *entries)
{
  entries->clear();
  if (!s_nfs)
    return false;
  nfsdir *dir = nullptr;
  if (nfs_opendir(s_nfs, Full(path).c_str(), &dir) != 0)
    return false;
  while (nfsdirent *e = nfs_readdir(s_nfs, dir))
  {
    if (!e->name || !strcmp(e->name, ".") || !strcmp(e->name, ".."))
      continue;
    Entry en;
    en.name = e->name;
    en.dir = e->type == NF3DIR;
    en.size = e->size;
    entries->push_back(en);
  }
  nfs_closedir(s_nfs, dir);
  return true;
}

bool PS5Nfs::Size(const std::string &path, uint64_t *size)
{
  if (!s_nfs)
    return false;
  struct nfs_stat_64 st;
  if (nfs_stat64(s_nfs, Full(path).c_str(), &st) != 0)
    return false;
  *size = st.nfs_size;
  return true;
}

bool PS5Nfs::ReadAll(const std::string &path, std::vector<uint8_t> *data, size_t maxBytes)
{
  data->clear();
  if (!s_nfs)
    return false;
  nfsfh *fh = nullptr;
  if (nfs_open(s_nfs, Full(path).c_str(), 0 /* O_RDONLY */, &fh) != 0)
    return false;
  uint8_t buf[65536];
  bool ok = true;
  for (;;)
  {
    int n = nfs_read(s_nfs, fh, sizeof(buf), buf);
    if (n < 0)
    {
      ok = false;
      break;
    }
    if (n == 0)
      break;
    data->insert(data->end(), buf, buf + n);
    if (data->size() > maxBytes)
    {
      ok = false;
      break;
    }
  }
  nfs_close(s_nfs, fh);
  return ok;
}

bool PS5Nfs::CopyTo(const std::string &path, const std::string &localFile,
                    const std::function<bool(uint64_t, uint64_t)> &progress, std::string *error)
{
  if (!s_nfs)
  {
    *error = "not connected";
    return false;
  }
  uint64_t total = 0;
  Size(path, &total);
  nfsfh *fh = nullptr;
  if (nfs_open(s_nfs, Full(path).c_str(), 0 /* O_RDONLY */, &fh) != 0)
  {
    *error = std::string("could not open ") + path + ": " + (nfs_get_error(s_nfs) ? nfs_get_error(s_nfs) : "");
    return false;
  }
  const std::string tmp = localFile + ".part";
  FILE *out = fopen(tmp.c_str(), "wb");
  if (!out)
  {
    nfs_close(s_nfs, fh);
    *error = "could not write " + tmp;
    return false;
  }
  std::vector<uint8_t> buf(1 << 20);
  uint64_t done = 0;
  bool ok = true;
  struct timeval t0, t1;
  gettimeofday(&t0, nullptr);
  for (;;)
  {
    int n = nfs_read(s_nfs, fh, buf.size(), buf.data());
    if (n < 0)
    {
      *error = std::string("read failed: ") + (nfs_get_error(s_nfs) ? nfs_get_error(s_nfs) : "");
      ok = false;
      break;
    }
    if (n == 0)
      break;
    if (fwrite(buf.data(), 1, size_t(n), out) != size_t(n))
    {
      *error = "could not write " + tmp + " (disk full?)";
      ok = false;
      break;
    }
    done += uint64_t(n);
    if (progress && !progress(done, total))
    {
      *error = "cancelled";
      ok = false;
      break;
    }
  }
  nfs_close(s_nfs, fh);
  if (fclose(out) != 0)
    ok = false;
  if (!ok)
  {
    remove(tmp.c_str());
    return false;
  }
  if (rename(tmp.c_str(), localFile.c_str()) != 0)
  {
    *error = "could not rename " + tmp;
    remove(tmp.c_str());
    return false;
  }
  gettimeofday(&t1, nullptr);
  double s = double(t1.tv_sec - t0.tv_sec) + double(t1.tv_usec - t0.tv_usec) / 1e6;
  printf("[ps5-nfs] copied %s (%.1f MB) in %.1f s\n", path.c_str(), double(done) / 1048576.0, s);
  fflush(stdout);
  return true;
}
