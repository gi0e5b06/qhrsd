// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlvalue.h"

#include "qhrsdcontainer_p.h"
#include "qtomlarray.h"
#include "qtomlobject.h"
#include "qtomlparser_p.h"
#include "qtomlwriter_p.h"

#include <QtCore/qtimezone.h>
#include <QtCore/qurl.h>
#include <QtCore/quuid.h>

#include <cstring>
#include <limits>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

// A standalone scalar keeps its payload in n (no allocation); a string,
// a date or a container references a shared hrsd::QHrsdContainer. Conversions
// to and from container slots live in hrsd::QHrsdContainer (valueFromElement
// / elementForValue).

static_assert(sizeof(QTomlValue) == 24);

static double realFromPayload(quint64 n)
{
    double real = 0.0;
    std::memcpy(&real, &n, sizeof(real));
    return real;
}

static quint64 realToPayload(double real)
{
    quint64 n = 0;
    std::memcpy(&n, &real, sizeof(n));
    return n;
}

QTomlValue::QTomlValue(const QTomlValue& other) = default;

QTomlValue& QTomlValue::operator=(const QTomlValue& other) = default;

QTomlValue::~QTomlValue() = default;

QTomlValue::QTomlValue(Type type)
{
    // Undefined is the default-constructed sentinel: no container, no
    // payload (TOML has no null; isUndefined() covers the absent case).
    t = quint8(type);
    switch(type)
    {
        case Array:
        case Object:
            d = new hrsd::QHrsdContainer;
            break;
        case String:
        case OffsetDateTime:
        case LocalDateTime:
        case LocalDate:
        case LocalTime:
            d = new hrsd::QHrsdContainer;
            d->appendRaw(type, "", 0);
            break;
        default:
            break;  // Undefined / scalars: no container needed
    }
}

QTomlValue::QTomlValue(bool boolean) : n(quint64(boolean)), t(Boolean)
{
}

QTomlValue::QTomlValue(qint64 integer) : n(quint64(integer)), t(Integer)
{
}

QTomlValue::QTomlValue(int integer) : QTomlValue(static_cast<qint64>(integer))
{
}

QTomlValue::QTomlValue(double real) : n(realToPayload(real)), t(Float)
{
}

QTomlValue::QTomlValue(const QString& string) : t(String)
{
    d                     = new hrsd::QHrsdContainer;
    const QByteArray utf8 = string.toUtf8();
    d->appendRaw(String, utf8.constData(), quint32(utf8.size()));
}

QTomlValue::QTomlValue(const char16_t* string) : QTomlValue(QString(string))
{
}

QTomlValue::QTomlValue(const QTomlArray& array) :
      d(array.m_container), t(Array), o(array.origin())
{
}

QTomlValue::QTomlValue(const QTomlObject& table) :
      d(table.m_container), t(Object), o(table.origin())
{
}

// Characters of a date/time text (TOML also allows t, z and a space
// separator): such a text can never inject TOML syntax.
static bool isDateTimeText(QStringView text)
{
    if(text.isEmpty())
        return false;
    for(const QChar c: text)
    {
        const char16_t u = c.unicode();
        if(!((u >= u'0' && u <= u'9') || u == u'-' || u == u':' || u == u'.'
             || u == u'+' || u == u'T' || u == u't' || u == u'Z' || u == u'z'
             || u == u' '))
            return false;
    }
    return true;
}

QTomlValue QTomlValue::raw(Type type, const QString& canonicalText)
{
    // Only strings and date/times carry raw text; anything else, or a
    // malformed date/time text, gives Undefined.
    switch(type)
    {
        case String:
            break;
        case OffsetDateTime:
        case LocalDateTime:
        case LocalDate:
        case LocalTime:
            if(!isDateTimeText(canonicalText))
                return QTomlValue();
            break;
        default:
            return QTomlValue();
    }
    QTomlValue       v(type);
    const QByteArray utf8 = canonicalText.toUtf8();
    v.d->setRawSlice(0, utf8.constData(), quint32(utf8.size()));
    return v;
}

