// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QJSONREADER_P_H
#define QJSONREADER_P_H

#include "qjsonvalue.h"

namespace osange
{
namespace json
{
namespace QJsonReaderPrivate
{

// Parses one JSON value (object, array or scalar) from utf8. Fills
// error (NoError and offset 0 on success). Returns the parsed value
// (Undefined on error).
QJsonValue parse(QByteArrayView utf8, QJsonParseError* error);

}  // namespace QJsonReaderPrivate
}  // namespace json
}  // namespace osange

#endif  // QJSONREADER_P_H
