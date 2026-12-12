// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QTOMLVALUE_H
#define QTOMLVALUE_H

#include "qtomlglobal.h"

#include <QtCore/qanystringview.h>
#include <QtCore/qcomparehelpers.h>
#include <QtCore/qdatetime.h>
#include <QtCore/qshareddata.h>
#include <QtCore/qstring.h>
#include <QtCore/qvariant.h>

namespace osange
{
namespace hrsd
{
class QHrsdContainer;
}
namespace toml
{

class QTomlArray;
class QTomlParseError;
class QTomlObject;
class QTomlValueRef;

//! A single TOML value, mirroring the API style of QJsonValue.
//!
//! Storage mirrors QCborValue: 24 bytes { container pointer, payload,
//! type }. Scalars (Boolean, Integer, Float, Undefined) live entirely in
//! the payload, without allocation; strings, dates, arrays and objects
//! reference a shared QHrsdContainer (copies are reference-counted, and
//! the underlying representation is the compact slot/byteData engine of
//! qhrsdcontainer_p.h).
class Q_TOML_EXPORT QTomlValue
{
  public:
    // Value types. Values below 0x10 mirror QJsonValue's Type (with TOML's
    // own Integer at 0x10); dates occupy 0x21..0x24; 0x80 is a sentinel
    // never held by a value, kept out of the low zero-initialized range.
    enum Type
    {
        Undefined      = 0x80,
        Boolean        = 0x1,
        Float          = 0x2,
        String         = 0x3,
        Array          = 0x4,
        Object         = 0x5,
        Integer        = 0x10,
        OffsetDateTime = 0x21,
        LocalDateTime  = 0x22,
        LocalDate      = 0x23,
        LocalTime      = 0x24
    };

    // Undefined (the default) builds the sentinel value: no container,
    // no payload; isUndefined() is true.
    QTomlValue(Type type = Undefined);
    QTomlValue(bool boolean);
    QTomlValue(qint64 integer);
    QTomlValue(int integer);
    QTomlValue(double real);
    QTomlValue(const QString& string);
    QTomlValue(const char16_t* string);
#ifndef QT_NO_CAST_FROM_ASCII
    // UTF-8 text (without it, a narrow literal would convert to bool)
    QTomlValue(const char* string) : QTomlValue(QString::fromUtf8(string))
    {
    }
#endif
    // avoid implicit conversions from pointers to bool
    QTomlValue(const void*) = delete;
    QTomlValue(const QTomlArray& array);
    QTomlValue(const QTomlObject& table);

    QTomlValue(const QTomlValue& other);
    QTomlValue& operator=(const QTomlValue& other);
    ~QTomlValue();

    static QTomlValue fromOffsetDateTime(const QDateTime& dateTime);
    static QTomlValue fromLocalDateTime(const QDateTime& dateTime);
    static QTomlValue fromDate(const QDate& date);
    static QTomlValue fromTime(const QTime& time);

    // Internal bridge for the parser: builds a date/time value from canonical
    // text
    static QTomlValue raw(Type type, const QString& canonicalText);

    // Internal: canonical text of a date/time value, as parsed or built
    QString rawText() const;

    Type type() const;
    bool isUndefined() const;
    // TOML has no null value: QJsonValue::isNull has no equivalent here
    // (isUndefined covers the absent/invalid case).
    bool isNull() const = delete;
    bool isBoolean() const;
    bool isInteger() const;
    bool isDouble() const;
    bool isString() const;
    bool isOffsetDateTime() const;
    bool isLocalDateTime() const;
    bool isLocalDate() const;
    bool isLocalTime() const;
    bool isArray() const;
    bool isObject() const;

    bool toBool(bool defaultValue = false) const;
    // Mirrors QJsonValue::toInt: an Integer that fits in int is returned
    // as is; a whole Float that fits too (Qt converts whole Doubles);
    // otherwise defaultValue.
    int     toInt(int defaultValue = 0) const;
    qint64  toInteger(qint64 defaultValue = 0) const;
    double  toDouble(double defaultValue = 0.0) const;
    QString toString(const QString& defaultValue = QString()) const;
    // Mirrors QJsonValue::toStringView (since 6.10): does not allocate;
    // the view is valid until the value is modified.
    QAnyStringView toStringView(QAnyStringView defaultValue = {}) const;
    QDateTime      toDateTime() const;
    QDate          toDate() const;
    QTime          toTime() const;
    QTomlArray     toArray() const;
    QTomlArray     toArray(const QTomlArray& defaultValue) const;
    QTomlObject    toObject() const;
    QTomlObject    toObject(const QTomlObject& defaultValue) const;

    // Mirrors QJsonValue::setArray / setObject.
    void setArray(const QTomlArray& array);
    void setObject(const QTomlObject& table);

    // Mirrors QJsonValue::operator[]: the element of the array at index, or
    // the member key of the table (Undefined if absent or wrong type).
    QTomlValue operator[](QStringView key) const;
    QTomlValue operator[](qsizetype index) const;

