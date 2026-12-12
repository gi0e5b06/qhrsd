// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonvalue.h"

#include "qhrsdcontainer_p.h"
#include "qjsonarray.h"
#include "qjsonobject.h"
#include "qjsonreader_p.h"
#include "qjsonwriter_p.h"

#include <cstring>

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;

QJsonValue::QJsonValue(Type type) : t(type)
{
    // Like Qt: every type gets its empty value (false, 0, "", [], {}).
    switch(type)
    {
        case String:
        {
            auto* container = new hrsd::QHrsdContainer;
            container->appendRaw(String, "", 0);
            d = container;
            break;
        }
        case Array:
        case Object:
            d = new hrsd::QHrsdContainer;
            break;
        default:  // Null, Undefined and the scalars: no container
            break;
    }
}

QJsonValue::QJsonValue(bool b) : t(Bool)
{
    n = quint64(b);
}

QJsonValue::QJsonValue(double v) : t(Double)
{
    std::memcpy(&n, &v, sizeof(v));
}

QJsonValue::QJsonValue(int v) : t(Integer)
{
    n = quint64(v);
}

QJsonValue::QJsonValue(qint64 v) : t(Integer)
{
    n = quint64(v);
}

QJsonValue::QJsonValue(const QString& s) : t(String)
{
    auto* container = new hrsd::QHrsdContainer;
    container->appendRaw(String, s.toUtf8());
    d = container;
}

QJsonValue::QJsonValue(QLatin1StringView s) : t(String)
{
    auto* container = new hrsd::QHrsdContainer;
    container->appendRaw(String, QString(s).toUtf8());
    d = container;
}

QJsonValue::QJsonValue(const QJsonArray& a) : d(a.d), t(Array), o(a.origin())
{
}

QJsonValue::QJsonValue(const QJsonObject& o_) :
      d(o_.d), t(Object), o(o_.origin())
{
}

QJsonValue::~QJsonValue() = default;

QJsonValue::QJsonValue(const QJsonValue& other) noexcept = default;

QJsonValue& QJsonValue::operator=(const QJsonValue& other) noexcept = default;

QJsonValue::Type QJsonValue::type() const
{
    return t;
}

bool QJsonValue::toBool(bool defaultValue) const
{
    if(t == Bool)
        return n != 0;
    return defaultValue;
}

int QJsonValue::toInt(int defaultValue) const
{
    if(t == Integer)
    {
        const qint64 value = qint64(n);
        if(value == qint64(int(value)))
            return int(value);
        return defaultValue;
    }
    if(t == Double)
    {
        double real = 0.0;
        std::memcpy(&real, &n, sizeof(real));
        if(real >= -2147483648.0 && real <= 2147483647.0
           && real == qint64(real))
            return int(real);
    }
    return defaultValue;
}

qint64 QJsonValue::toInteger(qint64 defaultValue) const
{
    if(t == Integer)
        return qint64(n);
    if(t == Double)
    {
        double real = 0.0;
        std::memcpy(&real, &n, sizeof(real));
        if(real >= -9.2233720368547758e18 && real < 9.2233720368547758e18
           && real == qint64(real))
            return qint64(real);
    }
    return defaultValue;
}

double QJsonValue::toDouble(double defaultValue) const
{
    if(t == Double)
    {
        double real = 0.0;
        std::memcpy(&real, &n, sizeof(real));
        return real;
    }
    if(t == Integer)
        return double(qint64(n));
    return defaultValue;
}

QString QJsonValue::toString() const
{
    return toString(QString());
}

QString QJsonValue::toString(const QString& defaultValue) const
{
    if(t == String && d)
        return d->toString(d->elementAt(0));
    return defaultValue;
}

QUtf8StringView QJsonValue::toStringView(QUtf8StringView defaultValue) const
{
    if(t == String && d)
        return QUtf8StringView(d->rawView(d->elementAt(0)));
    return defaultValue;
}

QJsonArray QJsonValue::toArray() const
{
    return toArray(QJsonArray());
}

