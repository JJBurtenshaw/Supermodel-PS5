/*
 * Supermodel PS5 port: small in-place editor for Supermodel.ini.
 * See PS5IniEdit.h.
 */
#include "PS5IniEdit.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace
{
  std::string Trim(const std::string &s)
  {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
      return std::string();
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
  }

  std::string Lower(std::string s)
  {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
  }

  // "[ Global ]" -> "global"; "" when the line is not a section header
  std::string SectionName(const std::string &line)
  {
    std::string t = Trim(line);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']')
      return std::string();
    return Lower(Trim(t.substr(1, t.size() - 2)));
  }

  bool IsSection(const std::string &line)
  {
    std::string t = Trim(line);
    return t.size() >= 2 && t.front() == '[' && t.back() == ']';
  }

  // The key of a "Key = value" line, lower case; "" for comments and others
  std::string KeyOf(const std::string &line)
  {
    std::string t = Trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#')
      return std::string();
    size_t eq = t.find('=');
    if (eq == std::string::npos)
      return std::string();
    return Lower(Trim(t.substr(0, eq)));
  }

  std::vector<std::string> ReadLines(const std::string &path)
  {
    std::vector<std::string> lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line))
    {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(line);
    }
    return lines;
  }

  // [first, last) line range of the global section's body. Settings before
  // any section header also belong to it (the INI reader treats them so).
  void GlobalRange(const std::vector<std::string> &lines, size_t *first, size_t *last, bool *found)
  {
    *found = false;
    for (size_t i = 0; i < lines.size(); i++)
    {
      if (SectionName(lines[i]) == "global")
      {
        *found = true;
        *first = i + 1;
        *last = lines.size();
        for (size_t j = i + 1; j < lines.size(); j++)
        {
          if (IsSection(lines[j]))
          {
            *last = j;
            break;
          }
        }
        return;
      }
    }
    *first = 0;
    *last = lines.size();
    for (size_t j = 0; j < lines.size(); j++)
    {
      if (IsSection(lines[j]))
      {
        *last = j;
        break;
      }
    }
  }
}

bool PS5Ini::SetGlobal(const std::string &path, const std::vector<std::pair<std::string, std::string>> &values)
{
  std::vector<std::string> lines = ReadLines(path);
  for (auto &kv : values)
  {
    size_t first, last;
    bool found;
    GlobalRange(lines, &first, &last, &found);
    std::string newLine = kv.first + " = " + kv.second;
    bool replaced = false;
    for (size_t i = first; i < last; i++)
    {
      if (KeyOf(lines[i]) == Lower(kv.first))
      {
        lines[i] = newLine;
        replaced = true;
        break;
      }
    }
    if (replaced)
      continue;
    if (!found)
    {
      // no section header: add one at the top
      lines.insert(lines.begin(), "[ Global ]");
      first = 1;
      last++;
    }
    // after the section's last non-blank line
    size_t at = last;
    while (at > first && Trim(lines[at - 1]).empty())
      at--;
    lines.insert(lines.begin() + at, newLine);
  }

  const std::string tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    if (!out)
      return false;
    for (auto &l : lines)
      out << l << '\n';
    out.flush();
    if (!out)
      return false;
  }
  return std::rename(tmp.c_str(), path.c_str()) == 0;
}

std::string PS5Ini::GetGlobal(const std::string &path, const std::string &key)
{
  std::vector<std::string> lines = ReadLines(path);
  size_t first, last;
  bool found;
  GlobalRange(lines, &first, &last, &found);
  for (size_t i = first; i < last; i++)
  {
    if (KeyOf(lines[i]) == Lower(key))
    {
      std::string v = Trim(lines[i].substr(lines[i].find('=') + 1));
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
        v = v.substr(1, v.size() - 2);
      return v;
    }
  }
  return std::string();
}
