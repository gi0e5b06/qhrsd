// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlparseerror.h"

namespace osange
{
namespace toml
{

using namespace Qt::StringLiterals;

QTomlParseError::QTomlParseError() : error(NoError), offset(-1)
{
}

QString QTomlParseError::errorString() const
{
    switch(error)
    {
        case NoError:
            return u"no error occurred"_s;
        case UnterminatedString:
            return u"unterminated string"_s;
        case UnterminatedMultilineString:
            return u"unterminated multi-line string"_s;
        case InvalidEscapeSequence:
            return u"invalid escape sequence in string"_s;
        case InvalidUnicodeScalar:
            return u"escaped character is not a Unicode scalar value"_s;
        case ControlCharacterInString:
            return u"control character not allowed in string"_s;
        case UnterminatedArray:
            return u"unterminated array"_s;
        case UnterminatedInlineTable:
            return u"unterminated inline table"_s;
        case UnterminatedTableHeader:
            return u"unterminated table header"_s;
        case MissingKey:
            return u"missing key name"_s;
        case MissingKeyValueSeparator:
            return u"expected '=' after key"_s;
        case MissingValue:
            return u"missing value after '='"_s;
        case InvalidValue:
            return u"invalid value"_s;
        case InvalidNumber:
            return u"invalid number"_s;
        case InvalidDate:
            return u"invalid date or time"_s;
        case DuplicateKey:
            return u"key defined more than once"_s;
        case TableRedefined:
            return u"table defined more than once"_s;
        case ArrayTableConflict:
            return u"conflicting definition of array of tables"_s;
        case InlineTableExtension:
            return u"cannot extend an inline table"_s;
        case TrailingGarbage:
            return u"unexpected content after value"_s;
        case InvalidCharacter:
            return u"invalid control character"_s;
        case InvalidUtf8:
            return u"invalid UTF-8 input"_s;
        case DeepNesting:
            return u"value nested too deeply"_s;
        case DocumentTooLarge:
            return u"document too large"_s;
        case UnknownError:
            break;
    }
    return u"unknown error"_s;
}

QTomlParseError::operator bool() const
{
    return error != NoError;
}

}  // namespace toml
}  // namespace osange