QJsonArray QJsonValue::toArray(const QJsonArray& defaultValue) const
{
    if(t == Array && d)
        return QJsonArray(d.constData());
    return defaultValue;
}

QJsonObject QJsonValue::toObject() const
{
    return toObject(QJsonObject());
}

QJsonObject QJsonValue::toObject(const QJsonObject& defaultValue) const
{
    if(t == Object && d)
        return QJsonObject(d.constData());
    return defaultValue;
}

const QJsonValue QJsonValue::operator[](const QString& key) const
{
    return operator[](QStringView(key));
}

const QJsonValue QJsonValue::operator[](QStringView key) const
{
    if(t == Object && d)
    {
        const hrsd::QHrsdContainer* child = d.constData();
        const qsizetype             pos   = child->findKey(key);
        if(pos >= 0)
            return child->jsonValueFromElement(pos + 1);
    }
    return QJsonValue(QJsonValue::Undefined);
}

const QJsonValue QJsonValue::operator[](qsizetype i) const
{
    if(t == Array && d)
    {
        const hrsd::QHrsdContainer* child = d.constData();
        if(i >= 0 && i < child->size())
            return child->jsonValueFromElement(i);
    }
    return QJsonValue(QJsonValue::Undefined);
}

QJsonValue QJsonValue::fromJson(QByteArrayView json, QJsonParseError* error)
{
    return QJsonReaderPrivate::parse(json, error);
}

QByteArray QJsonValue::toJson(JsonFormat format,
                              int        indentWidth,
                              bool       sortKeys) const
{
    const QJsonWriterPrivate::WriteOptions options{format, indentWidth,
                                                   sortKeys};
    // Container values: d IS the array/object container itself. Like
    // Qt, an Indented container value terminates with a newline (the
    // value is serialized like a one-value document).
    if(t == Array && d)
    {
        QByteArray out = QJsonWriterPrivate::writeElements(d.constData(),
                                                           false, options);
        if(format == JsonFormat::Indented)
            out.append('\n');
        return out;
    }
    if(t == Object && d)
    {
        QByteArray out = QJsonWriterPrivate::writeElements(d.constData(),
                                                           true, options);
        if(format == JsonFormat::Indented)
            out.append('\n');
        return out;
    }
    if(d)  // string: d holds the raw slice in element 0
        return QJsonWriterPrivate::write(d.constData(), d->elementAt(0),
                                         options);
    // Inline scalar (or Undefined): copy the payload into the element.
    hrsd::QHrsdContainer::Element element;
    element.t     = quint8(t);
    element.flags = hrsd::QHrsdContainer::Cached;
    element.w0    = quint32(n);
    element.w1    = quint32(n >> 32);
    return QJsonWriterPrivate::write(nullptr, element, options);
}

// ---- variant bridge --------------------------------------------------

QVariant QJsonValue::toVariant() const
{
    switch(t)
    {
        case Bool:
            return n != 0;
        case Integer:
            return QVariant::fromValue(qint64(n));
        case Double:
        {
            double real = 0.0;
            std::memcpy(&real, &n, sizeof(real));
            return real;
        }
        case String:
            return toString();
        case Array:
            return toArray().toVariantList();
        case Object:
            return toObject().toVariantMap();
        case Null:
        case Undefined:
            break;
    }
    return {};
}

