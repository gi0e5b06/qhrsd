// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TOMLVALIDATE_H
#define TOMLVALIDATE_H

#include "qjsondocument.h"

#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

namespace osange
{
namespace toml
{
class QTomlDocument;
}  // namespace toml
}  // namespace osange

// JSON Schema validation of TOML documents (draft 7 core subset, plus the
// 2019-09 spellings prefixItems/$defs where they coexist with the draft 7
// ones). The schema is plain JSON, loaded with osange::json::QJsonDocument.
//
// The TOML value tree is validated directly (not through the TOML→JSON
// conversion, which is all-or-nothing and rejects date/time values):
// TOML date/time values are validated as strings, as taplo does.
class TomlValidate
{
  public:
    struct Error
    {
        QString path;            // dotted instance path, e.g. server.ports[2]
        QString message;         // human-readable description
        bool    schema = false;  // schema error (not a violation); the
                                 // root schema must be an object, so nested
                                 // boolean schemas only
    };

    // Validates doc against schema; returns true when the document
    // conforms. Otherwise *errors (when given) lists every violation.
    // A malformed schema (invalid $ref, circular reference, wrongly typed
    // keyword) is reported as a single error with schema=true.
    static bool validate(const osange::toml::QTomlDocument& doc,
                         const osange::json::QJsonDocument& schema,
                         QList<TomlValidate::Error>*        errors = nullptr);

    // Converts a schema written as a TOML document into the equivalent
    // JSON schema. Allowed value types: tables, arrays, strings, booleans,
    // integers and floats; a date/time value or an integer beyond the
    // exact double range (|v| > 2^53) is rejected. Returns false and
    // *errorMessage (when given) on failure.
    static bool schemaFromToml(const osange::toml::QTomlDocument& toml,
                               osange::json::QJsonDocument*       out,
                               QString* errorMessage = nullptr);
};

#endif  // TOMLVALIDATE_H
