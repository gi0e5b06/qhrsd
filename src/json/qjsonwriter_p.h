// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef QJSONWRITER_P_H
#define QJSONWRITER_P_H

#include "qhrsdcontainer_p.h"
#include "qjsonvalue.h"

namespace osange
{
namespace json
{
namespace QJsonWriterPrivate
{

// Serialization options shared by the toJson() of QJsonValue, QJsonArray,
// QJsonObject and QJsonDocument. The defaults reproduce Qt's
// QJsonDocument::toJson byte for byte (sorted keys, 4-space indent).
struct WriteOptions
{
    QJsonValue::JsonFormat format = QJsonDocument::Indented;
    int  indentWidth = 4;     // Indented only: spaces per nesting level
    bool sortKeys    = true;  // false: keep the object's insertion order
};

// Serializes the value stored in element (container supplies the raw
// bytes of strings and the children of arrays/objects; it may be null
// for scalars). Returns the JSON text, without trailing newline.
QByteArray write(const osange::hrsd::QHrsdContainer*          container,
                 const osange::hrsd::QHrsdContainer::Element& element,
                 const WriteOptions&                          options);

// Serializes the elements of container as the body of an array/object
// (the QJsonArray / QJsonObject layout: plain items, or alternating
// key/value pairs). No trailing newline: the handles add it themselves
// for Indented output (Qt terminates indented containers with '\n').
QByteArray writeElements(const osange::hrsd::QHrsdContainer* container,
                         bool                                isObject,
                         const WriteOptions&                 options);

}  // namespace QJsonWriterPrivate
}  // namespace json
}  // namespace osange

#endif  // QJSONWRITER_P_H