QJsonValue QJsonValue::fromVariant(const QVariant& variant)
{
    switch(variant.metaType().id())
    {
        case QMetaType::Bool:
            return QJsonValue(variant.toBool());
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::Long:
        case QMetaType::LongLong:
        case QMetaType::Short:
        case QMetaType::UShort:
        case QMetaType::ULong:
        case QMetaType::ULongLong:
            return QJsonValue(qint64(variant.toLongLong()));
        case QMetaType::Float:
        case QMetaType::Double:
            return QJsonValue(variant.toDouble());
        case QMetaType::QString:
            return QJsonValue(variant.toString());
        case QMetaType::QStringList:
        case QMetaType::QVariantList:
        {
            QJsonArray         array;
            const QVariantList list = variant.toList();
            for(const QVariant& item: list)
                array.append(QJsonValue::fromVariant(item));
            return QJsonValue(array);
        }
        case QMetaType::QVariantMap:
        case QMetaType::QVariantHash:
        {
            QJsonObject       object;
            const QVariantMap map = variant.toMap();
            for(auto it = map.cbegin(); it != map.cend(); ++it)
                object.insert(it.key(), QJsonValue::fromVariant(it.value()));
            return QJsonValue(object);
        }
        default:
            break;
    }
    return QJsonValue(QJsonValue::Null);
}

// ---- deep equality ----------------------------------------------------

static bool containerEquals(const hrsd::QHrsdContainer& ca,
                            const hrsd::QHrsdContainer& cb,
                            bool                        object);

static bool elementEquals(const hrsd::QHrsdContainer&          a,
                          const hrsd::QHrsdContainer::Element& ea,
                          const hrsd::QHrsdContainer&          b,
                          const hrsd::QHrsdContainer::Element& eb)
{
    const quint8 ta = ea.type();
    const quint8 tb = eb.type();
    if(ta != tb)
    {
        // Numeric cross-type comparison (1 == 1.0); anything else of
        // different type compares false.
        if(ta == QJsonValue::Integer && tb == QJsonValue::Double)
            return double(a.toInteger(ea)) == b.toFloat(eb);
        if(ta == QJsonValue::Double && tb == QJsonValue::Integer)
            return a.toFloat(ea) == double(b.toInteger(eb));
        return false;
    }
    switch(ta)
    {
        case QJsonValue::Null:
        case QJsonValue::Undefined:
            return true;
        case QJsonValue::Bool:
            return a.toBoolean(ea) == b.toBoolean(eb);
        case QJsonValue::Integer:
            return a.toInteger(ea) == b.toInteger(eb);
        case QJsonValue::Double:
            return a.toFloat(ea) == b.toFloat(eb);
        case QJsonValue::String:
            return a.rawView(ea) == b.rawView(eb);
        case QJsonValue::Array:
        case QJsonValue::Object:
            return containerEquals(*a.childAt(ea), *b.childAt(eb),
                                   ta == QJsonValue::Object);
    }
    Q_ASSERT(false);
    return false;
}

// Objects compare as maps (key order is irrelevant, as in Qt); arrays
// compare position by position.
static bool containerEquals(const hrsd::QHrsdContainer& ca,
                            const hrsd::QHrsdContainer& cb,
                            bool                        object)
{
    const qsizetype size = ca.size();
    if(size != cb.size())
        return false;
    if(!object)
    {
        for(qsizetype i = 0; i < size; ++i)
        {
            if(!elementEquals(ca, ca.elementAt(i), cb, cb.elementAt(i)))
                return false;
        }
        return true;
    }
    for(qsizetype i = 0; i < size; i += 2)
    {
        const QByteArrayView key = ca.rawView(ca.elementAt(i));
        // Same key order first (the common case), lookup otherwise.
        const qsizetype pos = cb.rawView(cb.elementAt(i)) == key
                                      ? i
                                      : cb.findKeyBytes(key);
        if(pos < 0
           || !elementEquals(ca, ca.elementAt(i + 1), cb,
                             cb.elementAt(pos + 1)))
            return false;
    }
    return true;
}