QString QTomlValue::rawText() const
{
    if(!d)
        return QString();
    return QString::fromUtf8(d->rawView(d->elementAt(0)));
}

QTomlValue QTomlValue::fromOffsetDateTime(const QDateTime& dateTime)
{
    if(!dateTime.isValid())
        return QTomlValue();
    QString text = dateTime.toString(u"yyyy-MM-ddTHH:mm:ss.zzz"_s);
    if(dateTime.timeSpec() == Qt::UTC)
        text += u'Z';
    else
    {
        // Numeric "+HH:mm"/"-HH:mm" for any other spec, named zones
        // included (an abbreviation such as "UTC+01:30" is not TOML).
        const int total = dateTime.offsetFromUtc();
        const int abs   = qAbs(total);
        text += QStringLiteral("%1%2:%3")
                        .arg(total < 0 ? u'-' : u'+')
                        .arg(abs / 3600, 2, 10, QChar(u'0'))
                        .arg((abs % 3600) / 60, 2, 10, QChar(u'0'));
    }
    return raw(OffsetDateTime, text);
}

QTomlValue QTomlValue::fromLocalDateTime(const QDateTime& dateTime)
{
    if(!dateTime.isValid())
        return QTomlValue();
    return raw(LocalDateTime,
               dateTime.toString(u"yyyy-MM-ddTHH:mm:ss.zzz"_s));
}

QTomlValue QTomlValue::fromDate(const QDate& date)
{
    if(!date.isValid())
        return QTomlValue();
    return raw(LocalDate, date.toString(u"yyyy-MM-dd"_s));
}

QTomlValue QTomlValue::fromTime(const QTime& time)
{
    if(!time.isValid())
        return QTomlValue();
    return raw(LocalTime, time.toString(u"HH:mm:ss.zzz"_s));
}

QTomlValue::Type QTomlValue::type() const
{
    return Type(t);
}

bool QTomlValue::isUndefined() const
{
    return t == Undefined;
}

bool QTomlValue::isBoolean() const
{
    return type() == Boolean;
}

bool QTomlValue::isInteger() const
{
    return type() == Integer;
}

bool QTomlValue::isDouble() const
{
    return type() == Float;
}

bool QTomlValue::isString() const
{
    return type() == String;
}

bool QTomlValue::isOffsetDateTime() const
{
    return type() == OffsetDateTime;
}

bool QTomlValue::isLocalDateTime() const
{
    return type() == LocalDateTime;
}

bool QTomlValue::isLocalDate() const
{
    return type() == LocalDate;
}

bool QTomlValue::isLocalTime() const
{
    return type() == LocalTime;
}

bool QTomlValue::isArray() const
{
    return type() == Array;
}

bool QTomlValue::isObject() const
{
    return type() == Object;
}

bool QTomlValue::toBool(bool defaultValue) const
{
    return t == Boolean ? n != 0 : defaultValue;
}

qint64 QTomlValue::toInteger(qint64 defaultValue) const
{
    return t == Integer ? qint64(n) : defaultValue;
}

int QTomlValue::toInt(int defaultValue) const
{
    if(t == Integer)
    {
        const qint64 v = qint64(n);
        return v >= std::numeric_limits<int>::min()
                               && v <= std::numeric_limits<int>::max()
                       ? int(v)
                       : defaultValue;
    }
    if(t == Float)
    {
        const double v     = realFromPayload(n);
        const bool   whole = v >= std::numeric_limits<int>::min()
                           && v <= std::numeric_limits<int>::max()
                           && double(int(v)) == v;
        return whole ? int(v) : defaultValue;
    }
    return defaultValue;
}

double QTomlValue::toDouble(double defaultValue) const
{
    if(t == Float)
        return realFromPayload(n);
    if(t == Integer)
        return double(qint64(n));
    return defaultValue;
}

QString QTomlValue::toString(const QString& defaultValue) const
{
    return t == String && d ? d->toString(d->elementAt(0)) : defaultValue;
}

