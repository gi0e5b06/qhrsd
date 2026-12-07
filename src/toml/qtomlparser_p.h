// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLPARSER_P_H
#define QTOMLPARSER_P_H

#include "qtomlobject.h"
#include "qtomlparseerror.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qstring.h>

namespace osange
{
namespace toml
{

class QTomlParser
{
  public:
    static QTomlObject parse(QStringView toml, QTomlParseError* error);

    // A single standalone TOML value (no key, no '='). Surrounding spaces
    // and tabs are allowed; anything else after the value is
    // TrailingGarbage. Returns Undefined on error.
    static QTomlValue parseValueText(QStringView      toml,
                                     QTomlParseError* error);

    // Byte entry points: the parser reads UTF-8 directly (no QString
    // decode). Error offsets are byte offsets in the given view.
    static QTomlObject parseBytes(QByteArrayView   toml,
                                  QTomlParseError* error);
    static QTomlValue  parseValueBytes(QByteArrayView   toml,
                                       QTomlParseError* error);
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLPARSER_P_H
