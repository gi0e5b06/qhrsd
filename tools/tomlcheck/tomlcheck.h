// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TOMLCHECK_H
#define TOMLCHECK_H

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

namespace osange
{
namespace toml
{
class QTomlParseError;
}  // namespace toml
}  // namespace osange

// Compliance checker for the parser: validates TOML inputs without producing
// any output. Used to run conformance batteries (e.g. toml-test): a valid
// document must exit successfully, an invalid one must fail.
class TomlCheck
{
  public:
    enum class Status
    {
        Valid,    // every input parsed
        Invalid,  // at least one input is not valid TOML (syntax error)
        IoError   // an input could not be read
    };

    struct Report
    {
        QString file;        // input path, or "<stdin>"
        int     line   = 0;  // 1-based; 0 when unknown
        int     column = 0;  // 1-based; 0 when unknown
        QString message;
    };

    // Checks each input ('-' means stdin; an empty list means stdin too).
    // Returns Valid when every input parses; otherwise *first (when given)
    // describes the first failing input.
    static Status check(const QStringList& paths, Report* first = nullptr);
};

#endif  // TOMLCHECK_H