QAnyStringView QTomlValue::toStringView(QAnyStringView defaultValue) const
{
    // The view points into the shared byteData: valid until this value is
    // modified (QJsonValue::toStringView gives the same guarantee).
    if(t != String || !d)
        return defaultValue;
    const QByteArrayView raw = d->rawView(d->elementAt(0));
    return QAnyStringView(QUtf8StringView(raw.data(), raw.size()));
}

QDateTime QTomlValue::toDateTime() const
{
    if(!d)
        return QDateTime();
    if(t == OffsetDateTime || t == LocalDateTime)
        return d->toDateTime(d->elementAt(0));
    return QDateTime();
}

QDate QTomlValue::toDate() const
{
    if(!d)
        return QDate();
    if(t == LocalDate)
        return QDate::fromString(rawText(), u"yyyy-MM-dd"_s);
    if(t == OffsetDateTime || t == LocalDateTime)
        return toDateTime().date();
    return QDate();
}

QTime QTomlValue::toTime() const
{
    if(!d)
        return QTime();
    if(t == LocalTime)
    {
        const QString text = rawText();
        const QTime   time = QTime::fromString(text, u"HH:mm:ss.zzz"_s);
        if(time.isValid())
            return time;
        return QTime::fromString(text, u"HH:mm:ss"_s);  // no fraction
    }
    if(t == OffsetDateTime || t == LocalDateTime)
        return toDateTime().time();
    return QTime();
}

QTomlArray QTomlValue::toArray() const
{
    return t == Array && d ? QTomlArray(d) : QTomlArray();
}

QTomlArray QTomlValue::toArray(const QTomlArray& defaultValue) const
{
    return t == Array && d ? QTomlArray(d) : defaultValue;
}

QTomlObject QTomlValue::toObject() const
{
    return t == Object && d ? QTomlObject(d) : QTomlObject();
}

QTomlObject QTomlValue::toObject(const QTomlObject& defaultValue) const
{
    return t == Object && d ? QTomlObject(d) : defaultValue;
}

void QTomlValue::setArray(const QTomlArray& array)
{
    *this = QTomlValue(array);
}

void QTomlValue::setObject(const QTomlObject& table)
{
    *this = QTomlValue(table);
}

QTomlValue QTomlValue::operator[](QStringView key) const
{
    return toObject().value(key);
}

QTomlValue QTomlValue::operator[](qsizetype index) const
{
    return toArray().at(index);
}

QTomlValue QTomlValue::fromToml(QStringView text, QTomlParseError* error)
{
    return QTomlParser::parseValueText(text, error);
}

QString QTomlValue::toToml() const
{
    return QTomlWriter::writeValue(*this);
}

QVariant QTomlValue::toVariant() const
{
    switch(t)
    {
        case Boolean:
            return n != 0;
        case Integer:
            return QVariant::fromValue(qint64(n));
        case Float:
            return realFromPayload(n);
        case String:
            return toString();
        case OffsetDateTime:
        case LocalDateTime:
            return toDateTime();
        case LocalDate:
            return toDate();
        case LocalTime:
            return toTime();
        case Array:
        {
            QVariantList     list;
            const QTomlArray a = toArray();
            for(const QTomlValue& value: a)
                list.append(value.toVariant());
            return list;
        }
        case Object:
        {
            QVariantMap       map;
            const QTomlObject o = toObject();
            for(auto it = o.begin(); it != o.end(); ++it)
                map.insert(it.key(), it.value().toVariant());
            return map;
        }
        case Undefined:
            break;
    }
    return QVariant();
}