bool valueEquals(const QJsonValue& lhs, const QJsonValue& rhs)
{
    if(lhs.t != rhs.t)
    {
        if(lhs.t == QJsonValue::Integer && rhs.t == QJsonValue::Double)
            return double(qint64(lhs.n)) == rhs.toDouble();
        if(lhs.t == QJsonValue::Double && rhs.t == QJsonValue::Integer)
            return lhs.toDouble() == double(qint64(rhs.n));
        return false;
    }
    switch(lhs.t)
    {
        case QJsonValue::Null:
        case QJsonValue::Undefined:
            return true;
        case QJsonValue::Bool:
            return (lhs.n != 0) == (rhs.n != 0);
        case QJsonValue::Integer:
            return lhs.n == rhs.n;
        case QJsonValue::Double:
            return lhs.toDouble() == rhs.toDouble();
        case QJsonValue::String:
        {
            if(!lhs.d != !rhs.d)
                return false;
            if(!lhs.d)
                return true;
            return lhs.d->rawView(lhs.d->elementAt(0))
                   == rhs.d->rawView(rhs.d->elementAt(0));
        }
        case QJsonValue::Array:
        case QJsonValue::Object:
        {
            if(!lhs.d != !rhs.d)
                return false;
            if(!lhs.d)
                return true;
            return containerEquals(*lhs.d, *rhs.d,
                                   lhs.t == QJsonValue::Object);
        }
    }
    Q_ASSERT(false);
    return false;
}

// ---- QJsonValueRef -----------------------------------------------------

const hrsd::QHrsdContainer* QJsonValueRef::readContainer() const
{
    if(m_object != nullptr)
        return m_object->d.constData();
    if(m_array != nullptr)
        return m_array->d.constData();
    return m_container;
}

hrsd::QHrsdContainer* QJsonValueRef::writableContainer() const
{
    if(m_object != nullptr)
    {
        m_object->d.detach();
        return m_object->d.data();
    }
    if(m_array != nullptr)
    {
        m_array->d.detach();
        return m_array->d.data();
    }
    return m_container;
}

QJsonValueRef::operator QJsonValue() const
{
    const hrsd::QHrsdContainer* container = readContainer();
    if(container == nullptr || m_index < 0 || m_index >= container->size())
        return QJsonValue(QJsonValue::Undefined);
    return container->jsonValueFromElement(m_index);
}

QJsonValueRef& QJsonValueRef::operator=(const QJsonValue& value)
{
    hrsd::QHrsdContainer* container = writableContainer();
    if(container != nullptr && m_index >= 0 && m_index < container->size())
        container->setElementAt(m_index,
                                container->jsonElementForValue(value));
    return *this;
}

bool QJsonValueRef::toBool(bool defaultValue) const
{
    return QJsonValue(*this).toBool(defaultValue);
}

int QJsonValueRef::toInt(int defaultValue) const
{
    return QJsonValue(*this).toInt(defaultValue);
}

qint64 QJsonValueRef::toInteger(qint64 defaultValue) const
{
    return QJsonValue(*this).toInteger(defaultValue);
}

double QJsonValueRef::toDouble(double defaultValue) const
{
    return QJsonValue(*this).toDouble(defaultValue);
}

QString QJsonValueRef::toString(const QString& defaultValue) const
{
    return QJsonValue(*this).toString(defaultValue);
}

QJsonArray QJsonValueRef::toArray() const
{
    return QJsonValue(*this).toArray();
}

QJsonArray QJsonValueRef::toArray(const QJsonArray& defaultValue) const
{
    return QJsonValue(*this).toArray(defaultValue);
}

QJsonObject QJsonValueRef::toObject() const
{
    return QJsonValue(*this).toObject();
}

QJsonObject QJsonValueRef::toObject(const QJsonObject& defaultValue) const
{
    return QJsonValue(*this).toObject(defaultValue);
}

// Nested access detaches the nested container one level down first: it
// may still be shared with copies of the enclosing document. A slot of
// the wrong type gives an inert ref (reads Undefined, ignores writes).
QJsonValueRef QJsonValueRef::operator[](QStringView key)
{
    hrsd::QHrsdContainer* parent = writableContainer();
    if(parent == nullptr || m_index < 0 || m_index >= parent->size()
       || parent->elementAt(m_index).type() != QJsonValue::Object)
        return QJsonValueRef(static_cast<hrsd::QHrsdContainer*>(nullptr), 0);
    hrsd::QHrsdContainer* child = parent->writableChildAt(m_index);
    qsizetype             pos   = child->findKey(key);
    if(pos < 0)
    {
        child->appendRaw(QJsonValue::String, key.toUtf8());
        pos = child->jsonAppendValue(QJsonValue(QJsonValue::Null));
        return QJsonValueRef(child, pos);
    }
    return QJsonValueRef(child, pos + 1);
}

