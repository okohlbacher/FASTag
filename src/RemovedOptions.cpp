// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "RemovedOptions.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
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
          if (line != "name\tvalue\treplacement\tremoved_in\treason\tapp\told_default\tini_at_default")
            throw std::runtime_error("removed-options.tsv: unexpected header: " + line);
          header = true;
          continue;
        }
        const std::vector<std::string> c = splitTabs(line);
        if (c.size() != 8) throw std::runtime_error("removed-options.tsv: not 8 cells: " + line);
        const auto cell = [](const std::string& s) { return s == "-" ? std::string() : s; };
        if (c[7] != "-" && c[7] != "ignore")
          throw std::runtime_error("removed-options.tsv: ini_at_default is neither - nor ignore: " + line);
        Row r{c[0], cell(c[1]), cell(c[2]), c[3], c[4], c[5], cell(c[6]), c[7] == "ignore"};
        if (r.ini_ignore_at_default && (!r.value.empty() || r.old_default.empty()))
          throw std::runtime_error("removed-options.tsv: ini_at_default ignore needs an option row with an old_default: " + line);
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

    void appendUtf8(std::string& out, unsigned long cp)
    {
      if (cp < 0x80) out += static_cast<char>(cp);
      else if (cp < 0x800)
      {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
      }
      else if (cp < 0x10000)
      {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
      }
      else
      {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
      }
    }

    /// An XML attribute value with its entities decoded: the five named ones and &#n; / &#xh;.
    std::string unescapeXml(const std::string& s)
    {
      std::string out;
      for (size_t i = 0; i < s.size(); ++i)
      {
        if (s[i] != '&')
        {
          out += s[i];
          continue;
        }
        const size_t e = s.find(';', i);
        if (e == std::string::npos)
        {
          out += s[i];
          continue;
        }
        const std::string ent = s.substr(i + 1, e - i - 1);
        if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "amp") out += '&';
        else if (ent.size() > 1 && ent[0] == '#')
        {
          const bool hex = ent[1] == 'x' || ent[1] == 'X';
          appendUtf8(out, std::strtoul(ent.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10));
        }
        else
        {
          out += s[i];
          continue;
        }
        i = e;
      }
      return out;
    }

    /// The attributes of a start tag's text (between '<' and '>', element name first), in order.
    std::vector<std::pair<std::string, std::string>> attributes(const std::string& tag)
    {
      std::vector<std::pair<std::string, std::string>> out;
      const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
      size_t i = 0;
      while (i < tag.size() && !space(tag[i]) && tag[i] != '/') ++i;  // the element name
      while (i < tag.size())
      {
        while (i < tag.size() && (space(tag[i]) || tag[i] == '/')) ++i;
        const size_t k = i;
        while (i < tag.size() && !space(tag[i]) && tag[i] != '=' && tag[i] != '/') ++i;
        const std::string key = tag.substr(k, i - k);
        while (i < tag.size() && space(tag[i])) ++i;
        if (key.empty() || i >= tag.size() || tag[i] != '=') break;  // not well-formed: stop
        ++i;
        while (i < tag.size() && space(tag[i])) ++i;
        if (i >= tag.size() || (tag[i] != '"' && tag[i] != '\'')) break;
        const size_t e = tag.find(tag[i], i + 1);
        if (e == std::string::npos) break;
        out.emplace_back(key, unescapeXml(tag.substr(i + 1, e - i - 1)));
        i = e + 1;
      }
      return out;
    }

    std::string attribute(const std::vector<std::pair<std::string, std::string>>& attrs, const std::string& key)
    {
      for (const auto& [k, v] : attrs)
        if (k == key) return v;
      return std::string();
    }

    /// Whether TOPPBase reads an item in NODE path @p nodes for FASTag: the instance section FASTag:1 and its
    /// subsections, common, and common:FASTag (TOPPBase::parseCommandLine_; other tools' sections are ignored).
    bool fastagSection(const std::vector<std::string>& nodes)
    {
      if (nodes.size() >= 2 && nodes[0] == "FASTag" && nodes[1] == "1") return true;
      if (!nodes.empty() && nodes[0] == "common") return nodes.size() == 1 || nodes[1] == "FASTag";
      return false;
    }

    /// Whether @p v spells @p d: the same text, or both numbers of the same value ("0" for "0.0").
    bool sameValue(const std::string& v, const std::string& d)
    {
      if (v == d) return true;
      if (v.empty() || d.empty()) return false;
      char* ev = nullptr;
      char* ed = nullptr;
      const double a = std::strtod(v.c_str(), &ev);
      const double b = std::strtod(d.c_str(), &ed);
      return *ev == '\0' && *ed == '\0' && a == b;
    }

    /// An -ini item at its old default that is ignored (Row::ini_ignore_at_default), and where it is in the text.
    struct Ignored
    {
      const Row* row;
      size_t begin;  ///< the item's '<'
      size_t end;    ///< one past its '>'
    };

    /// @p ignored null: every row counts as found (no tolerance).
    void scanXml(const std::string& text, std::vector<const Row*>& found, std::vector<Ignored>* ignored = nullptr)
    {
      std::vector<std::string> nodes;
      size_t p = 0;
      while ((p = text.find('<', p)) != std::string::npos)
      {
        // Markup that holds no element: comments, CDATA, declarations, processing instructions.
        static const std::pair<const char*, const char*> skips[] = {
            {"<!--", "-->"}, {"<![CDATA[", "]]>"}, {"<?", "?>"}, {"<!", ">"}};
        bool skipped = false;
        for (const auto& [open, close] : skips)
          if (text.compare(p, std::strlen(open), open) == 0)
          {
            const size_t e = text.find(close, p + std::strlen(open));
            if (e == std::string::npos) return;
            p = e + std::strlen(close);
            skipped = true;
            break;
          }
        if (skipped) continue;
        // The tag ends at the first '>' outside a quoted attribute value.
        size_t e = p + 1;
        char quote = 0;
        for (; e < text.size(); ++e)
        {
          if (quote) { if (text[e] == quote) quote = 0; }
          else if (text[e] == '"' || text[e] == '\'') quote = text[e];
          else if (text[e] == '>') break;
        }
        if (e >= text.size()) return;
        const std::string tag = text.substr(p + 1, e - p - 1);
        const size_t item_begin = p;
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
          if (!self_closing) nodes.push_back(attribute(attributes(tag), "name"));
          continue;
        }
        if ((elem != "ITEM" && elem != "ITEMLIST") || !fastagSection(nodes)) continue;
        const auto attrs = attributes(tag);
        const std::string name = attribute(attrs, "name");
        // 1.21.3: a self-closing ITEM at its old default of an "ignore" row goes (with a warning), not refused.
        if (const Row* r = find(name); ignored && r && r->ini_ignore_at_default && elem == "ITEM" && self_closing &&
                                       sameValue(attribute(attrs, "value"), r->old_default))
        {
          ignored->push_back({r, item_begin, p});
          continue;
        }
        addOnce(found, find(name));
        if (elem == "ITEM")
        {
          const std::string value = attribute(attrs, "value");
          if (!value.empty()) addOnce(found, find(name, value));
          // An option whose type changed (1.21: -tag_length, an int until 1.20, a list since): the old item.
          addOnce(found, find(name, "type:" + attribute(attrs, "type")));
        }
      }
    }

    /// A minimal JSON reader for the -ini JSON file: the keys of every object and their string values.
    struct Json
    {
      const std::string& t;
      size_t i = 0;
      std::vector<const Row*>& found;

      void ws() { while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i; }

      bool string(std::string& out)
      {
        if (i >= t.size() || t[i] != '"') return false;
        ++i;
        while (i < t.size() && t[i] != '"')
        {
          if (t[i] == '\\' && i + 1 < t.size())
          {
            const char c = t[++i];
            if (c == 'u' && i + 4 < t.size())
            {
              unsigned long cp = std::strtoul(t.substr(i + 1, 4).c_str(), nullptr, 16);
              i += 4;
              // a surrogate pair
              if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < t.size() && t[i + 1] == '\\' && t[i + 2] == 'u')
              {
                const unsigned long lo = std::strtoul(t.substr(i + 3, 4).c_str(), nullptr, 16);
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 6;
              }
              appendUtf8(out, cp);
            }
            else out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
            ++i;
          }
          else out += t[i++];
        }
        if (i >= t.size()) return false;
        ++i;
        return true;
      }

      /// A value; @p str receives it when it is a string; @p null whether it is null.
      bool value(std::string* str, bool* null)
      {
        ws();
        if (i >= t.size()) return false;
        if (t[i] == '{') return object();
        if (t[i] == '[')
        {
          ++i;
          ws();
          if (i < t.size() && t[i] == ']') { ++i; return true; }
          for (;;)
          {
            if (!value(nullptr, nullptr)) return false;
            ws();
            if (i < t.size() && t[i] == ',') { ++i; continue; }
            if (i < t.size() && t[i] == ']') { ++i; return true; }
            return false;
          }
        }
        if (t[i] == '"')
        {
          std::string s;
          if (!string(s)) return false;
          if (str) *str = s;
          return true;
        }
        const size_t k = i;
        while (i < t.size() && t[i] != ',' && t[i] != '}' && t[i] != ']' && !std::isspace(static_cast<unsigned char>(t[i])))
          ++i;
        if (null) *null = t.compare(k, i - k, "null") == 0;
        return i > k;
      }

      int depth = 0;

      bool object()
      {
        ++depth;
        ++i;  // '{'
        ws();
        if (i < t.size() && t[i] == '}') { ++i; --depth; return true; }
        for (;;)
        {
          ws();
          std::string key, str;
          bool null = false;
          if (!string(key)) return false;
          ws();
          if (i >= t.size() || t[i] != ':') return false;
          ++i;
          if (!value(&str, &null)) return false;
          // TOPPBase skips a null value without looking at its key. Only the top-level keys are
          // FASTag's options (ParamJSONFile reads an object or a key with "__" or ':' as a section, and
          // FASTag has none: such a key is refused by TOPPBase as it is).
          if (!null && depth == 1 && key.find(':') == std::string::npos && key.find("__") == std::string::npos)
          {
            addOnce(found, find(key));
            if (!str.empty()) addOnce(found, find(key, str));
          }
          ws();
          if (i < t.size() && t[i] == ',') { ++i; continue; }
          if (i < t.size() && t[i] == '}') { ++i; --depth; return true; }
          return false;
        }
      }
    };

    void scanJson(const std::string& text, std::vector<const Row*>& found)
    {
      Json j{text, 0, found};
      j.ws();
      if (j.i < text.size() && text[j.i] == '{') j.object();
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
    const bool type_row = r.value.compare(0, 5, "type:") == 0;
    std::string m = "-" + r.name +
                    (r.value.empty()                ? ""
                     : r.value == "type:flag"       ? " as a flag"
                     : type_row                     ? " as a single " + r.value.substr(5)
                                                    : " " + r.value) +
                    (where.empty() ? "" : " (" + where + ")") +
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
      // A "type:" row is about an INI item; on the command line the new type reads the old value.
      if (i + 1 < args.size() && !isOption(args[i + 1]) && args[i + 1].compare(0, 5, "type:") != 0)
        addOnce(found, find(name, args[i + 1]));
      // A former flag given as a flag (no value): its "type:flag" row (1.21: -shortlist_gapped).
      else if (i + 1 >= args.size() || isOption(args[i + 1]))
        addOnce(found, find(name, "type:flag"));
    }
    return found;
  }

  namespace
  {
    /// inIniFile(), and with @p ignored the items of an XML file at their old default that go with a warning
    /// (Row::ini_ignore_at_default); @p text receives the file as read (UTF-8 or single-byte: a UTF-16 file and a
    /// JSON file are never tolerated, so @p ignored stays empty for them).
    std::vector<const Row*> scanIni(const std::string& path, std::vector<Ignored>* ignored, std::string* text_out)
    {
      std::vector<const Row*> found;
      std::ifstream in(path, std::ios::binary);
      if (!in) return found;
      std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      // UTF-16 (a BOM, e.g. an INI saved as "Unicode" on Windows): the markup and the names are ASCII, so
      // dropping the zero byte of each code unit is enough to scan it.
      bool utf16 = false;
      if (text.size() >= 2 && ((text[0] == '\xFF' && text[1] == '\xFE') || (text[0] == '\xFE' && text[1] == '\xFF')))
      {
        const size_t lo = text[0] == '\xFF' ? 0 : 1;
        std::string narrow;
        for (size_t k = 2 + lo; k < text.size(); k += 2) narrow += text[k];
        text = narrow;
        utf16 = true;
      }
      const size_t first = text.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
      if (first != std::string::npos && text[first] == '{') scanJson(text, found);
      else scanXml(text, found, utf16 ? nullptr : ignored);
      if (text_out) *text_out = text;
      return found;
    }
  } // namespace

  std::vector<const Row*> inIniFile(const std::string& path) { return scanIni(path, nullptr, nullptr); }

  bool check(const std::vector<std::string>& args, std::vector<std::string>& messages)
  {
    messages.clear();
    for (const Row* r : inArgs(args)) messages.push_back(message(*r, ""));
    std::string ini;
    for (size_t i = 0; i + 1 < args.size(); ++i)
      if (args[i] == "-ini" || args[i] == "--ini") ini = args[i + 1];
    if (!ini.empty())
      for (const Row* r : inIniFile(ini)) messages.push_back(message(*r, "in " + ini));
    return !messages.empty();
  }

  bool check(const std::vector<std::string>& args, std::vector<std::string>& messages,
             std::vector<std::string>& warnings, std::string& filtered_ini)
  {
    messages.clear();
    warnings.clear();
    filtered_ini.clear();
    for (const Row* r : inArgs(args)) messages.push_back(message(*r, ""));
    // TOPPBase reads the last -ini given.
    std::string ini;
    for (size_t i = 0; i + 1 < args.size(); ++i)
      if (args[i] == "-ini" || args[i] == "--ini") ini = args[i + 1];
    if (ini.empty()) return !messages.empty();
    std::vector<Ignored> ignored;
    std::string text;
    for (const Row* r : scanIni(ini, &ignored, &text)) messages.push_back(message(*r, "in " + ini));
    for (const Ignored& g : ignored)
      warnings.push_back("-" + g.row->name + " is removed in " + g.row->removed_in + ": " + g.row->reason + "; " +
                         (g.row->replacement.empty() ? "no replacement" : "use " + g.row->replacement) +
                         " (ignored in " + ini + ", which holds its old default " + g.row->old_default + ")");
    // Only when the run goes on: the file without the ignored items, each with the indentation before it.
    if (messages.empty() && !ignored.empty())
    {
      size_t from = 0;
      for (const Ignored& g : ignored)
      {
        size_t b = g.begin;
        while (b > from && (text[b - 1] == ' ' || text[b - 1] == '\t')) --b;
        size_t e = g.end;
        if (e < text.size() && text[e] == '\r') ++e;
        if (e < text.size() && text[e] == '\n') ++e;
        filtered_ini.append(text, from, b - from);
        from = e;
      }
      filtered_ini.append(text, from, std::string::npos);
    }
    return !messages.empty();
  }
}
