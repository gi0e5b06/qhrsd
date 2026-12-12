// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef OSANGE_QJSONVALUE_H
#define OSANGE_QJSONVALUE_H

#include "qjsondocument.h"
#include "qjsonglobal.h"
#include "qjsonparseerror.h"

#include <QtCore/qbytearray.h>
#include <QtCore/qcompare.h>
#include <QtCore/qshareddata.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringview.h>
#include <QtCore/qutf8stringview.h>
#include <QtCore/qvariant.h>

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

// A JSON value, mirroring Qt's QJsonValue (same type numbering, same
// API shape) with the deliberate divergences of the QToml family:
//
//   - Type::Integer (0x10) distinguishes JSON numbers written without
//     fraction or exponent; isNumber() covers Integer and Double;
//   - toStringView() returns a QUtf8StringView over the raw UTF-8
//     bytes (Qt returns a QAnyStringView); valid while this value (or
//     a copy) is alive and unmodified;
//   - there is no QJsonValueConstRef: references are QJsonValueRef;
//   - object entries keep insertion order (Qt sorts keys).
class Q_JSON_EXPORT QJsonValue
{
  public:
    enum Type
    {
        Null      = 0x0,
        Bool      = 0x1,
        Double    = 0x2,
        String    = 0x3,
        Array     = 0x4,
        Object    = 0x5,
        Integer   = 0x10,  // our addition, mirrors QTomlValue::Integer
        Undefined = 0x80
    };

    using JsonFormat = QJsonDocument::JsonFormat;

    QJsonValue(Type type = Null);
    QJsonValue(bool b);
    QJsonValue(double n);
    QJsonValue(int n);
    QJsonValue(qint64 v);
    QJsonValue(const QString& s);
    QJsonValue(QLatin1StringView s);
#ifndef QT_NO_CAST_FROM_ASCII
    QJsonValue(const char* s) : QJsonValue(QString::fromUtf8(s))
    {
    }
#endif
    QJsonValue(const QJsonArray& a);
    QJsonValue(const QJsonObject& o);
    ~QJsonValue();

    QJsonValue(const QJsonValue& other) noexcept;
    QJsonValue& operator=(const QJsonValue& other) noexcept;

    void swap(QJsonValue& other) noexcept
    {
        qSwap(t, other.t);
        qSwap(n, other.n);
        qSwap(d, other.d);
        qSwap(o, other.o);
    }

    static QJsonValue fromVariant(const QVariant& variant);
    QVariant          toVariant() const;

    // Parses one standalone JSON value (object, array or scalar).
    static QJsonValue fromJson(QByteArrayView   json,
                               QJsonParseError* error = nullptr);

    // The defaults reproduce QJsonDocument::toJson byte for byte (sorted
    // keys, 4-space indent). sortKeys = false keeps the insertion order.
    QByteArray toJson(JsonFormat format      = JsonFormat::Indented,
                      int        indentWidth = 4,
                      bool       sortKeys    = true) const;

    Type type() const;

    // Where this value comes from: osange::hrsd::OriginUnknown (0, built
    // by hand), OriginToml (1) or OriginJson (2). Copied from the
    // originating container on materialization.
    quint8 origin() const
    {
        return o;
    }
    bool isNull() const
    {
        return type() == Null;
    }
    bool isBool() const
    {
        return type() == Bool;
    }
    bool isDouble() const
    {
        return type() == Double;
    }
    bool isString() const
    {
        return type() == String;
    }
    bool isArray() const
    {
        return type() == Array;
    }
    bool isObject() const
    {
        return type() == Object;
    }
    bool isUndefined() const
    {
        return type() == Undefined;
    }
    bool isInteger() const
    {
        return type() == Integer;
    }
    bool isNumber() const
    {
        return type() == Double || type() == Integer;
    }

    bool            toBool(bool defaultValue = false) const;
    int             toInt(int defaultValue = 0) const;
    qint64          toInteger(qint64 defaultValue = 0) const;
    double          toDouble(double defaultValue = 0) const;
    QString         toString() const;
    QString         toString(const QString& defaultValue) const;
    QUtf8StringView toStringView(QUtf8StringView defaultValue = {}) const;
    QJsonArray      toArray() const;
    QJsonArray      toArray(const QJsonArray& defaultValue) const;
    QJsonObject     toObject() const;
    QJsonObject     toObject(const QJsonObject& defaultValue) const;

