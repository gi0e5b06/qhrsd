// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLPARSEERROR_H
#define QTOMLPARSEERROR_H

#include "qtomlglobal.h"

#include <QtCore/qstring.h>

namespace osange
{
namespace toml
{

//! Describes a TOML parsing error, mirroring the API style of
//! QJsonParseError.
class Q_TOML_EXPORT QTomlParseError
{
  public:
    enum ParseError
    {
        NoError = 0,
        UnterminatedString,
        UnterminatedMultilineString,
        InvalidEscapeSequence,
        InvalidUnicodeScalar,
        ControlCharacterInString,
        UnterminatedArray,
        UnterminatedInlineTable,
        UnterminatedTableHeader,
        MissingKey,
        MissingKeyValueSeparator,
        MissingValue,
        InvalidValue,
        InvalidNumber,
        InvalidDate,
        DuplicateKey,
        TableRedefined,
        ArrayTableConflict,
        InlineTableExtension,
        TrailingGarbage,
        InvalidCharacter,
        InvalidUtf8,
        DeepNesting,
        // Mirrors QJsonParseError::DocumentTooLarge; unused so far (no
        // document size limit), kept for API parity.
        DocumentTooLarge,
        UnknownError
    };

    QTomlParseError();
    ParseError error;
    int        offset;

    QString errorString() const;
            operator bool() const;
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLPARSEERROR_H
