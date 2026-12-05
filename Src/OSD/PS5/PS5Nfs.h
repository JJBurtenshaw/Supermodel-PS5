/*
 * Supermodel PS5 port: ROM sets (and their Skraper art) on an NFS share.
 *
 * A user-space NFS client (libnfs): the share is given as a URL,
 * nfs://server/export/optional/sub/folder. Supermodel reads zips with stdio,
 * so a chosen ROM set is copied from the share to the PS5 first.
 */
#ifndef INCLUDED_PS5NFS_H
#define INCLUDED_PS5NFS_H

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace PS5Nfs
{
  struct Entry
  {
    std::string name;
    bool dir = false;
    uint64_t size = 0;
  };

  // Connects to the share (once; later calls reuse it). Paths below are
  // relative to the URL's folder ("" is that folder).
  bool Connect(const std::string &url, std::string *error);
  bool Connected();
  void Disconnect();
  std::string Describe();   // "server:/export/sub"

  bool List(const std::string &path, std::vector<Entry> *entries);
  bool Size(const std::string &path, uint64_t *size);
  bool ReadAll(const std::string &path, std::vector<uint8_t> *data, size_t maxBytes);
  // Copies a file to the PS5; progress(done, total) returns false to cancel.
  bool CopyTo(const std::string &path, const std::string &localFile,
              const std::function<bool(uint64_t, uint64_t)> &progress, std::string *error);
}

#endif
