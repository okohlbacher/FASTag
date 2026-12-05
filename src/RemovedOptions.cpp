// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "RemovedOptions.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace FASTag::Removed
{
  namespace
  {
    // data/cli/removed-options.tsv, one string literal per line (CMakeLists.txt
    // generates it; cmake/embed-tsv.cmake).
    const char* const TSV_LINES[] = {
#include "RemovedOptionsTable.inc"
    };

    std::vector<std::string> splitTabs(const std::string& line)
    {
      std::vector<std::string> out;
      std::string cell;
      std::istringstream in(line);
      while (std::getline(in, cell, '\t')) out.push_back(cell);
      if (!line.empty() && line.back() == '\t') out.emplace_back();
      return out;
    }

    std::vector<Row> parse()
    {
      std::vector<Row> rows;
      bool header = false;
      for (const char* l : TSV_LINES)
      {
        std::string line(l);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (!header)
        {
          if (line != "name\tvalue\treplacement\tremoved_in\treason\tapp\told_default")
            throw std::runtime_error("removed-options.tsv: unexpected header: " + line);
          header = true;
          continue;
        }
        const std::vector<std::string> c = splitTabs(line);
        if (c.size() != 7) throw std::runtime_error("removed-options.tsv: not 7 cells: " + line);
        const auto cell = [](const std::string& s) { return s == "-" ? std::string() : s; };
        Row r{c[0], cell(c[1]), cell(c[2]), c[3], c[4], c[5], cell(c[6])};
        if (r.name.empty() || r.removed_in.empty() || r.reason.empty() || r.app.empty())
          throw std::runtime_error("removed-options.tsv: empty name, removed_in, reason or app: " + line);
        rows.push_back(std::move(r));
      }
      if (!header) throw std::runtime_error("removed-options.tsv: no header");
      return rows;
    }

    bool isOption(const std::string& a)
    {
      const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; };
      return a.size() > 1 && a[0] == '-' && (letter(a[1]) || (a.size() > 2 && a[1] == '-' && letter(a[2])));
    }

    void addOnce(std::vector<const Row*>& found, const Row* r)
    {
      if (r && std::find(found.begin(), found.end(), r) == found.end()) found.push_back(r);
    }

    std::string unescapeXml(std::string s)
    {
      static const std::pair<const char*, const char*> ents[] = {
          {"&quot;", "\""}, {"&apos;", "'"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&amp;", "&"}};
      for (const auto& [e, c] : ents)
      {
        for (size_t p = s.find(e); p != std::string::npos; p = s.find(e, p + 1)) s.replace(p, std::string(e).size(), c);
      }
      return s;
    }

    /// The attribute @p key of the tag text @p tag (between '<' and '>'), unescaped; empty when absent.
    std::string attribute(const std::string& tag, const std::string& key)
    {
      size_t p = 0;
      while ((p = tag.find(key, p)) != std::string::npos)
      {
        const bool start = p > 0 && std::isspace(static_cast<unsigned char>(tag[p - 1]));
        size_t q = p + key.size();
        while (q < tag.size() && std::isspace(static_cast<unsigned char>(tag[q]))) ++q;
        if (start && q < tag.size() && tag[q] == '=')
        {
          ++q;
          while (q < tag.size() && std::isspace(static_cast<unsigned char>(tag[q]))) ++q;
          if (q < tag.size() && (tag[q] == '"' || tag[q] == '\''))
          {
            const size_t e = tag.find(tag[q], q + 1);
            if (e == std::string::npos) return std::string();
            return unescapeXml(tag.substr(q + 1, e - q - 1));
          }
        }
        p += key.size();
      }
      return std::string();
    }

    void scanXml(const std::string& text, std::vector<const Row*>& found)
    {
      std::vector<std::string> nodes;
      size_t p = 0;
      while ((p = text.find('<', p)) != std::string::npos)
      {
        if (text.compare(p, 4, "<!--") == 0)
        {
          const size_t e = text.find("-->", p);
          if (e == std::string::npos) return;
          p = e + 3;
          continue;
        }
        const size_t e = text.find('>', p);
        if (e == std::string::npos) return;
        const std::string tag = text.substr(p + 1, e - p - 1);
        p = e + 1;
        size_t n = 0;
        while (n < tag.size() && !std::isspace(static_cast<unsigned char>(tag[n])) && tag[n] != '/') ++n;
        const std::string elem = tag.substr(0, n);
        const bool self_closing = !tag.empty() && tag.back() == '/';
        if (elem.empty() && tag.compare(0, 5, "/NODE") == 0)
        {
          if (!nodes.empty()) nodes.pop_back();
          continue;
        }
        if (elem == "NODE")
        {
          if (!self_closing) nodes.push_back(attribute(tag, "name"));
          continue;
        }
        if (elem != "ITEM" && elem != "ITEMLIST") continue;
        if (nodes.empty() || (nodes.front() != "FASTag" && nodes.front() != "common")) continue;
        const std::string name = attribute(tag, "name");
        addOnce(found, find(name));
        if (elem == "ITEM")
        {
          const std::string value = attribute(tag, "value");
          if (!value.empty()) addOnce(found, find(name, value));
        }
      }
    }

    void scanJson(const std::string& text, std::vector<const Row*>& found)
    {
      // Keys are "name": ...; a value row needs "name": "value".
      size_t p = 0;
      while ((p = text.find('"', p)) != std::string::npos)
      {
        const size_t e = text.find('"', p + 1);
        if (e == std::string::npos) return;
        const std::string key = text.substr(p + 1, e - p - 1);
        size_t q = e + 1;
        while (q < text.size() && std::isspace(static_cast<unsigned char>(text[q]))) ++q;
        if (q < text.size() && text[q] == ':')
        {
          addOnce(found, find(key));
          ++q;
          while (q < text.size() && std::isspace(static_cast<unsigned char>(text[q]))) ++q;
          if (q < text.size() && text[q] == '"')
          {
            const size_t ve = text.find('"', q + 1);
            if (ve != std::string::npos) addOnce(found, find(key, text.substr(q + 1, ve - q - 1)));
          }
        }
        p = e + 1;
      }
    }
  } // namespace

  const std::vector<Row>& table()
  {
    static const std::vector<Row> rows = parse();
    return rows;
  }

  const Row* find(const std::string& name, const std::string& value)
  {
    for (const Row& r : table())
      if (r.name == name && r.value == value) return &r;
    return nullptr;
  }

  std::string message(const Row& r, const std::string& where)
  {
    std::string m = "-" + r.name + (r.value.empty() ? "" : " " + r.value) + (where.empty() ? "" : " (" + where + ")") +
                    " was removed in " + r.removed_in + " (" + r.reason + "); ";
    m += r.replacement.empty() ? "no replacement." : "use " + r.replacement + ".";
    return m;
  }

  std::vector<const Row*> inArgs(const std::vector<std::string>& args)
  {
    std::vector<const Row*> found;
    for (size_t i = 0; i < args.size(); ++i)
    {
      if (!isOption(args[i])) continue;
      const std::string name = args[i].substr(args[i][1] == '-' ? 2 : 1);
      addOnce(found, find(name));
      if (i + 1 < args.size() && !isOption(args[i + 1])) addOnce(found, find(name, args[i + 1]));
    }
    return found;
  }

  std::vector<const Row*> inIniFile(const std::string& path)
  {
    std::vector<const Row*> found;
    std::ifstream in(path, std::ios::binary);
    if (!in) return found;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t first = text.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
    if (first != std::string::npos && text[first] == '{') scanJson(text, found);
    else scanXml(text, found);
    return found;
  }

  bool check(const std::vector<std::string>& args, std::vector<std::string>& messages)
  {
    messages.clear();
    for (const Row* r : inArgs(args)) messages.push_back(message(*r, ""));
    for (size_t i = 0; i + 1 < args.size(); ++i)
    {
      if (args[i] != "-ini" && args[i] != "--ini") continue;
      for (const Row* r : inIniFile(args[i + 1])) messages.push_back(message(*r, "in " + args[i + 1]));
    }
    return !messages.empty();
  }
}