QTomlValue QTomlValue::fromVariant(const QVariant& variant)
{
    // Like QJsonValue::fromVariant: a null QVariant gives an undefined
    // value whatever the carried type (here Undefined, TOML has no null).
    if(variant.isNull())
        return QTomlValue();
    switch(variant.userType())
    {
        case QMetaType::Bool:
            return QTomlValue(variant.toBool());
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::Long:
        case QMetaType::LongLong:
            return QTomlValue(variant.toLongLong());
        case QMetaType::ULongLong:
        {
            const qulonglong value = variant.toULongLong();
            if(value <= qulonglong(std::numeric_limits<qint64>::max()))
                return QTomlValue(qint64(value));
            return QTomlValue(
                    double(value));  // beyond TOML integer range, like Qt
        }
        case QMetaType::Float:
        case QMetaType::Double:
            return QTomlValue(variant.toDouble());
        case QMetaType::QString:
            return QTomlValue(variant.toString());
        case QMetaType::QUrl:
            return QTomlValue(variant.toUrl().toString(
                    QUrl::FullyEncoded));  // like QJsonValue::fromVariant
        case QMetaType::QUuid:
            return QTomlValue(
                    variant.toUuid().toString(QUuid::WithoutBraces));
        case QMetaType::QDate:
            return QTomlValue::fromDate(variant.toDate());
        case QMetaType::QTime:
            return QTomlValue::fromTime(variant.toTime());
        case QMetaType::QDateTime:
        {
            const QDateTime dateTime = variant.toDateTime();
            if(dateTime.timeSpec() == Qt::LocalTime)
                return QTomlValue::fromLocalDateTime(dateTime);
            return QTomlValue::fromOffsetDateTime(dateTime);
        }
        case QMetaType::QVariantList:
        case QMetaType::QStringList:
        {
            QTomlArray array;
            for(const QVariant& item: variant.toList())
                array.append(QTomlValue::fromVariant(item));
            return QTomlValue(array);
        }
        case QMetaType::QVariantMap:
        {
            QTomlObject       table;
            const QVariantMap map = variant.toMap();
            for(auto it = map.begin(); it != map.end(); ++it)
                table.insert(it.key(), QTomlValue::fromVariant(it.value()));
            return QTomlValue(table);
        }
        case QMetaType::QVariantHash:
        {
            QTomlObject        table;
            const QVariantHash hash = variant.toHash();
            for(auto it = hash.begin(); it != hash.end(); ++it)
                table.insert(it.key(), QTomlValue::fromVariant(it.value()));
            return QTomlValue(table);
        }
        default:
            return QTomlValue();  // Undefined: no TOML equivalent
    }
}

// Fraction digits without their trailing zeros, and what follows them
// (the offset, which must match exactly).
static std::pair<QStringView, QStringView> splitFraction(QStringView text,
                                                         qsizetype   dot)
{
    qsizetype end = dot + 1;
    while(end < text.size() && text[end].isDigit())
        ++end;
    QStringView digits = text.sliced(dot + 1, end - dot - 1);
    while(digits.endsWith(u'0'))
        digits.chop(1);
    return {digits, text.sliced(end)};
}

static bool equalsDateTimeText(QStringView a, QStringView b)
{
    // Trailing zeroes in the fraction may differ between two equal instants
    const qsizetype dotA = a.indexOf(u'.');
    const qsizetype dotB = b.indexOf(u'.');
    if(dotA != dotB)
        return false;
    if(dotA < 0)
        return a == b;
    return a.first(dotA) == b.first(dotB)
           && splitFraction(a, dotA) == splitFraction(b, dotB);
}

