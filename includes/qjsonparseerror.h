// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef OSANGE_QJSONPARSEERROR_H
#define OSANGE_QJSONPARSEERROR_H

#include "qjsonglobal.h"

#include <QtCore/qstring.h>

namespace osange
{
namespace json
{

// Error state of a JSON parse, mirroring Qt's QJsonParseError: same
// enum values, same errorString() texts. The offset is a byte offset
// into the input (Qt counts UTF-16 code units).
class Q_JSON_EXPORT QJsonParseError
{
  public:
    enum ParseError
    {
        NoError               = 0,
        UnterminatedObject    = 1,
        MissingNameSeparator  = 2,
        UnterminatedArray     = 3,
        MissingValueSeparator = 4,
        IllegalValue          = 5,
        TerminationByNumber   = 6,
        IllegalNumber         = 7,
        IllegalEscapeSequence = 8,
        IllegalUTF8String     = 9,
        UnterminatedString    = 10,
        MissingObject         = 11,
        DeepNesting           = 12,
        DocumentTooLarge      = 13,
        GarbageAtEnd          = 14
    };

    QString errorString() const;

    ParseError error  = NoError;
    qsizetype  offset = 0;
};

inline bool operator==(const QJsonParseError& a, const QJsonParseError& b)
{
    return a.error == b.error && a.offset == b.offset;
}

inline bool operator!=(const QJsonParseError& a, const QJsonParseError& b)
{
    return !(a == b);
}

}  // namespace json
}  // namespace osange

#endif  // OSANGE_QJSONPARSEERROR_H
