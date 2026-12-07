/*
 * Supermodel PS5 port: small in-place editor for Supermodel.ini.
 *
 * Changes "Key = value" lines in the [ Global ] section and keeps every other
 * line (comments, other sections, order) as it is. Keys that are missing are
 * added at the end of the section.
 */
#ifndef INCLUDED_PS5INIEDIT_H
#define INCLUDED_PS5INIEDIT_H

#include <string>
#include <utility>
#include <vector>

namespace PS5Ini
{
  // Sets the keys in the [ Global ] section. Returns false if the file could
  // not be written.
  bool SetGlobal(const std::string &path, const std::vector<std::pair<std::string, std::string>> &values);

  // The value of a key in the [ Global ] section (quotes removed), or "" when
  // it is not there.
  std::string GetGlobal(const std::string &path, const std::string &key);

  // The same for any other section ("[ scud ]"), made at the end of the file
  // when it is missing; the file is made when it is missing too.
  bool SetSection(const std::string &path, const std::string &section,
                  const std::vector<std::pair<std::string, std::string>> &values);
  // Every "Key = value" of a section (quotes removed), in order.
  std::vector<std::pair<std::string, std::string>> GetSection(const std::string &path, const std::string &section);
  // Takes a section and its lines out of the file.
  bool RemoveSection(const std::string &path, const std::string &section);
}

#endif