bool comparesEqual(const QTomlValue& lhs, const QTomlValue& rhs)
{
    const QTomlValue::Type lt = lhs.type();
    if(lt != rhs.type())
        return false;
    switch(lt)
    {
        case QTomlValue::Boolean:
            return lhs.n == rhs.n;
        case QTomlValue::Integer:
            return lhs.n == rhs.n;
        case QTomlValue::Float:
        {
            // NaN compares equal to NaN for value identity; -0.0 == 0.0
            const double a = realFromPayload(lhs.n);
            const double b = realFromPayload(rhs.n);
            return (qIsNaN(a) && qIsNaN(b)) || a == b;
        }
        case QTomlValue::String:
        {
            // Byte comparison on the canonical UTF-8 form
            const QByteArrayView ra = lhs.d->rawView(lhs.d->elementAt(0));
            const QByteArrayView rb = rhs.d->rawView(rhs.d->elementAt(0));
            return ra == rb;
        }
        case QTomlValue::Array:
            return lhs.toArray() == rhs.toArray();
        case QTomlValue::Object:
            return lhs.toObject() == rhs.toObject();
        default:  // the four date/time types
        {
            if(equalsDateTimeText(lhs.rawText(), rhs.rawText()))
                return true;
            // Equal instants may be spelled differently: "Z" vs
            // "+00:00", fraction digits present or absent. Compare the
            // parsed forms before declaring two date/times unequal.
            if(lt == QTomlValue::OffsetDateTime
               || lt == QTomlValue::LocalDateTime)
            {
                const QDateTime a = lhs.toDateTime();
                const QDateTime b = rhs.toDateTime();
                return a.isValid() && b.isValid() && a == b;
            }
            if(lt == QTomlValue::LocalDate)
            {
                const QDate a = lhs.toDate();
                const QDate b = rhs.toDate();
                return a.isValid() && b.isValid() && a == b;
            }
            if(lt == QTomlValue::LocalTime)
            {
                const QTime a = lhs.toTime();
                const QTime b = rhs.toTime();
                return a.isValid() && b.isValid() && a == b;
            }
            return false;
        }
    }
}

// ---- bridges to the container engine --------------------------------

QTomlValue QTomlValueFromElement(const hrsd::QHrsdContainer& container,
                                 qsizetype                   index)
{
    return container.tomlValueFromElement(index);
}

qsizetype QTomlValueAppendElement(hrsd::QHrsdContainer& dest,
                                  const QTomlValue&     value)
{
    return dest.tomlAppendValue(value);
}

// ---- QTomlValueRef ---------------------------------------------------

QTomlValueRef::QTomlValueRef(QTomlArray* array, qsizetype index) :
      m_owner(array), m_pos(index), m_inObject(false)
{
}

QTomlValueRef::QTomlValueRef(QTomlObject* object, qsizetype position) :
      m_owner(object), m_pos(position), m_inObject(true)
{
}

const hrsd::QHrsdContainer* QTomlValueRef::container() const
{
    return m_inObject ? static_cast<const QTomlObject*>(m_owner)->container()
                      : static_cast<const QTomlArray*>(m_owner)->container();
}

QTomlValueRef::operator QTomlValue() const
{
    return container()->tomlValueFromElement(m_pos);
}

QTomlValueRef& QTomlValueRef::operator=(const QTomlValue& value)
{
    if(m_inObject)
    {
        auto& container
                = static_cast<QTomlObject*>(m_owner)->writableContainer();
        container.setElementAt(m_pos, container.tomlElementForValue(value));
    }
    else
    {
        auto& container
                = static_cast<QTomlArray*>(m_owner)->writableContainer();
        container.setElementAt(m_pos, container.tomlElementForValue(value));
    }
    return *this;
}

QTomlValue::Type QTomlValueRef::type() const
{
    return QTomlValue(*this).type();
}

bool QTomlValueRef::isUndefined() const
{
    return type() == QTomlValue::Undefined;
}

bool QTomlValueRef::isBoolean() const
{
    return type() == QTomlValue::Boolean;
}

bool QTomlValueRef::isInteger() const
{
    return type() == QTomlValue::Integer;
}

bool QTomlValueRef::isDouble() const
{
    return type() == QTomlValue::Float;
}

bool QTomlValueRef::isString() const
{
    return type() == QTomlValue::String;
}

bool QTomlValueRef::isArray() const
{
    return type() == QTomlValue::Array;
}

bool QTomlValueRef::isObject() const
{
    return type() == QTomlValue::Object;
}

bool QTomlValueRef::toBool(bool defaultValue) const
{
    return QTomlValue(*this).toBool(defaultValue);
}

int QTomlValueRef::toInt(int defaultValue) const
{
    return QTomlValue(*this).toInt(defaultValue);
}

qint64 QTomlValueRef::toInteger(qint64 defaultValue) const
{
    return QTomlValue(*this).toInteger(defaultValue);
}

