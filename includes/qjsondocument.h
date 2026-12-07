// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef OSANGE_QJSONDOCUMENT_H
#define OSANGE_QJSONDOCUMENT_H

#include "qjsonglobal.h"
#include "qjsonparseerror.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qshareddata.h>
#include <QtCore/qstringview.h>
#include <QtCore/qvariant.h>

#include <utility>

namespace osange
{
namespace hrsd
{
class QHrsdContainer;
}
}  // namespace osange

namespace osange
{
namespace json
{

class QJsonArray;
class QJsonObject;
class QJsonValue;

// A JSON document: one root value (object, array or bare scalar — Qt
// also accepts bare scalars; object()/array() stay empty for them).
// Mirrors Qt's QJsonDocument; the divergences are listed in qjsonvalue.h.
class Q_JSON_EXPORT QJsonDocument
{
  public:
    enum JsonFormat
    {
        Indented,
        Compact
    };

    QJsonDocument();
    explicit QJsonDocument(const QJsonObject& object);
    explicit QJsonDocument(const QJsonArray& array);
    ~QJsonDocument();

    QJsonDocument(const QJsonDocument& other);
    QJsonDocument& operator=(const QJsonDocument& other);

    void swap(QJsonDocument& other) noexcept
    {
        qSwap(d, other.d);
    }

    static QJsonDocument fromVariant(const QVariant& variant);
    QVariant             toVariant() const;

    // Parses a JSON document; trailing whitespace is allowed, anything
    // else sets GarbageAtEnd.
    static QJsonDocument fromJson(const QByteArray& json,
                                  QJsonParseError*  error = nullptr);

    // Defaults reproduce Qt's QJsonDocument::toJson byte for byte
    // (sorted keys, 4-space indent). sortKeys = false keeps the
    // object's insertion order; indentWidth applies to Indented only.
    QByteArray toJson(JsonFormat format      = Indented,
                      int        indentWidth = 4,
                      bool       sortKeys    = true) const;

    bool isEmpty() const;
    bool isArray() const;
    bool isObject() const;
    bool isNull() const;

    QJsonObject object() const;
    QJsonArray  array() const;

    void setObject(const QJsonObject& object);
    void setArray(const QJsonArray& array);

    const QJsonValue operator[](const QString& key) const;
    const QJsonValue operator[](QStringView key) const;
    const QJsonValue operator[](qsizetype i) const;

  private:
    friend class QJsonValue;
    friend class osange::hrsd::QHrsdContainer;  // engine access (ofDocument)
    friend bool documentEquals(const QJsonDocument& lhs,
                               const QJsonDocument& rhs);

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer>
            d;  // element 0 = root
};

// Defined in qjsondocument.cpp (needs the complete QJsonValue).
Q_JSON_EXPORT bool documentEquals(const QJsonDocument& lhs,
                                  const QJsonDocument& rhs);

inline bool operator==(const QJsonDocument& a, const QJsonDocument& b)
{
    return documentEquals(a, b);
}

inline bool operator!=(const QJsonDocument& a, const QJsonDocument& b)
{
    return !(a == b);
}

}  // namespace json
}  // namespace osange

#endif  // OSANGE_QJSONDOCUMENT_H
