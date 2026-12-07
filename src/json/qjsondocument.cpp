// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsondocument.h"

#include "qhrsdcontainer_p.h"
#include "qjsonarray.h"
#include "qjsonobject.h"
#include "qjsonreader_p.h"
#include "qjsonvalue.h"
#include "qjsonwriter_p.h"

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;

QJsonDocument::QJsonDocument() : d(new hrsd::QHrsdContainer)
{
    // The root slot always exists (Undefined until a value is set) so
    // elementAt(0) stays valid on a default document.
    d->jsonAppendValue(QJsonValue(QJsonValue::Undefined));
}

QJsonDocument::QJsonDocument(const QJsonObject& object) : QJsonDocument()
{
    d->removeElementsAt(0, d->size());
    d->jsonAppendValue(QJsonValue(object));
}

QJsonDocument::QJsonDocument(const QJsonArray& array) : QJsonDocument()
{
    d->removeElementsAt(0, d->size());
    d->jsonAppendValue(QJsonValue(array));
}

QJsonDocument::~QJsonDocument() = default;

QJsonDocument::QJsonDocument(const QJsonDocument& other) = default;

QJsonDocument& QJsonDocument::operator=(const QJsonDocument& other) = default;

QJsonDocument QJsonDocument::fromVariant(const QVariant& variant)
{
    const QJsonValue value = QJsonValue::fromVariant(variant);
    QJsonDocument    document;
    if(value.isArray())
        document.setArray(value.toArray());
    else if(value.isObject())
        document.setObject(value.toObject());
    return document;
}

QVariant QJsonDocument::toVariant() const
{
    const QJsonValue root = d->jsonValueFromElement(0);
    if(root.isArray())
        return root.toArray().toVariantList();
    if(root.isObject())
        return root.toObject().toVariantMap();
    return root.toVariant();
}

QJsonDocument QJsonDocument::fromJson(const QByteArray& json,
                                      QJsonParseError*  error)
{
    const QJsonValue parsed = QJsonReaderPrivate::parse(json, error);
    QJsonDocument    document;
    // A document root must be an object or an array (mirrors Qt: bare
    // scalars give IllegalValue; QJsonValue::fromJson accepts them).
    if(error != nullptr && error->error == QJsonParseError::NoError
       && !parsed.isArray() && !parsed.isObject())
    {
        qsizetype offset = 0;
        while(offset < json.size()
              && (json[offset] == ' ' || json[offset] == '\t'
                  || json[offset] == '\n' || json[offset] == '\r'))
        {
            ++offset;
        }
        error->error  = QJsonParseError::IllegalValue;
        error->offset = offset;
        return document;
    }
    if(!parsed.isArray() && !parsed.isObject())
        return document;
    document.d.detach();
    document.d->removeElementsAt(0, document.d->size());
    document.d->jsonAppendValue(parsed);
    return document;
}

QByteArray QJsonDocument::toJson(JsonFormat format,
                                 int        indentWidth,
                                 bool       sortKeys) const
{
    const QJsonValue root = d->jsonValueFromElement(0);
    if(root.isUndefined())
        return QByteArray();
    // Qt terminates only indented documents with a newline; compact
    // output is exact. The root's own toJson(Indented) already carries
    // the terminating newline (a document root is an array or object).
    return root.toJson(format, indentWidth, sortKeys);
}

bool QJsonDocument::isEmpty() const
{
    return isNull();
}

bool QJsonDocument::isArray() const
{
    return d->elementAt(0).type() == QJsonValue::Array;
}

bool QJsonDocument::isObject() const
{
    return d->elementAt(0).type() == QJsonValue::Object;
}

bool QJsonDocument::isNull() const
{
    return d->elementAt(0).type() == QJsonValue::Undefined;
}

QJsonObject QJsonDocument::object() const
{
    return d->elementAt(0).type() == QJsonValue::Object
                   ? QJsonObject(d->childAt(d->elementAt(0)))
                   : QJsonObject();
}

QJsonArray QJsonDocument::array() const
{
    return d->elementAt(0).type() == QJsonValue::Array
                   ? QJsonArray(d->childAt(d->elementAt(0)))
                   : QJsonArray();
}

void QJsonDocument::setObject(const QJsonObject& object)
{
    d.detach();
    d->removeElementsAt(0, d->size());
    d->jsonAppendValue(QJsonValue(object));
}

void QJsonDocument::setArray(const QJsonArray& array)
{
    d.detach();
    d->removeElementsAt(0, d->size());
    d->jsonAppendValue(QJsonValue(array));
}

const QJsonValue QJsonDocument::operator[](const QString& key) const
{
    return operator[](QStringView(key));
}

const QJsonValue QJsonDocument::operator[](QStringView key) const
{
    const QJsonValue root = d->jsonValueFromElement(0);
    return root[key];
}

const QJsonValue QJsonDocument::operator[](qsizetype i) const
{
    const QJsonValue root = d->jsonValueFromElement(0);
    return root[i];
}

bool documentEquals(const QJsonDocument& lhs, const QJsonDocument& rhs)
{
    return valueEquals(lhs.d->jsonValueFromElement(0),
                       rhs.d->jsonValueFromElement(0));
}

}  // namespace json
}  // namespace osange