double QTomlValueRef::toDouble(double defaultValue) const
{
    return QTomlValue(*this).toDouble(defaultValue);
}

QString QTomlValueRef::toString(const QString& defaultValue) const
{
    return QTomlValue(*this).toString(defaultValue);
}

QTomlArray QTomlValueRef::toArray() const
{
    return QTomlValue(*this).toArray();
}

QTomlObject QTomlValueRef::toObject() const
{
    return QTomlValue(*this).toObject();
}

QDateTime QTomlValueRef::toDateTime() const
{
    return QTomlValue(*this).toDateTime();
}

QDate QTomlValueRef::toDate() const
{
    return QTomlValue(*this).toDate();
}

QTime QTomlValueRef::toTime() const
{
    return QTomlValue(*this).toTime();
}

// ---- TOML bridges of the common container ----------------------------

}  // namespace toml

namespace hrsd
{

osange::toml::QTomlValue
        QHrsdContainer::tomlValueFromElement(qsizetype index) const
{
    const Element&           e = elementAt(index);
    osange::toml::QTomlValue result;
    result.t = e.t;
    result.o = m_origin;
    switch(e.type())
    {
        case osange::toml::QTomlValue::Boolean:
            result.n = quint64(toBoolean(e));
            return result;
        case osange::toml::QTomlValue::Integer:
            result.n = quint64(toInteger(e));
            return result;
        case osange::toml::QTomlValue::Float:
        {
            const double real = toFloat(e);
            std::memcpy(&result.n, &real, sizeof(real));
            return result;
        }
        case osange::toml::QTomlValue::String:
        case osange::toml::QTomlValue::OffsetDateTime:
        case osange::toml::QTomlValue::LocalDateTime:
        case osange::toml::QTomlValue::LocalDate:
        case osange::toml::QTomlValue::LocalTime:
        {
            result.d = sliceOf(e);
            return result;
        }
        case osange::toml::QTomlValue::Array:
        case osange::toml::QTomlValue::Object:
            result.d = m_children[e.w0];
            return result;
        case osange::toml::QTomlValue::Undefined:
            // The sentinel element: no container, no payload.
            return result;
        default:
            Q_ASSERT(false);
            break;
    }
    return result;
}

QHrsdContainer::Element QHrsdContainer::tomlElementForValue(
        const osange::toml::QTomlValue& value)
{
    Element element;
    element.t = value.t;
    switch(value.t)
    {
        case osange::toml::QTomlValue::Boolean:
        case osange::toml::QTomlValue::Integer:
        case osange::toml::QTomlValue::Float:
            // The payload is already the binary form: flag it cached, or
            // convert() would later read w0/w1 as a raw-text slice.
            setValue64(element, value.n);
            element.flags = QHrsdContainer::Cached;
            return element;
        case osange::toml::QTomlValue::String:
        case osange::toml::QTomlValue::OffsetDateTime:
        case osange::toml::QTomlValue::LocalDateTime:
        case osange::toml::QTomlValue::LocalDate:
        case osange::toml::QTomlValue::LocalTime:
        {
            const QHrsdContainer* src = value.d.constData();
            const QByteArrayView  raw = src->rawView(src->elementAt(0));
            element.w0
                    = quint32(appendBytes(raw.data(), quint32(raw.size())));
            element.w1 = quint32(raw.size());
            return element;
        }
        case osange::toml::QTomlValue::Array:
        case osange::toml::QTomlValue::Object:
            element.w0 = quint32(m_children.size());
            m_children.append(value.d);
            return element;
        case osange::toml::QTomlValue::Undefined:
            // No payload; the parser stores Undefined members.
            return element;
        default:
            Q_ASSERT(false);
            break;
    }
    return element;
}

qsizetype
        QHrsdContainer::tomlAppendValue(const osange::toml::QTomlValue& value)
{
    const qsizetype pos = m_elements.size();
    m_elements.push_back(tomlElementForValue(value));
    indexAppended(pos);
    ++QTomlParseStats::elements;
    return pos;
}

}  // namespace hrsd
}  // namespace osange
