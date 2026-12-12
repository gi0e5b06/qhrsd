// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonarray.h"

#include "qhrsdcontainer_p.h"
#include "qjsonreader_p.h"
#include "qjsonwriter_p.h"

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;

QJsonArray::QJsonArray() : d(new hrsd::QHrsdContainer)
{
}

QJsonArray::QJsonArray(std::initializer_list<QJsonValue> args) : QJsonArray()
{
    for(const QJsonValue& value: args)
        append(value);
}

QJsonArray::~QJsonArray() = default;

QJsonArray::QJsonArray(const QJsonArray& other) noexcept = default;

QJsonArray& QJsonArray::operator=(const QJsonArray& other) noexcept = default;

QJsonArray::QJsonArray(const hrsd::QHrsdContainer* container) :
      d(const_cast<hrsd::QHrsdContainer*>(container))
{
}

void QJsonArray::detach()
{
    d.detach();
}

QJsonArray QJsonArray::fromStringList(const QStringList& list)
{
    QJsonArray array;
    for(const QString& s: list)
        array.append(QJsonValue(s));
    return array;
}

QJsonArray QJsonArray::fromVariantList(const QVariantList& list)
{
    QJsonArray array;
    for(const QVariant& item: list)
        array.append(QJsonValue::fromVariant(item));
    return array;
}

QVariantList QJsonArray::toVariantList() const
{
    QVariantList    list;
    const qsizetype count = size();
    list.reserve(int(count));
    for(qsizetype i = 0; i < count; ++i)
        list.append(at(i).toVariant());
    return list;
}

qsizetype QJsonArray::size() const
{
    return d->size();
}

quint8 QJsonArray::origin() const
{
    return d ? d->origin() : quint8(hrsd::OriginUnknown);
}

bool QJsonArray::isEmpty() const
{
    return d->size() == 0;
}

QJsonValue QJsonArray::at(qsizetype i) const
{
    if(i < 0 || i >= size())  // Undefined, like Qt
        return QJsonValue(QJsonValue::Undefined);
    return d->jsonValueFromElement(i);
}

QJsonValue QJsonArray::first() const
{
    return at(0);
}

QJsonValue QJsonArray::last() const
{
    return at(size() - 1);
}

QJsonValue QJsonArray::value(qsizetype i) const
{
    return i >= 0 && i < size() ? at(i) : QJsonValue(QJsonValue::Undefined);
}

void QJsonArray::prepend(const QJsonValue& value)
{
    insert(0, value);
}

void QJsonArray::append(const QJsonValue& value)
{
    d.detach();
    d->jsonAppendValue(value);
}

void QJsonArray::insert(qsizetype i, const QJsonValue& value)
{
    d.detach();
    const qsizetype count = d->size();
    if(i < 0)
        i = 0;
    else if(i > count)
        i = count;
    d->insertElementAt(i, d->jsonElementForValue(value));
}

void QJsonArray::replace(qsizetype i, const QJsonValue& value)
{
    d.detach();
    Q_ASSERT(i >= 0 && i < d->size());
    d->setElementAt(i, d->jsonElementForValue(value));
}

void QJsonArray::removeAt(qsizetype i)
{
    d.detach();
    Q_ASSERT(i >= 0 && i < d->size());
    d->removeElementsAt(i, 1);
}

QJsonValue QJsonArray::takeAt(qsizetype i)
{
    d.detach();
    Q_ASSERT(i >= 0 && i < d->size());
    const QJsonValue result = d->jsonValueFromElement(i);
    d->removeElementsAt(i, 1);
    return result;
}

bool QJsonArray::contains(const QJsonValue& element) const
{
    const qsizetype count = size();
    for(qsizetype i = 0; i < count; ++i)
    {
        if(at(i) == element)
            return true;
    }
    return false;
}

QJsonValue QJsonArray::operator[](qsizetype i) const
{
    return at(i);
}

QJsonValueRef QJsonArray::operator[](qsizetype i)
{
    d.detach();
    Q_ASSERT(i >= 0 && i < d->size());
    return QJsonValueRef(this, i);
}

QJsonArray QJsonArray::operator+(const QJsonValue& v) const
{
    QJsonArray result = *this;
    result += v;
    return result;
}

bool QJsonArray::operator==(const QJsonArray& other) const
{
    if(d == other.d)
        return true;
    const qsizetype count = size();
    if(count != other.size())
        return false;
    for(qsizetype i = 0; i < count; ++i)
    {
        if(!(at(i) == other.at(i)))
            return false;
    }
    return true;
}

QByteArray QJsonArray::toJson(QJsonDocument::JsonFormat format,
                              int                       indentWidth,
                              bool                      sortKeys) const
{
    const QJsonWriterPrivate::WriteOptions options{format, indentWidth,
                                                   sortKeys};
    // Like Qt: an Indented array ends with a newline.
    QByteArray out = QJsonWriterPrivate::writeElements(d.constData(), false,
                                                       options);
    if(format == QJsonDocument::Indented)
        out.append('\n');
    return out;
}

QJsonArray QJsonArray::fromJson(QByteArrayView json, QJsonParseError* error)
{
    const QJsonValue parsed = QJsonReaderPrivate::parse(json, error);
    if(parsed.type() == QJsonValue::Array)
        return parsed.toArray();
    return QJsonArray();
}

}  // namespace json
}  // namespace osange
