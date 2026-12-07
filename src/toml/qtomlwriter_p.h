// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLWRITER_P_H
#define QTOMLWRITER_P_H

#include "qtomlobject.h"
#include "qtomlvalue.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qstring.h>

namespace osange
{
namespace toml
{

class QTomlWriter
{
  public:
    // UTF-8 byte writers (QTomlDocument::toUtf8 uses them directly,
    // without a UTF-16 detour). sortKeys sorts the entries of every
    // table, inline tables included (QString/UTF-16 order, like the
    // JSON writer); sub-table headers keep the document order. The
    // default (false) writes the document's insertion order.
    static QByteArray writeBytes(const QTomlObject& table,
                                 bool               sortKeys = false);
    static QByteArray writeValueBytes(const QTomlValue& value,
                                      bool              sortKeys = false);

    // QString convenience wrappers
    static QString write(const QTomlObject& table, bool sortKeys = false);
    static QString writeValue(const QTomlValue& value, bool sortKeys = false);
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLWRITER_P_H
