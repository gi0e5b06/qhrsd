// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonparseerror.h"

namespace osange
{
namespace json
{


QString QJsonParseError::errorString() const
{
    switch(error)
    {
        case NoError:
            return QStringLiteral("no error occurred");
        case UnterminatedObject:
            return QStringLiteral("unterminated object");
        case MissingNameSeparator:
            return QStringLiteral("missing name separator");
        case UnterminatedArray:
            return QStringLiteral("unterminated array");
        case MissingValueSeparator:
            return QStringLiteral("missing value separator");
        case IllegalValue:
            return QStringLiteral("illegal value");
        case TerminationByNumber:
            return QStringLiteral("invalid termination by number");
        case IllegalNumber:
            return QStringLiteral("illegal number");
        case IllegalEscapeSequence:
            return QStringLiteral("illegal escape sequence");
        case IllegalUTF8String:
            return QStringLiteral("invalid UTF8 string");
        case UnterminatedString:
            return QStringLiteral("unterminated string");
        case MissingObject:
            return QStringLiteral("object is missing after a comma");
        case DeepNesting:
            return QStringLiteral("too deeply nested document");
        case DocumentTooLarge:
            return QStringLiteral("too large document");
        case GarbageAtEnd:
            return QStringLiteral("garbage at the end of the document");
    }
    return QStringLiteral("unknown error");
}

}  // namespace json
}  // namespace osange
