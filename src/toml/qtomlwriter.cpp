// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qhrsdcontainer_p.h"
#include "qtomlvalue.h"
#include "qtomlwriter_p.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>
#include <vector>

namespace osange
{
namespace toml
{

namespace hrsd = osange::hrsd;

using namespace Qt::StringLiterals;

namespace
{

// Everything appends into one UTF-8 byte buffer, straight from the
// container: keys, strings and dates are copied from their raw byteData
// slices (no QString round trip), integers go through std::to_chars and
// floats through the shortest round-trip formatter. The output therefore
// never depends on which accessors ran before the write.

bool isBareKeyUtf8(const char* data, qsizetype size)
{
    if(size == 0)
        return false;
    for(qsizetype i = 0; i < size; ++i)
    {
        const char c    = data[i];
        const bool bare = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                          || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if(!bare)
            return false;
    }
    return true;
}

bool needsEscape(const char* data, qsizetype size)
{
    for(qsizetype i = 0; i < size; ++i)
    {
        const uchar u = static_cast<uchar>(data[i]);
        if(u < 0x20 || u == '"' || u == '\\' || u == 0x7F)
            return true;
    }
    return false;
}

void escapeStringUtf8(const char* data, qsizetype size, QByteArray* out)
{
    out->append('"');
    if(!needsEscape(data, size))
    {
        out->append(data, size);  // fast path: one memcpy
    }
    else
    {
        for(qsizetype i = 0; i < size; ++i)
        {
            const char c = data[i];
            switch(c)
            {
                case '\b':
                    out->append("\\b");
                    continue;
                case '\t':
                    out->append("\\t");
                    continue;
                case '\n':
                    out->append("\\n");
                    continue;
                case '\f':
                    out->append("\\f");
                    continue;
                case '\r':
                    out->append("\\r");
                    continue;
                case '"':
                    out->append("\\\"");
                    continue;
                case '\\':
                    out->append("\\\\");
                    continue;
                default:
                    break;
            }
            const uchar u = static_cast<uchar>(c);
            if(u < 0x20 || u == 0x7F)
                out->append(QString(u"\\u%1"_s.arg(u, 4, 16, QChar(u'0')))
                                    .toLatin1());
            else
                out->append(c);  // UTF-8 continuation bytes pass through
        }
    }
    out->append('"');
}

void formatKeyUtf8(const char* data, qsizetype size, QByteArray* out)
{
    if(isBareKeyUtf8(data, size))
        out->append(data, size);
    else
        escapeStringUtf8(data, size, out);
}

void formatKeyPathUtf8(const QList<QByteArray>& path, QByteArray* out)
{
    bool first = true;
    for(const QByteArray& key: path)
    {
        if(!first)
            *out += '.';
        first = false;
        formatKeyUtf8(key.constData(), key.size(), out);
    }
}

void formatElementUtf8(const hrsd::QHrsdContainer&          container,
                       const hrsd::QHrsdContainer::Element& element,
                       QByteArray*                          out,
                       bool                                 sortKeys);

void formatArrayUtf8(const hrsd::QHrsdContainer& array,
                     QByteArray*                 out,
                     bool                        sortKeys)
{
    *out += '[';
    const qsizetype count = array.size();
    bool            first = true;
    for(qsizetype i = 0; i < count; ++i)
    {
        const hrsd::QHrsdContainer::Element& element = array.elementAt(i);
        if(element.type() == QTomlValue::Undefined)  // absent, as in Qt
            continue;
        if(!first)
            *out += ", ";
        first = false;
        formatElementUtf8(array, element, out, sortKeys);
    }
    *out += ']';
}

// Key order for sortKeys: QString comparison (UTF-16 code units), the
// same order as the JSON writer's sorted output.
bool tomlKeyLess(const hrsd::QHrsdContainer& table, qsizetype a, qsizetype b)
{
    const QString keyA
            = QString::fromUtf8(table.rawView(table.elementAt(2 * a)));
    const QString keyB
            = QString::fromUtf8(table.rawView(table.elementAt(2 * b)));
    return keyA < keyB;
}

void formatInlineTableUtf8(const hrsd::QHrsdContainer& table,
                           QByteArray*                 out,
                           bool                        sortKeys)
{
    const qsizetype count = table.size() / 2;
    if(count == 0)
    {
        *out += "{}";
        return;
    }
    std::vector<qsizetype> order;
    if(sortKeys)
    {
        order.resize(size_t(count));
        std::iota(order.begin(), order.end(), qsizetype(0));
        std::sort(order.begin(), order.end(),
                  [&table](qsizetype a, qsizetype b)
                  { return tomlKeyLess(table, a, b); });
    }
    const qsizetype mark  = out->size();
    bool            first = true;
    *out += "{ ";
    for(qsizetype i = 0; i < count; ++i)
    {
        const qsizetype index = order.empty() ? i : order[size_t(i)];
        const hrsd::QHrsdContainer::Element& value
                = table.elementAt(2 * index + 1);
        if(value.type() == QTomlValue::Undefined)  // absent, as in Qt
            continue;
        if(!first)
            *out += ", ";
        first = false;
        // Nested tables go inline; a header form is not possible inside
        // braces
        const QByteArrayView key = table.rawView(table.elementAt(2 * index));
        formatKeyUtf8(key.data(), key.size(), out);
        *out += " = ";
        formatElementUtf8(table, value, out, sortKeys);
    }
    if(first)  // only absent members
    {
        out->truncate(mark);
        *out += "{}";
        return;
    }
    *out += " }";
}

void formatNumberUtf8(double value, QByteArray* out)
{
    if(qIsNaN(value))
    {
        *out += "nan";
        return;
    }
    if(qIsInf(value))
    {
        *out += value < 0 ? "-inf" : "inf";
        return;
    }
    // Shortest round-trip via std::to_chars: general form below 1e-4 and
    // from 1e15 (it may still pick fixed digits), fixed form in between.
    // A TOML float keeps a fractional or exponent part (else it re-parses
    // as an Integer); -0.0 keeps its sign.
    const double absolute = std::fabs(value);
    const bool   scientific
            = absolute != 0.0 && (absolute < 1e-4 || absolute >= 1e15);
    char       buffer[64];
    const auto result
            = scientific
                      ? std::to_chars(buffer, buffer + sizeof(buffer), value)
                      : std::to_chars(buffer, buffer + sizeof(buffer), value,
                                      std::chars_format::fixed);
    const QByteArrayView text(buffer, result.ptr - buffer);
    out->append(text);
    if(!text.contains('.') && !text.contains('e') && !text.contains('E'))
        out->append(".0");
}

void formatElementUtf8(const hrsd::QHrsdContainer&          container,
                       const hrsd::QHrsdContainer::Element& element,
                       QByteArray*                          out,
                       bool                                 sortKeys)
{
    switch(element.type())
    {
        case QTomlValue::Boolean:
            // Stored as cached binary payload, not as raw text
            *out += container.toBoolean(element) ? "true" : "false";
            return;
        case QTomlValue::Integer:
        {
            const qint64 value = container.toInteger(element);
            char         buffer[24];
            const auto   result
                    = std::to_chars(buffer, buffer + sizeof(buffer), value);
            out->append(buffer, result.ptr - buffer);
            return;
        }
        case QTomlValue::Float:
            formatNumberUtf8(container.toFloat(element), out);
            return;
        case QTomlValue::String:
        {
            // The raw bytes are the canonical content: escape them in
            // place, no QString
            const QByteArrayView raw = container.rawView(element);
            escapeStringUtf8(raw.data(), raw.size(), out);
            return;
        }
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
        {
            // Already canonical text
            const QByteArrayView raw = container.rawView(element);
            out->append(raw.data(), raw.size());
            return;
        }
        case QTomlValue::Array:
            formatArrayUtf8(*container.childAt(element), out, sortKeys);
            return;
        case QTomlValue::Object:
            formatInlineTableUtf8(*container.childAt(element), out, sortKeys);
            return;
        case QTomlValue::Undefined:
            return;
    }
}

// An array whose elements are all tables may be written as an array of tables
bool isArrayOfTables(const hrsd::QHrsdContainer&          container,
                     const hrsd::QHrsdContainer::Element& element)
{
    if(element.type() != QTomlValue::Array)
        return false;
    const hrsd::QHrsdContainer* array = container.childAt(element);
    const qsizetype             count = array->size();
    if(count == 0)
        return false;
    for(qsizetype i = 0; i < count; ++i)
    {
        if(array->elementAt(i).type() != QTomlValue::Object)
            return false;
    }
    return true;
}

void writeTable(const hrsd::QHrsdContainer& table,
                const QList<QByteArray>&    path,
                QByteArray*                 out,
                bool                        sortKeys)
{
    const qsizetype count = table.size() / 2;
    // The plain key/value pairs of this table. Default: document order;
    // sortKeys sorts them (sub-table headers keep the document order,
    // like toml-fmt -s).
    std::vector<qsizetype> order;
    if(sortKeys)
    {
        order.resize(size_t(count));
        std::iota(order.begin(), order.end(), qsizetype(0));
        order.erase(
                std::remove_if(order.begin(), order.end(),
                               [&table](qsizetype i)
                               {
                                   const hrsd::QHrsdContainer::Element value
                                           = table.elementAt(2 * i + 1);
                                   return value.type() == QTomlValue::Object
                                          || isArrayOfTables(table, value);
                               }),
                order.end());
        std::sort(order.begin(), order.end(),
                  [&table](qsizetype a, qsizetype b)
                  { return tomlKeyLess(table, a, b); });
    }
    // order holds the indices of the SCALAR entries only (sub-tables
    // are written by the second loop below), so it is shorter than
    // count when sorted.
    const qsizetype scalarCount
            = order.empty() ? count : qsizetype(order.size());
    for(qsizetype i = 0; i < scalarCount; ++i)
    {
        const qsizetype index = order.empty() ? i : order[size_t(i)];
        const hrsd::QHrsdContainer::Element value
                = table.elementAt(2 * index + 1);
        if(value.type() == QTomlValue::Object
           || value.type() == QTomlValue::Undefined  // absent, as in Qt
           || isArrayOfTables(table, value))
            continue;
        const QByteArrayView key = table.rawView(table.elementAt(2 * index));
        formatKeyUtf8(key.data(), key.size(), out);
        *out += " = ";
        formatElementUtf8(table, value, out, sortKeys);
        *out += '\n';
    }
    // Then the sub-tables and arrays of tables, in document order
    for(qsizetype i = 0; i < count; ++i)
    {
        const hrsd::QHrsdContainer::Element value
                = table.elementAt(2 * i + 1);
        const bool arrayOfTables = isArrayOfTables(table, value);
        if(value.type() != QTomlValue::Object && !arrayOfTables)
            continue;  // scalars: written above, no path to build
        QList<QByteArray>    subPath = path;
        const QByteArrayView key     = table.rawView(table.elementAt(2 * i));
        subPath.append(QByteArray(key.data(), key.size()));
        if(!arrayOfTables)
        {
            *out += '[';
            formatKeyPathUtf8(subPath, out);
            *out += "]\n";
            writeTable(*table.childAt(value), subPath, out, sortKeys);
        }
        else
        {
            const hrsd::QHrsdContainer* array    = table.childAt(value);
            const qsizetype             elements = array->size();
            for(qsizetype j = 0; j < elements; ++j)
            {
                *out += "[[";
                formatKeyPathUtf8(subPath, out);
                *out += "]]\n";
                writeTable(*array->childAt(array->elementAt(j)), subPath, out,
                           sortKeys);
            }
        }
    }
}

}  // namespace

QByteArray QTomlWriter::writeBytes(const QTomlObject& table, bool sortKeys)
{
    QByteArray out;
    out.reserve(4096);
    // The root table has no header; sub-tables start with their own
    writeTable(*table.container(), {}, &out, sortKeys);
    return out;
}

QString QTomlWriter::write(const QTomlObject& table, bool sortKeys)
{
    return QString::fromUtf8(writeBytes(table, sortKeys));
}

QByteArray QTomlWriter::writeValueBytes(const QTomlValue& value,
                                        bool              sortKeys)
{
    QByteArray out;
    // Scalars (Boolean, Integer, Float, Undefined) live entirely in n with
    // d == nullptr; containers hold strings/dates/arrays/objects.
    switch(value.t)
    {
        case QTomlValue::Boolean:
            out += value.n != 0 ? "true" : "false";
            break;
        case QTomlValue::Integer:
        {
            char       buffer[24];
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer),
                                              qint64(value.n));
            out.append(buffer, result.ptr - buffer);
            break;
        }
        case QTomlValue::Float:
        {
            double real = 0.0;
            std::memcpy(&real, &value.n, sizeof(real));
            formatNumberUtf8(real, &out);
            break;
        }
        case QTomlValue::Array:
            if(value.d)
                formatArrayUtf8(*value.d, &out, sortKeys);
            break;
        case QTomlValue::Object:
            if(value.d)
                formatInlineTableUtf8(*value.d, &out, sortKeys);
            break;
        default:
        {
            // Strings and dates carry their canonical bytes in slot 0.
            if(value.d)
            {
                const QByteArrayView raw
                        = value.d->rawView(value.d->elementAt(0));
                if(value.t == QTomlValue::String)
                    escapeStringUtf8(raw.data(), raw.size(), &out);
                else
                    out.append(raw.data(), raw.size());
            }
            break;
        }
    }
    return out;
}

QString QTomlWriter::writeValue(const QTomlValue& value, bool sortKeys)
{
    return QString::fromUtf8(writeValueBytes(value, sortKeys));
}

}  // namespace toml
}  // namespace osange