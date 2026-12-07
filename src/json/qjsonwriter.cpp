// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qjsonwriter_p.h"

#include <charconv>
#include <numeric>
#include <vector>

namespace osange
{
namespace json
{

namespace hrsd = osange::hrsd;
namespace QJsonWriterPrivate
{

namespace
{

void writeIndent(QByteArray& out, int depth, int indentWidth)
{
    for(int i = 0; i < depth * indentWidth; ++i)
        out.append(' ');
}

// Strings are stored decoded: the writer re-escapes the canonical
// minimal set (mirrors Qt): '"' and '\\', the five short escapes, the
// other control characters as \u00xx; non-ASCII stays raw UTF-8.
void writeString(QByteArray& out, QByteArrayView raw)
{
    out.append('"');
    qsizetype runStart = 0;
    for(qsizetype i = 0; i < raw.size(); ++i)
    {
        const char ch     = raw[i];
        const char escape = (ch == '"')    ? '"'
                            : (ch == '\\') ? '\\'
                            : (ch == '\b') ? 'b'
                            : (ch == '\f') ? 'f'
                            : (ch == '\n') ? 'n'
                            : (ch == '\r') ? 'r'
                            : (ch == '\t') ? 't'
                                           : char(0);
        if(escape != char(0))
        {
            out.append(raw.data() + runStart, i - runStart);
            out.append('\\').append(escape);
            runStart = i + 1;
        }
        else if(quint8(ch) < 0x20)
        {
            out.append(raw.data() + runStart, i - runStart);
            static const char hexDigits[] = "0123456789abcdef";
            out.append("\\u00");
            out.append(hexDigits[(quint8(ch) >> 4) & 0xF]);
            out.append(hexDigits[quint8(ch) & 0xF]);
            runStart = i + 1;
        }
    }
    out.append(raw.data() + runStart, raw.size() - runStart);
    out.append('"');
}

void writeInteger(QByteArray& out, qint64 value)
{
    char       buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr - buffer);
}

// Non-finite doubles are written as null (mirrors Qt). Otherwise the
// shortest round-trip form is used: integral values below 2^53 are
// written as integers; for the others the shorter of the fixed and
// scientific notations wins, ties going to fixed (all verified against
// QJsonDocument::toJson, which pads the exponent to two digits).
void writeDouble(QByteArray& out, double value)
{
    if(qIsNaN(value) || qIsInf(value))
    {
        out.append("null");
        return;
    }
    if(value < 0)
        out.append('-');
    const double magnitude = value < 0 ? -value : value;
    if(magnitude < 9007199254740992.0
       && magnitude == double(qint64(magnitude)))
    {
        writeInteger(out, qint64(magnitude));
        return;
    }
    // Shortest round-trip digits, in scientific form: "d[.ddd]e±XX".
    char       buffer[64];
    const auto result
            = std::to_chars(buffer, buffer + sizeof(buffer), magnitude,
                            std::chars_format::scientific);
    const char* end       = result.ptr;
    const char* ePosition = static_cast<const char*>(
            memchr(buffer, 'e', size_t(end - buffer)));
    Q_ASSERT(ePosition != nullptr);
    // Bounded exponent parse (no NUL terminator in buffer, no atoi).
    const char* scan     = ePosition + 1;
    bool        negative = false;
    if(scan < end && (*scan == '+' || *scan == '-'))
    {
        negative = (*scan == '-');
        ++scan;
    }
    int exponent = 0;
    for(; scan < end && *scan >= '0' && *scan <= '9'; ++scan)
        exponent = exponent * 10 + (*scan - '0');
    if(negative)
        exponent = -exponent;
    // Mantissa digits, dot removed (absent when the mantissa has a
    // single digit, e.g. "1e+10").
    QByteArray      digits(buffer, ePosition - buffer);
    const qsizetype dotPosition = digits.indexOf('.');
    if(dotPosition >= 0)
        digits.remove(dotPosition, 1);
    const int count = int(digits.size());
    // Fixed notation from the same digits.
    QByteArray fixed;
    if(exponent >= 0)
    {
        if(exponent >= count - 1)
        {
            fixed = digits;
            fixed.append(QByteArray(exponent - (count - 1), '0'));
        }
        else
        {
            fixed = digits.left(exponent + 1);
            fixed.append('.');
            fixed.append(digits.mid(exponent + 1));
        }
    }
    else
    {
        fixed = "0.";
        fixed.append(QByteArray(-exponent - 1, '0'));
        fixed.append(digits);
    }
    const QByteArray scientific(buffer, end - buffer);
    if(fixed.size() <= scientific.size())
        out.append(fixed);
    else
        out.append(scientific);
}

void writeValue(QByteArray&                          out,
                const hrsd::QHrsdContainer*          container,
                const hrsd::QHrsdContainer::Element& element,
                const WriteOptions&                  options,
                int                                  level);

// Key order for sortKeys: QString comparison, i.e. UTF-16 code unit
// order — byte-identical to Qt's sorted QJsonObject output.
bool keyLess(const hrsd::QHrsdContainer* container, qsizetype a, qsizetype b)
{
    const QString keyA = QString::fromUtf8(
            container->rawView(container->elementAt(2 * a)));
    const QString keyB = QString::fromUtf8(
            container->rawView(container->elementAt(2 * b)));
    return keyA < keyB;
}

// Serializes the elements of container as an array/object body. level
// is the indentation level OF THE CONTAINER ITSELF: entries are one
// level deeper, the closing bracket comes back to level. An empty
// container is written bracket + newline + indent(level) + bracket
// (mirrors Qt, including its quirky multi-line empty containers).
void writeElements(QByteArray&                 out,
                   const hrsd::QHrsdContainer* container,
                   bool                        isObject,
                   const WriteOptions&         options,
                   int                         level)
{
    const bool      indented = options.format == QJsonDocument::Indented;
    const qsizetype count
            = isObject ? container->size() / 2 : container->size();
    if(count == 0)
    {
        if(indented)
        {
            out.append(isObject ? '{' : '[');
            out.append('\n');
            writeIndent(out, level, options.indentWidth);
            out.append(isObject ? '}' : ']');
        }
        else
        {
            out.append(isObject ? "{}" : "[]");
        }
        return;
    }
    // Sorted key order (Qt-compatible); computed lazily.
    std::vector<qsizetype> order;
    if(isObject && options.sortKeys)
    {
        order.resize(size_t(count));
        std::iota(order.begin(), order.end(), qsizetype(0));
        std::sort(order.begin(), order.end(),
                  [container](qsizetype a, qsizetype b)
                  { return keyLess(container, a, b); });
    }
    const auto pairAt = [&order](qsizetype i) -> qsizetype
    { return order.empty() ? i : order[size_t(i)]; };
    out.append(isObject ? '{' : '[');
    for(qsizetype i = 0; i < count; ++i)
    {
        const qsizetype index = pairAt(i);
        if(i > 0)
            out.append(',');
        if(indented)
        {
            out.append('\n');
            writeIndent(out, level + 1, options.indentWidth);
        }
        if(isObject)
        {
            const hrsd::QHrsdContainer::Element& keyElement
                    = container->elementAt(2 * index);
            writeString(out, container->rawView(keyElement));
            out.append(indented ? ": " : ":");
            const hrsd::QHrsdContainer::Element& valueElement
                    = container->elementAt(2 * index + 1);
            writeValue(out, container, valueElement, options, level + 1);
        }
        else
        {
            const hrsd::QHrsdContainer::Element& valueElement
                    = container->elementAt(index);
            writeValue(out, container, valueElement, options, level + 1);
        }
    }
    if(indented)
    {
        out.append('\n');
        writeIndent(out, level, options.indentWidth);
    }
    out.append(isObject ? '}' : ']');
}

void writeValue(QByteArray&                          out,
                const hrsd::QHrsdContainer*          container,
                const hrsd::QHrsdContainer::Element& element,
                const WriteOptions&                  options,
                int                                  level)
{
    switch(element.type())
    {
        case QJsonValue::Undefined:
        case QJsonValue::Null:
            out.append("null");
            return;
        case QJsonValue::Bool:
            // Inline scalars carry their payload without a container.
            out.append((container ? container->toBoolean(element)
                                  : hrsd::QHrsdContainer::payload64(element)
                                            != 0)
                               ? "true"
                               : "false");
            return;
        case QJsonValue::Integer:
            writeInteger(out,
                         container ? container->toInteger(element)
                                   : qint64(hrsd::QHrsdContainer::payload64(
                                             element)));
            return;
        case QJsonValue::Double:
            writeDouble(out,
                        container ? container->toFloat(element)
                                  : hrsd::QHrsdContainer::doubleFromPayload(
                                            hrsd::QHrsdContainer::payload64(
                                                    element)));
            return;
        case QJsonValue::String:
            writeString(out, container->rawView(element));
            return;
        case QJsonValue::Array:
        {
            const hrsd::QHrsdContainer* child = container->childAt(element);
            writeElements(out, child, false, options, level);
            return;
        }
        case QJsonValue::Object:
        {
            const hrsd::QHrsdContainer* child = container->childAt(element);
            writeElements(out, child, true, options, level);
            return;
        }
    }
    Q_ASSERT(false);
}

}  // namespace

QByteArray write(const hrsd::QHrsdContainer*          container,
                 const hrsd::QHrsdContainer::Element& element,
                 const WriteOptions&                  options)
{
    QByteArray out;
    writeValue(out, container, element, options, 0);
    return out;
}

QByteArray writeElements(const hrsd::QHrsdContainer* container,
                         bool                        isObject,
                         const WriteOptions&         options)
{
    QByteArray out;
    writeElements(out, container, isObject, options, 0);
    return out;
}

}  // namespace QJsonWriterPrivate
}  // namespace json
}  // namespace osange
