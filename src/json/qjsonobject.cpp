// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonobject.h"

#include "qhrsdcontainer_p.h"
#include "qjsonreader_p.h"
#include "qjsonwriter_p.h"

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;

QJsonObject::QJsonObject() : d(new hrsd::QHrsdContainer)
{
}

QJsonObject::QJsonObject(
        std::initializer_list<std::pair<QString, QJsonValue>> args) :
      QJsonObject()
{
    for(const auto& [key, value]: args)
        insert(key, value);
}

QJsonObject::~QJsonObject() = default;

QJsonObject::QJsonObject(const QJsonObject& other) noexcept = default;

QJsonObject& QJsonObject::operator=(const QJsonObject& other) noexcept
        = default;

QJsonObject::QJsonObject(const hrsd::QHrsdContainer* container) :
      d(const_cast<hrsd::QHrsdContainer*>(container))
{
}

void QJsonObject::detach()
{
    d.detach();
}

QJsonObject QJsonObject::fromVariantMap(const QVariantMap& map)
{
    QJsonObject object;
    for(auto it = map.cbegin(); it != map.cend(); ++it)
        object.insert(it.key(), QJsonValue::fromVariant(it.value()));
    return object;
}

QJsonObject QJsonObject::fromVariantHash(const QVariantHash& map)
{
    QJsonObject object;
    for(auto it = map.cbegin(); it != map.cend(); ++it)
        object.insert(it.key(), QJsonValue::fromVariant(it.value()));
    return object;
}

QVariantMap QJsonObject::toVariantMap() const
{
    QVariantMap     map;
    const qsizetype count = size();
    for(qsizetype i = 0; i < count; ++i)
        map.insert(keyAt(i), valueAt(i).toVariant());
    return map;
}

QVariantHash QJsonObject::toVariantHash() const
{
    QVariantHash    map;
    const qsizetype count = size();
    for(qsizetype i = 0; i < count; ++i)
        map.insert(keyAt(i), valueAt(i).toVariant());
    return map;
}

QStringList QJsonObject::keys() const
{
    QStringList     keys;
    const qsizetype count = size();
    keys.reserve(int(count));
    for(qsizetype i = 0; i < count; ++i)
        keys.append(keyAt(i));
    return keys;
}

qsizetype QJsonObject::size() const
{
    return d->size() / 2;
}

bool QJsonObject::isEmpty() const
{
    return d->size() == 0;
}

QJsonValue QJsonObject::value(QStringView key) const
{
    const qsizetype pos = d->findKey(key);
    if(pos >= 0)
        return d->jsonValueFromElement(pos + 1);
    return QJsonValue(QJsonValue::Undefined);
}

QJsonValue QJsonObject::value(const QString& key) const
{
    return value(QStringView(key));
}

QJsonValue QJsonObject::operator[](const QString& key) const
{
    return value(key);
}

QJsonValueRef QJsonObject::operator[](QStringView key)
{
    d.detach();
    qsizetype pos = d->findKey(key);
    if(pos < 0)
    {
        d->appendRaw(QJsonValue::String, key.toString().toUtf8());
        pos = d->jsonAppendValue(QJsonValue(QJsonValue::Null));
        return QJsonValueRef(d.data(), pos);
    }
    return QJsonValueRef(d.data(), pos + 1);
}

QJsonValueRef QJsonObject::operator[](const QString& key)
{
    return operator[](QStringView(key));
}

void QJsonObject::remove(QStringView key)
{
    d.detach();
    const qsizetype pos = d->findKey(key);
    if(pos >= 0)
        d->removeElementsAt(pos, 2);
}

void QJsonObject::remove(const QString& key)
{
    remove(QStringView(key));
}

QJsonValue QJsonObject::take(QStringView key)
{
    d.detach();
    const qsizetype pos = d->findKey(key);
    if(pos < 0)
        return QJsonValue(QJsonValue::Undefined);
    const QJsonValue result = d->jsonValueFromElement(pos + 1);
    d->removeElementsAt(pos, 2);
    return result;
}

QJsonValue QJsonObject::take(const QString& key)
{
    return take(QStringView(key));
}

bool QJsonObject::contains(QStringView key) const
{
    return d->findKey(key) >= 0;
}

bool QJsonObject::contains(const QString& key) const
{
    return contains(QStringView(key));
}

QString QJsonObject::keyAt(qsizetype i) const
{
    Q_ASSERT(i >= 0 && i < size());
    return d->toString(d->elementAt(2 * i));
}

QJsonValue QJsonObject::valueAt(qsizetype i) const
{
    Q_ASSERT(i >= 0 && i < size());
    return d->jsonValueFromElement(2 * i + 1);
}

void QJsonObject::setValueAt(qsizetype i, const QJsonValue& value)
{
    d.detach();
    Q_ASSERT(i >= 0 && i < size());
    d->setElementAt(2 * i + 1, d->jsonElementForValue(value));
}

quint8 QJsonObject::origin() const
{
    return d ? d->origin() : quint8(hrsd::OriginUnknown);
}

QJsonObject::iterator QJsonObject::erase(iterator it)
{
    d.detach();
    d->removeElementsAt(2 * it.m_index, 2);
    return it;
}

QJsonObject::iterator QJsonObject::find(QStringView key)
{
    d.detach();
    const qsizetype pos = d->findKey(key);
    if(pos < 0)
        return end();
    return iterator(this, pos / 2);
}

QJsonObject::const_iterator QJsonObject::constFind(QStringView key) const
{
    const qsizetype pos = d->findKey(key);
    if(pos < 0)
        return end();
    return const_iterator(this, pos / 2);
}

QJsonObject::iterator QJsonObject::insert(QStringView       key,
                                          const QJsonValue& value)
{
    d.detach();
    qsizetype pos = d->findKey(key);
    if(pos >= 0)
    {
        d->setElementAt(pos + 1, d->jsonElementForValue(value));
        return iterator(this, pos / 2);
    }
    d->appendRaw(QJsonValue::String, key.toString().toUtf8());
    const qsizetype valuePos = d->jsonAppendValue(value);
    return iterator(this, valuePos / 2);
}

bool QJsonObject::operator==(const QJsonObject& other) const
{
    if(d == other.d)
        return true;
    const qsizetype count = size();
    if(count != other.size())
        return false;
    // Insertion order is significant (Qt compares sorted maps).
    for(qsizetype i = 0; i < count; ++i)
    {
        if(keyAt(i) != other.keyAt(i))
            return false;
        if(!(valueAt(i) == other.valueAt(i)))
            return false;
    }
    return true;
}

QByteArray QJsonObject::toJson(QJsonDocument::JsonFormat format,
                               int                       indentWidth,
                               bool                      sortKeys) const
{
    const QJsonWriterPrivate::WriteOptions options{format, indentWidth,
                                                   sortKeys};
    // Like Qt: an Indented object ends with a newline.
    QByteArray out
            = QJsonWriterPrivate::writeElements(d.constData(), true, options);
    if(format == QJsonDocument::Indented)
        out.append('\n');
    return out;
}

QJsonObject QJsonObject::fromJson(QByteArrayView json, QJsonParseError* error)
{
    const QJsonValue parsed = QJsonReaderPrivate::parse(json, error);
    if(parsed.type() == QJsonValue::Object)
        return parsed.toObject();
    return QJsonObject();
}

}  // namespace json
}  // namespace osange
