// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
//
// Removed option names and values (1.21): data/cli/removed-options.tsv,
// compiled in. TOPPBase refuses an unknown option or value with a generic
// message and has no hook before its parse, so FASTag's main() looks for the
// removed ones in argv and in the -ini file first and stops with exit code 6
// and a message that names the replacement. 1.21.3: a row marked ini_at_default
// "ignore" is only a warning for an XML -ini item at its old default.
#pragma once

#include <string>
#include <vector>

namespace FASTag::Removed
{
  /// One row of data/cli/removed-options.tsv.
  struct Row
  {
    std::string name;         ///< the option, without the dash
    std::string value;        ///< empty: the option itself; "type:<t>": an INI item of the old type; else a removed value
    std::string replacement;  ///< what to use instead; empty for none
    std::string removed_in;   ///< the release that removed it
    std::string reason;       ///< why
    std::string app;          ///< the app's mapping rule (not used by the CLI)
    std::string old_default;  ///< the default in the last release that had it (the CLI: ini_ignore_at_default)
    /// Column ini_at_default "ignore" (1.21.3, owner 2026-12-07): an item of an XML -ini file (INI or CTD) that holds
    /// old_default is ignored with a warning instead of stopping the run; any other value, the command line and a
    /// JSON -ini still stop it, and so do a UTF-16 file and an ITEM with an end tag (fail closed: only a
    /// self-closing item of a single-byte or UTF-8 file is cut from the copy main() gives TOPPBase).
    bool ini_ignore_at_default = false;
  };

  /**
    @brief The table, parsed once from the compiled-in TSV.
    @return Every row, in file order. A malformed table throws std::runtime_error.
  */
  const std::vector<Row>& table();

  /**
    @brief The row of option @p name (value empty) or of its value @p value.
    @param[in] name An option name without the dash.
    @param[in] value A value of that option, or empty to look up the option itself.
    @return The row, or nullptr.
  */
  const Row* find(const std::string& name, const std::string& value = std::string());

  /**
    @brief The message for @p r: "-x was removed in 1.21 (reason); use -y." or "...; no replacement."
    @param[in] r A row of the table.
    @param[in] where Where it was found ("" for the command line, else e.g. "in x.ini").
    @return The message, one line.
  */
  std::string message(const Row& r, const std::string& where);

  /**
    @brief The removed names and values on the command line.

    An option is "-name" or "--name" (TOPPBase's rule: a dash, or two, and a
    letter); its value, when the table has one for it, is the next word.

    @param[in] args argv without the program name.
    @return The rows found, each once, in the order found.
  */
  std::vector<const Row*> inArgs(const std::vector<std::string>& args);

  /**
    @brief The removed names and values in an -ini file (OpenMS INI or CTD XML, or JSON).

    XML: every ITEM and ITEMLIST in the sections TOPPBase reads for FASTag
    (FASTag:1 and its subsections, common, common:FASTag), by its name and,
    for a value row, its value attribute; entities decoded; comments, CDATA
    and declarations skipped. JSON: every key whose value is not null (the
    part after the last ':'), and a key's string value; escapes decoded.

    @param[in] path The file. An unreadable file finds nothing (TOPPBase reports it).
    @return The rows found, each once, in file order.
  */
  std::vector<const Row*> inIniFile(const std::string& path);

  /**
    @brief Checks argv and the -ini file named in it (the last one, as TOPPBase).
    @param[in] args argv without the program name.
    @param[out] messages One line per removed name or value found.
    @return Whether anything removed was found.
  */
  bool check(const std::vector<std::string>& args, std::vector<std::string>& messages);

  /**
    @brief As check(), and the items an XML -ini file may hold at their old default (Row::ini_ignore_at_default).
    @param[in] args argv without the program name.
    @param[out] messages One line per removed name or value that stops the run.
    @param[out] warnings One line per ignored -ini item.
    @param[out] filtered_ini When @p warnings is not empty and @p messages is: the -ini file's text without the
                ignored items (main() gives TOPPBase that copy: it refuses any name it does not know); else empty.
    @return Whether anything that stops the run was found.
  */
  bool check(const std::vector<std::string>& args, std::vector<std::string>& messages,
             std::vector<std::string>& warnings, std::string& filtered_ini);
}