    const QJsonValue operator[](const QString& key) const;
    const QJsonValue operator[](QStringView key) const;
    const QJsonValue operator[](qsizetype i) const;

  private:
    friend class osange::hrsd::QHrsdContainer;
    friend class QJsonValueRef;
    friend bool valueEquals(const QJsonValue& lhs, const QJsonValue& rhs);

    // avoid implicit conversions from pointers to bool
    QJsonValue(const void*) = delete;

    quint64 n = 0;  // binary payload of the scalars (bool/qint64/double)
    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer>
            d;  // strings/containers
    Type    t = Null;
    quint8  o = 0;  // origin
};

// Writable reference to one element of an array or of an object (the
// value slot of a key/value pair). Mirrors Qt's QJsonValueRef (without
// QJsonValueConstRef). Invalidated by any structural change of the
// owning container; a reference obtained through another reference
// assumes the child container is not shared.
class Q_JSON_EXPORT QJsonValueRef
{
  public:
    // Nested ref into a container slot (QJsonValueRef::operator[]).
    QJsonValueRef(osange::hrsd::QHrsdContainer* container, qsizetype index) :
          m_container(container), m_index(index)
    {
    }
    // Owner-bound refs, as in Qt 6: a write detaches the owner first, so
    // copies taken after the ref was made are never modified.
    QJsonValueRef(QJsonArray* array, qsizetype index) :
          m_array(array), m_index(index)
    {
    }
    QJsonValueRef(QJsonObject* object, qsizetype index) :
          m_object(object), m_index(index)
    {
    }

                   operator QJsonValue() const;
    QJsonValueRef& operator=(const QJsonValue& value);
    QJsonValueRef& operator=(const QJsonValueRef& other)
    {
        return *this = QJsonValue(other);
    }

    QJsonValue::Type type() const
    {
        return QJsonValue(*this).type();
    }
    bool isNull() const
    {
        return type() == QJsonValue::Null;
    }
    bool isBool() const
    {
        return type() == QJsonValue::Bool;
    }
    bool isDouble() const
    {
        return type() == QJsonValue::Double;
    }
    bool isString() const
    {
        return type() == QJsonValue::String;
    }
    bool isArray() const
    {
        return type() == QJsonValue::Array;
    }
    bool isObject() const
    {
        return type() == QJsonValue::Object;
    }
    bool isUndefined() const
    {
        return type() == QJsonValue::Undefined;
    }
    bool isInteger() const
    {
        return type() == QJsonValue::Integer;
    }
    bool isNumber() const
    {
        return type() == QJsonValue::Double || type() == QJsonValue::Integer;
    }

    bool        toBool(bool defaultValue = false) const;
    int         toInt(int defaultValue = 0) const;
    qint64      toInteger(qint64 defaultValue = 0) const;
    double      toDouble(double defaultValue = 0) const;
    QString     toString(const QString& defaultValue = QString()) const;
    QJsonArray  toArray() const;
    QJsonArray  toArray(const QJsonArray& defaultValue) const;
    QJsonObject toObject() const;
    QJsonObject toObject(const QJsonObject& defaultValue) const;

    // Nested element access: a missing object key is inserted (null).
    QJsonValueRef operator[](QStringView key);
    QJsonValueRef operator[](qsizetype i);

    bool operator==(const QJsonValue& other) const;
    bool operator!=(const QJsonValue& other) const;

  private:
    const osange::hrsd::QHrsdContainer* readContainer() const;
    osange::hrsd::QHrsdContainer*       writableContainer() const;

    osange::hrsd::QHrsdContainer* m_container = nullptr;
    QJsonArray*                   m_array     = nullptr;
    QJsonObject*                  m_object    = nullptr;
    qsizetype                     m_index     = 0;
};

// Deep compare (numeric cross-type Integer/Double), qjsonvalue.cpp.
Q_JSON_EXPORT bool valueEquals(const QJsonValue& lhs, const QJsonValue& rhs);

inline bool operator==(const QJsonValue& lhs, const QJsonValue& rhs)
{
    return valueEquals(lhs, rhs);
}

inline bool operator!=(const QJsonValue& lhs, const QJsonValue& rhs)
{
    return !valueEquals(lhs, rhs);
}

inline bool QJsonValueRef::operator==(const QJsonValue& other) const
{
    return QJsonValue(*this) == other;
}

inline bool QJsonValueRef::operator!=(const QJsonValue& other) const
{
    return !(*this == other);
}

}  // namespace json
}  // namespace osange

#endif  // OSANGE_QJSONVALUE_H