QJsonValueRef QJsonValueRef::operator[](qsizetype i)
{
    hrsd::QHrsdContainer* parent = writableContainer();
    if(parent == nullptr || m_index < 0 || m_index >= parent->size()
       || parent->elementAt(m_index).type() != QJsonValue::Array)
        return QJsonValueRef(static_cast<hrsd::QHrsdContainer*>(nullptr), 0);
    return QJsonValueRef(parent->writableChildAt(m_index), i);
}

// ---- JSON bridges of the common container ------------------------------

}  // namespace json

namespace hrsd
{

// ---- QJsonValue bridge ----------------------------------------------

osange::json::QJsonValue
        QHrsdContainer::jsonValueFromElement(qsizetype index) const
{
    const Element&           e = elementAt(index);
    osange::json::QJsonValue result;
    result.t = static_cast<osange::json::QJsonValue::Type>(e.t);
    result.o = m_origin;
    switch(e.type())
    {
        case osange::json::QJsonValue::Bool:
            result.n = quint64(toBoolean(e));
            return result;
        case osange::json::QJsonValue::Integer:
            result.n = quint64(toInteger(e));
            return result;
        case osange::json::QJsonValue::Double:
        {
            const double real = toFloat(e);
            std::memcpy(&result.n, &real, sizeof(real));
            return result;
        }
        case osange::json::QJsonValue::String:
        {
            result.d = sliceOf(e);
            return result;
        }
        case osange::json::QJsonValue::Array:
        case osange::json::QJsonValue::Object:
            result.d = m_children[e.w0];
            return result;
        case osange::json::QJsonValue::Undefined:
        case osange::json::QJsonValue::Null:
            return result;
    }
    Q_ASSERT(false);
    return result;
}

QHrsdContainer::Element QHrsdContainer::jsonElementForValue(
        const osange::json::QJsonValue& value)
{
    Element element;
    element.t = quint8(value.t);
    switch(value.t)
    {
        case osange::json::QJsonValue::Bool:
        case osange::json::QJsonValue::Integer:
        case osange::json::QJsonValue::Double:
            // The payload is already the binary form: flag it cached, or
            // convert() would later read w0/w1 as a raw-text slice.
            setValue64(element, value.n);
            element.flags = QHrsdContainer::Cached;
            return element;
        case osange::json::QJsonValue::String:
        {
            const QHrsdContainer* src = value.d.constData();
            const QByteArrayView  raw = src->rawView(src->elementAt(0));
            element.w0
                    = quint32(appendBytes(raw.data(), quint32(raw.size())));
            element.w1 = quint32(raw.size());
            return element;
        }
        case osange::json::QJsonValue::Array:
        case osange::json::QJsonValue::Object:
            element.w0 = quint32(m_children.size());
            m_children.append(value.d);
            return element;
        case osange::json::QJsonValue::Undefined:
        case osange::json::QJsonValue::Null:
            // No payload.
            return element;
    }
    Q_ASSERT(false);
    return element;
}

qsizetype
        QHrsdContainer::jsonAppendValue(const osange::json::QJsonValue& value)
{
    const qsizetype pos = m_elements.size();
    m_elements.push_back(jsonElementForValue(value));
    indexAppended(pos);
    return pos;
}

// ---- raw-container accessors (converters' engine access) ---------------

const QHrsdContainer* QHrsdContainer::ofValue(
        const osange::json::QJsonValue& value) noexcept
{
    return value.d.constData();
}

const QHrsdContainer* QHrsdContainer::ofDocument(
        const osange::json::QJsonDocument& document) noexcept
{
    return document.d.constData();
}

}  // namespace hrsd
}  // namespace osange
