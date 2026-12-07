// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TOMLJSONCONVERT_H
#define TOMLJSONCONVERT_H

#include "qtomlvalue.h"
#include "qjsonvalue.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qstring.h>

// Semantic conversions between TOML and JSON values. Both directions are
// all-or-nothing: they fail (returning false, *error set) when any part of
// the tree has no exact equivalent on the other side, so an output is only
// produced when it is semantically identical to the input.
class TomlJsonConvert
{
  public:
    // TOML -> JSON. Dates/times, non-finite floats and integers beyond
    // double precision have no JSON equivalent and fail.
    static bool tomlToJson(const osange::toml::QTomlValue& value,
                           osange::json::QJsonValue*       out,
                           QString*                        error);

    // TOML -> JSON text, written directly from the TOML tree (same
    // Indented layout as QJsonDocument::toJson by default, or the
    // single-line Compact layout when compact is set — no intermediate
    // QJsonValue representation). No trailing newline in either layout;
    // the caller adds it if wanted. Same failure rules.
    static bool tomlToJsonText(const osange::toml::QTomlValue& value,
                               QByteArray*                     out,
                               QString*                        error,
                               bool compact = false);

    // JSON -> TOML. null has no TOML equivalent and fails; integral
    // numbers become TOML integers, the others floats.
    static bool jsonToToml(const osange::json::QJsonValue& value,
                           osange::toml::QTomlValue*       out,
                           QString*                        error);

    // JSON document -> TOML, direct engine-to-engine conversion (the
    // mirror of tomlToJsonText): walks the JSON containers and fills the
    // TOML containers without QJsonValue/QTomlValue handles or QString
    // round trips; the TOML writer formats the output. Same semantics
    // and failure rules as the tree overload; a non-object root fails
    // (a TOML document is always a table).
    static bool jsonToToml(const osange::json::QJsonDocument& document,
                           osange::toml::QTomlValue*          out,
                           QString*                           error);
};

#endif  // TOMLJSONCONVERT_H