    // Mirrors QJsonValue::fromJson / toJson (Qt >= 6.9), at value level:
    // parses one standalone TOML value (surrounding spaces and tabs
    // allowed, anything else after it is TrailingGarbage) and serializes
    // this value (tables and arrays in inline form, like in an array).
    static QTomlValue fromToml(QStringView      text,
                               QTomlParseError* error = nullptr);
    QString           toToml() const;

    // Mirrors QJsonValue::toVariant: tables become QVariantMap (keys sorted
    // alphabetically: the insertion order is not representable in a
    // QVariant), arrays QVariantList, date/times QDate/QTime/QDateTime.
    // Undefined gives an invalid QVariant.
    QVariant toVariant() const;

    // Mirrors QJsonValue::fromVariant. An invalid or null QVariant gives
    // Undefined (TOML has no null), so do unknown variant types; QUrl and
    // QUuid become strings, like in Qt. Integer variants give TOML
    // integers, floating point variants floats (intentional divergence:
    // QJsonValue only has the Double numeric type). A QDateTime with a
    // local time spec gives a local date-time, with an offset or UTC an
    // offset date-time. Other intentional divergences: an infinite/NaN
    // float stays a float (TOML represents them; Qt gives null), and a
    // ULongLong beyond INT64_MAX becomes a float.
    static QTomlValue fromVariant(const QVariant& variant);

    void swap(QTomlValue& other) noexcept
    {
        qSwap(d, other.d);
        qSwap(n, other.n);
        qSwap(t, other.t);
        qSwap(o, other.o);
    }

    // Where this value comes from: osange::hrsd::OriginUnknown (0, built
    // by hand), OriginToml (1) or OriginJson (2). Copied from the
    // originating container on materialization.
    quint8 origin() const
    {
        return o;
    }

  private:
    // Mirrors QJsonValue: equality through hidden friends and the Qt
    // compare helpers (QJsonValue == QJsonValue, generated ==/!=).
    friend Q_TOML_EXPORT bool comparesEqual(const QTomlValue& lhs,
                                            const QTomlValue& rhs);
    Q_DECLARE_EQUALITY_COMPARABLE_NON_NOEXCEPT(QTomlValue)

    // Bridges to the container engine (defined in qtomlvalue.cpp, which
    // sees the QHrsdContainer internals).
    friend Q_TOML_EXPORT QTomlValue QTomlValueFromElement(
            const osange::hrsd::QHrsdContainer& container, qsizetype index);
    friend Q_TOML_EXPORT qsizetype QTomlValueAppendElement(
            osange::hrsd::QHrsdContainer& dest, const QTomlValue& value);
    friend class QTomlValueRef;
    friend class QTomlArray;
    friend class QTomlObject;
    friend class QTomlWriter;  // writes the container bytes directly
    friend class osange::hrsd::QHrsdContainer;
    friend class QTomlDocument;

    QExplicitlySharedDataPointer<osange::hrsd::QHrsdContainer> d;
    quint64                                                    n = 0;
    quint8                                                     t = Undefined;
    quint8 o = 0;  // origin
};

// Mirrors QJsonValueRef: a proxy pointing back to the owning container
// handle (writes detach through it, preserving value semantics). The
// proxy is invalidated by any structural change of the container, like
// in Qt.
class Q_TOML_EXPORT QTomlValueRef
{
  public:
    QTomlValueRef(const QTomlValueRef& other) = default;
                   operator QTomlValue() const;
    QTomlValueRef& operator=(const QTomlValue& value);
    QTomlValueRef& operator=(const QTomlValueRef& other)
    {
        return operator=(QTomlValue(other));
    }

    // Read API, forwarded to the value (mirrors QJsonValueRef).
    QTomlValue::Type type() const;
    bool             isUndefined() const;
    bool             isBoolean() const;
    bool             isInteger() const;
    bool             isDouble() const;
    bool             isString() const;
    bool             isArray() const;
    bool             isObject() const;
    bool             toBool(bool defaultValue = false) const;
    int              toInt(int defaultValue = 0) const;
    qint64           toInteger(qint64 defaultValue = 0) const;
    double           toDouble(double defaultValue = 0.0) const;
    QString          toString(const QString& defaultValue = QString()) const;
    QTomlArray       toArray() const;
    QTomlObject      toObject() const;
    QDateTime        toDateTime() const;
    QDate            toDate() const;
    QTime            toTime() const;

  private:
    friend class QTomlArray;
    friend class QTomlObject;
    QTomlValueRef(class QTomlArray* array, qsizetype index);
    QTomlValueRef(class QTomlObject* object, qsizetype position);

    const osange::hrsd::QHrsdContainer* container() const;

    // Position bookkeeping for the iterators: they hold one proxy whose
    // position travels with ++/-- (the QJsonValueRef pattern); operator=
    // assigns the VALUE, so moving the proxy must not go through it.
    void rebind(const QTomlValueRef& other)
    {
        m_owner    = other.m_owner;
        m_pos      = other.m_pos;
        m_inObject = other.m_inObject;
    }
    void rebindPosition(qsizetype position)
    {
        m_pos = position;
    }

    void*     m_owner;  // the QTomlArray* / QTomlObject* the ref came from
    qsizetype m_pos;    // element position in the owner's container
    bool      m_inObject;
};

}  // namespace toml
}  // namespace osange
#endif  // QTOMLVALUE_H
