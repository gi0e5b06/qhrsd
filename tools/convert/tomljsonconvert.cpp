// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tomljsonconvert.h"

#include "qtomlarray.h"
#include "qhrsdcontainer_p.h"
#include "qtomlobject.h"
#include "qjsonarray.h"
#include "qjsonobject.h"

#include <QtCore/qbytearray.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace oj   = osange::json;
namespace hrsd = osange::hrsd;
using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// 2^53: the largest integers exactly representable in a JSON number (double)
constexpr double kMaxExactInteger = 9007199254740992.0;

// Depth limit of the conversion (matches the parser's nesting limit)
constexpr int kMaxDepth = 128;

// Error-path breadcrumb. Materialized into a string only when a
// conversion actually fails: building "%1.%2" eagerly for every node
// costs one QString::arg plus allocations per value on the happy path.
struct PathStep
{
    const PathStep* parent;  // null at the root
    QByteArrayView  key;     // UTF-8 key bytes (engine path)...
    const QString*  ucsKey;  // ...or a UTF-16 key (text-writer path)
    qsizetype       index;   // array index, or -1 for a key step
};

QString materializePath(const PathStep* step)
{
    if(step == nullptr)
        return QString();
    int depth = 0;
    for(const PathStep* s = step; s != nullptr; s = s->parent)
        ++depth;
    QVarLengthArray<const PathStep*, 16> chain(depth);
    for(const PathStep* s = step; s != nullptr; s = s->parent)
        chain[--depth] = s;
    QString path;
    for(const PathStep* s: chain)
    {
        if(s->index < 0)
        {
            const QString key = s->ucsKey != nullptr
                                        ? *s->ucsKey
                                        : QString::fromUtf8(s->key);
            path              = path.isEmpty() ? u".%1"_s.arg(key)
                                               : u"%1.%2"_s.arg(path, key);
        }
        else
        {
            path += u"[%1]"_s.arg(s->index);
        }
    }
    return path;
}

bool fail(const PathStep* path, const QString& reason, QString* error)
{
    const QString text = materializePath(path);
    *error = text.isEmpty() ? reason : u"%1: %2"_s.arg(text, reason);
    return false;
}

// ------------------------------------------------------------------
// TOML -> JSON value tree (used by tests and jsonToToml's counterpart)
// ------------------------------------------------------------------

bool convertToJson(const QTomlValue& value,
                   oj::QJsonValue*   out,
                   QString*          error,
                   const PathStep*   path)
{
    switch(value.type())
    {
        case QTomlValue::Undefined:
            return fail(path, u"undefined value has no JSON equivalent"_s,
                        error);
        case QTomlValue::Boolean:
            *out = oj::QJsonValue(value.toBool());
            return true;
        case QTomlValue::Integer:
        {
            const qint64 integer = value.toInteger();
            const double number  = double(integer);
            if(number < -kMaxExactInteger || number > kMaxExactInteger
               || qint64(number) != integer)
                return fail(
                        path,
                        u"integer %1 exceeds JSON (double) precision"_s.arg(
                                integer),
                        error);
            // An Integer handle (our QJsonValue extension) keeps the
            // TOML type across the round trip; the text writers emit
            // exact integer tokens for it.
            *out = oj::QJsonValue(integer);
            return true;
        }
        case QTomlValue::Float:
        {
            const double number = value.toDouble();
            if(!std::isfinite(number))
                return fail(
                        path,
                        u"float %1 has no JSON equivalent (JSON has no inf/nan)"_s
                                .arg(value.rawText()),
                        error);
            *out = oj::QJsonValue(number);
            return true;
        }
        case QTomlValue::String:
            *out = oj::QJsonValue(value.toString());
            return true;
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
            return fail(path,
                        u"date/time %1 has no JSON equivalent"_s.arg(
                                value.rawText()),
                        error);
        case QTomlValue::Array:
        {
            oj::QJsonArray array;
            qsizetype      index = 0;
            for(const QTomlValue& element: value.toArray())
            {
                const PathStep step{path, {}, nullptr, index};
                oj::QJsonValue converted;
                if(!convertToJson(element, &converted, error, &step))
                    return false;
                array.append(converted);
                ++index;
            }
            *out = oj::QJsonValue(array);
            return true;
        }
        case QTomlValue::Object:
        {
            oj::QJsonObject   object;
            const QTomlObject table = value.toObject();
            for(auto it = table.cbegin(); it != table.cend(); ++it)
            {
                const QByteArray keyBytes = it.key().toUtf8();
                const PathStep   step{path, keyBytes, nullptr, -1};
                oj::QJsonValue   converted;
                if(!convertToJson(it.value(), &converted, error, &step))
                    return false;
                object.insert(it.key(), converted);
            }
            *out = oj::QJsonValue(object);
            return true;
        }
    }
    return fail(path, u"unknown TOML value type"_s, error);
}

// ------------------------------------------------------------------
// JSON value tree -> TOML
// ------------------------------------------------------------------

bool convertToToml(const oj::QJsonValue& value,
                   QTomlValue*           out,
                   QString*              error,
                   const PathStep*       path)
{
    switch(value.type())
    {
        case oj::QJsonValue::Null:
            return fail(path, u"JSON null has no TOML equivalent"_s, error);
        case oj::QJsonValue::Undefined:
            return fail(path, u"undefined value has no TOML equivalent"_s,
                        error);
        case oj::QJsonValue::Bool:
            *out = QTomlValue(value.toBool());
            return true;
        case oj::QJsonValue::Integer:
            // Our reader keeps exact integers (qint64); no precision loss.
            *out = QTomlValue(value.toInteger());
            return true;
        case oj::QJsonValue::Double:
            // A JSON float keeps its TOML float type: TOML distinguishes
            // integers from floats, and only the JSON *syntax* (fraction
            // or exponent) told them apart — the tree already carries it
            // as a Double, so converting integral values to Integer
            // would rewrite 2.0 as 2 (and round trips would not be
            // stable for 1e15 and friends).
            *out = QTomlValue(value.toDouble());
            return true;
        case oj::QJsonValue::String:
            *out = QTomlValue(value.toString());
            return true;
        case oj::QJsonValue::Array:
        {
            QTomlArray array;
            qsizetype  index = 0;
            for(const oj::QJsonValue& element: value.toArray())
            {
                const PathStep step{path, {}, nullptr, index};
                QTomlValue     converted;
                if(!convertToToml(element, &converted, error, &step))
                    return false;
                array.append(converted);
                ++index;
            }
            *out = QTomlValue(array);
            return true;
        }
        case oj::QJsonValue::Object:
        {
            QTomlObject           table;
            const oj::QJsonObject object = value.toObject();
            for(auto it = object.begin(); it != object.end(); ++it)
            {
                const QByteArray keyBytes = it.key().toUtf8();
                const PathStep   step{path, keyBytes, nullptr, -1};
                QTomlValue       converted;
                if(!convertToToml(it.value(), &converted, error, &step))
                    return false;
                table.insert(it.key(), converted);
            }
            *out = QTomlValue(table);
            return true;
        }
    }
    return fail(path, u"unknown JSON value type"_s, error);
}

// ------------------------------------------------------------------
// Direct TOML -> JSON text writer (no oj::QJsonValue tree, no CBOR round
// trip through oj::QJsonDocument): same Indented layout as
// oj::QJsonDocument::toJson, 4-space indents, keys sorted, shortest
// round-trip doubles, raw UTF-8 strings.
// ------------------------------------------------------------------

void indentText(QByteArray* out, int depth)
{
    out->append(4 * depth, ' ');
}

// The QAnyStringView values built by toStringView()/keyView() always wrap
// UTF-8 bytes of the shared byteData: get the raw bytes back (empty view
// for the other QAnyStringView alternatives, which never occur here).
QByteArrayView rawUtf8Bytes(QAnyStringView view)
{
    return view.visit(
            [](auto v) -> QByteArrayView
            {
                using V = decltype(v);
                if constexpr(std::is_same_v<V, QUtf8StringView>)
                    return QByteArrayView(v.data(), v.size());
                else
                    return QByteArrayView();
            });
}

// Escapes the UTF-8 bytes straight into the JSON string: control
// characters and \" \\ become the usual escapes (lowercase \\u00xx hex,
// like the previous QString path), every other byte (including whole
// multi-byte sequences) is copied verbatim. One pass, no allocation.
void bytesToJsonString(QByteArrayView raw, QByteArray* out)
{
    out->append('"');
    const char*     p     = raw.data();
    const qsizetype n     = raw.size();
    qsizetype       start = 0;
    for(qsizetype i = 0; i < n; ++i)
    {
        const char* esc = nullptr;
        switch(p[i])
        {
            case '"':
                esc = "\\\"";
                break;
            case '\\':
                esc = "\\\\";
                break;
            case '\b':
                esc = "\\b";
                break;
            case '\f':
                esc = "\\f";
                break;
            case '\n':
                esc = "\\n";
                break;
            case '\r':
                esc = "\\r";
                break;
            case '\t':
                esc = "\\t";
                break;
            default:
                if(static_cast<unsigned char>(p[i]) >= 0x20)
                    continue;  // verbatim byte (part of a multi-byte
                               // sequence or printable ASCII)
                static const char hex[]  = "0123456789abcdef";
                char              buf[6] = {
                        '\\',           'u', '0', '0', hex[(p[i] >> 4) & 0xF],
                        hex[p[i] & 0xF]};
                out->append(p + start, i - start);
                out->append(buf, 6);
                start = i + 1;
                continue;
        }
        out->append(p + start, i - start);
        out->append(esc, 2);
        start = i + 1;
    }
    out->append(p + start, n - start);
    out->append('"');
}

// UTF-16 code-unit order (the order QString::operator< used in the
// previous QJsonDocument path), decoded on the fly from UTF-8 bytes: no
// allocation, and the same member order for every key, including the
// astral-vs-high-BMP corner case.
struct Utf16Units
{
    const char* p;
    const char* end;
    char16_t    pending = 0;

    explicit Utf16Units(QByteArrayView raw) :
          p(raw.data()), end(raw.data() + raw.size())
    {
    }

    char16_t next()
    {
        if(pending != 0)
        {
            const char16_t unit = pending;
            pending             = 0;
            return unit;
        }
        const unsigned char lead  = static_cast<unsigned char>(*p++);
        char32_t            cp    = lead;
        qsizetype           extra = 0;
        if(lead >= 0xF0)
        {
            cp    = lead & 0x07;
            extra = 3;
        }
        else if(lead >= 0xE0)
        {
            cp    = lead & 0x0F;
            extra = 2;
        }
        else if(lead >= 0xC0)
        {
            cp    = lead & 0x1F;
            extra = 1;
        }
        for(qsizetype i = 0; i < extra && p < end; ++i)
            cp = (cp << 6) | (static_cast<unsigned char>(*p++) & 0x3F);
        if(cp < 0x10000)
            return static_cast<char16_t>(cp);
        cp -= 0x10000;
        pending = static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
        return static_cast<char16_t>(0xD800 + (cp >> 10));
    }
};

int compareUtf16Order(QByteArrayView a, QByteArrayView b)
{
    Utf16Units ua(a);
    Utf16Units ub(b);
    while(true)
    {
        const bool endA = ua.p >= ua.end && ua.pending == 0;
        const bool endB = ub.p >= ub.end && ub.pending == 0;
        if(endA && endB)
            return 0;
        const char16_t unitA = endA ? 0 : ua.next();
        const char16_t unitB = endB ? 0 : ub.next();
        if(unitA != unitB)
            return unitA < unitB ? -1 : 1;
    }
}

// Shortest round-trip decimal, like oj::QJsonDocument's writer: no trailing
// ".0" (1.0 prints as 1), -0.0 collapses to 0, exponents as 1e+300.
void doubleToUtf8Json(double number, QByteArray* out)
{
    // Shortest round-trip form; a TOML float must survive the JSON
    // round trip, so it keeps a fractional part (to_chars gives "2" for
    // 2.0 — a JSON re-reader would turn it back into an integer).
    char buffer[64];
    auto result = std::to_chars(buffer, buffer + sizeof(buffer), number);
    QByteArray text(buffer, result.ptr - buffer);
    if(!text.contains('.') && !text.contains('e') && !text.contains('E'))
        text += ".0";
    *out += text;
}

bool writeJsonText(const QTomlValue& value,
                   int               depth,
                   QByteArray*       out,
                   QString*          error,
                   const PathStep*   path,
                   bool              compact)
{
    if(depth > kMaxDepth)
        return fail(path, u"nesting too deep for JSON output"_s, error);
    switch(value.type())
    {
        case QTomlValue::Undefined:
            return fail(path, u"undefined value has no JSON equivalent"_s,
                        error);
        case QTomlValue::Boolean:
            *out += value.toBool() ? "true" : "false";
            return true;
        case QTomlValue::Integer:
        {
            char       buffer[32];
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer),
                                              value.toInteger());
            out->append(buffer, result.ptr - buffer);
            return true;
        }
        case QTomlValue::Float:
        {
            const double number = value.toDouble();
            if(!std::isfinite(number))
                return fail(
                        path,
                        u"float %1 has no JSON equivalent (JSON has no inf/nan)"_s
                                .arg(value.rawText()),
                        error);
            if(number == 0.0)  // both 0.0 and -0.0
            {
                // Keep the float type across the JSON round trip: "0"
                // would re-parse as an integer.
                *out += number < 0 ? "-0.0" : "0.0";
                return true;
            }
            doubleToUtf8Json(number, out);
            return true;
        }
        case QTomlValue::String:
            bytesToJsonString(rawUtf8Bytes(value.toStringView()), out);
            return true;
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
            return fail(path,
                        u"date/time %1 has no JSON equivalent"_s.arg(
                                value.rawText()),
                        error);
        case QTomlValue::Array:
        {
            const QTomlArray array = value.toArray();
            if(compact)
            {
                // Single-line layout, like QJsonDocument::Compact (and
                // the default output of jq/jaq): no whitespace at all.
                *out += "[";
                qsizetype index = 0;
                for(const QTomlValue& element: array)
                {
                    if(index > 0)
                        *out += ",";
                    const PathStep step{path, {}, nullptr, index};
                    if(!writeJsonText(element, depth + 1, out, error, &step,
                                      compact))
                        return false;
                    ++index;
                }
                *out += "]";
                return true;
            }
            *out += "[";
            if(!array.isEmpty())
            {
                qsizetype index = 0;
                for(const QTomlValue& element: array)
                {
                    *out += "\n";
                    indentText(out, depth + 1);
                    const PathStep step{path, {}, nullptr, index};
                    if(!writeJsonText(element, depth + 1, out, error, &step,
                                      compact))
                        return false;
                    if(++index < array.size())
                        *out += ",";
                }
            }
            // empty containers too, like oj::QJsonDocument: "[\n<indent>]"
            *out += "\n";
            indentText(out, depth);
            *out += "]";
            return true;
        }
        case QTomlValue::Object:
        {
            // oj::QJsonObject sorts its members; keep the output
            // byte-identical to what the oj::QJsonDocument path produced.
            // Keys are written from their raw UTF-8 bytes (no QString per
            // member); the sort compares in UTF-16 code-unit order, like
            // the QString sort of the previous path.
            struct Member
            {
                QByteArrayView key;
                QTomlValue     value;
            };
            const QTomlObject object = value.toObject();
            QList<Member>     members;
            members.reserve(object.size());
            for(qsizetype i = 0; i < object.size(); ++i)
                members.append(
                        {rawUtf8Bytes(object.keyView(i)), object.valueAt(i)});
            std::sort(members.begin(), members.end(),
                      [](const Member& a, const Member& b)
                      { return compareUtf16Order(a.key, b.key) < 0; });
            if(compact)
            {
                *out += "{";
                bool first = true;
                for(const Member& member: members)
                {
                    if(!first)
                        *out += ",";
                    first = false;
                    bytesToJsonString(member.key, out);
                    *out += ":";
                    const PathStep step{path, member.key, nullptr, -1};
                    if(!writeJsonText(member.value, depth + 1, out, error,
                                      &step, compact))
                        return false;
                }
                *out += "}";
                return true;
            }
            *out += "{";
            if(!members.isEmpty())
            {
                bool first = true;
                for(const Member& member: members)
                {
                    *out += first ? "\n" : ",\n";
                    first = false;
                    indentText(out, depth + 1);
                    bytesToJsonString(member.key, out);
                    *out += ": ";
                    const PathStep step{path, member.key, nullptr, -1};
                    if(!writeJsonText(member.value, depth + 1, out, error,
                                      &step, compact))
                        return false;
                }
            }
            // empty objects too, like oj::QJsonDocument: "{\n<indent>}"
            *out += "\n";
            indentText(out, depth);
            *out += "}";
            return true;
        }
    }
    return fail(path, u"unknown TOML value type"_s, error);
}

}  // namespace

// ------------------------------------------------------------------
// Direct JSON container -> TOML container conversion (the mirror of
// writeJsonText): walks the parsed JSON engine containers and fills
// TOML containers element by element. No QJsonValue/QTomlValue
// handles, no QString for values or keys (raw UTF-8 bytes are copied
// straight into the TOML byteData); scalars are emitted as canonical
// text, which the TOML container converts (and the TOML writer
// re-formats from the payload) exactly like parser output. Output is
// byte-identical to the tree path above.
// ------------------------------------------------------------------

namespace
{

struct ContainerTotals
{
    qsizetype elements = 0;  // TOML slots (keys + values)
    qsizetype children = 0;  // child containers (arrays/tables)
    qsizetype bytes    = 0;  // byteData budget (statistical)
};

void countJsonContainer(const hrsd::QHrsdContainer& jc,
                        bool                        isObject,
                        ContainerTotals&            totals)
{
    const qsizetype count = isObject ? jc.size() / 2 : jc.size();
    for(qsizetype i = 0; i < count; ++i)
    {
        if(isObject)
        {
            ++totals.elements;  // key slot
            const QByteArrayView key = jc.rawView(jc.elementAt(2 * i));
            totals.bytes += key.size();
        }
        const hrsd::QHrsdContainer::Element& e
                = jc.elementAt(isObject ? 2 * i + 1 : i);
        ++totals.elements;
        switch(e.type())
        {
            case oj::QJsonValue::String:
                totals.bytes += jc.rawView(e).size();
                break;
            case oj::QJsonValue::Array:
            case oj::QJsonValue::Object:
                ++totals.children;
                countJsonContainer(*jc.childAt(e),
                                   e.type() == oj::QJsonValue::Object,
                                   totals);
                break;
            default:
                totals.bytes += 24;  // scalar text budget
                break;
        }
    }
}

bool jsonContainerToToml(const hrsd::QHrsdContainer& jc,
                         bool                        isObject,
                         hrsd::QHrsdContainer*       tc,
                         const PathStep*             path,
                         QString*                    error);

bool jsonValueToToml(const hrsd::QHrsdContainer&          jc,
                     const hrsd::QHrsdContainer::Element& e,
                     hrsd::QHrsdContainer*                tc,
                     const PathStep*                      path,
                     QString*                             error)
{
    switch(e.type())
    {
        case oj::QJsonValue::Null:
        case oj::QJsonValue::Undefined:
            return fail(path, u"JSON null has no TOML equivalent"_s, error);
        case oj::QJsonValue::Bool:
        {
            const char* text = jc.toBoolean(e) ? "true" : "false";
            tc->appendRaw(QTomlValue::Boolean, text,
                          quint32(std::strlen(text)));
            return true;
        }
        case oj::QJsonValue::Integer:
        {
            char       buffer[32];
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer),
                                              jc.toInteger(e));
            tc->appendRaw(QTomlValue::Integer, buffer,
                          quint32(result.ptr - buffer));
            return true;
        }
        case oj::QJsonValue::Double:
        {
            // Same rule as the tree path: a JSON double stays a TOML
            // float. to_chars may produce "2" for 2.0 — that would be an
            // Integer on re-parse, so force a fractional or exponent
            // part (TOML requires one, like the tree path's writer).
            const double number = jc.toFloat(e);
            char         buffer[64];
            const auto   result
                    = std::to_chars(buffer, buffer + sizeof(buffer), number);
            QByteArray text(buffer, result.ptr - buffer);
            if(!text.contains('.') && !text.contains('e')
               && !text.contains('E'))
                text += ".0";
            tc->appendRaw(QTomlValue::Float, text.constData(),
                          quint32(text.size()));
            return true;
        }
        case oj::QJsonValue::String:
        {
            // The JSON reader stores decoded UTF-8; the TOML container's
            // canonical form is the same bytes: straight copy.
            const QByteArrayView raw = jc.rawView(e);
            tc->appendRaw(QTomlValue::String, raw.data(),
                          quint32(raw.size()));
            return true;
        }
        case oj::QJsonValue::Array:
        {
            auto* child = new hrsd::QHrsdContainer;
            if(!jsonContainerToToml(*jc.childAt(e), false, child, path,
                                    error))
            {
                delete child;
                return false;
            }
            tc->appendChild(QTomlValue::Array, child);
            return true;
        }
        case oj::QJsonValue::Object:
        {
            auto* child = new hrsd::QHrsdContainer;
            if(!jsonContainerToToml(*jc.childAt(e), true, child, path, error))
            {
                delete child;
                return false;
            }
            tc->appendChild(QTomlValue::Object, child);
            return true;
        }
    }
    Q_UNREACHABLE();
}

bool jsonContainerToToml(const hrsd::QHrsdContainer& jc,
                         bool                        isObject,
                         hrsd::QHrsdContainer*       tc,
                         const PathStep*             path,
                         QString*                    error)
{
    const qsizetype count = isObject ? jc.size() / 2 : jc.size();
    for(qsizetype i = 0; i < count; ++i)
    {
        if(isObject)
        {
            // Keys are the same decoded UTF-8 bytes on both sides.
            const QByteArrayView key = jc.rawView(jc.elementAt(2 * i));
            tc->appendRaw(QTomlValue::String, key.data(),
                          quint32(key.size()));
            const PathStep step{path, key, nullptr, -1};
            if(!jsonValueToToml(jc, jc.elementAt(2 * i + 1), tc, &step,
                                error))
                return false;
        }
        else
        {
            const PathStep step{path, {}, nullptr, i};
            if(!jsonValueToToml(jc, jc.elementAt(i), tc, &step, error))
                return false;
        }
    }
    return true;
}

}  // namespace

bool TomlJsonConvert::tomlToJson(const QTomlValue& value,
                                 oj::QJsonValue*   out,
                                 QString*          error)
{
    return convertToJson(value, out, error, nullptr);
}

bool TomlJsonConvert::tomlToJsonText(const QTomlValue& value,
                                     QByteArray*       out,
                                     QString*          error,
                                     bool              compact)
{
    out->clear();
    return writeJsonText(value, 0, out, error, nullptr, compact);
}

bool TomlJsonConvert::jsonToToml(const oj::QJsonValue& value,
                                 QTomlValue*           out,
                                 QString*              error)
{
    return convertToToml(value, out, error, nullptr);
}

bool TomlJsonConvert::jsonToToml(const oj::QJsonDocument& document,
                                 QTomlValue*              out,
                                 QString*                 error)
{
    *out = QTomlValue();
    // The document container wraps the root in element 0.
    const hrsd::QHrsdContainer* docContainer
            = hrsd::QHrsdContainer::ofDocument(document);
    const hrsd::QHrsdContainer::Element& rootElement
            = docContainer->elementAt(0);
    if(rootElement.type() != oj::QJsonValue::Object)
    {
        // A TOML document is always a table (same message as the caller
        // side used to print).
        *error = rootElement.type() == oj::QJsonValue::Array
                         ? u"the TOML root must be a table, not an array"_s
                         : u"the TOML root must be a table, not a scalar/null"_s;
        return false;
    }
    const hrsd::QHrsdContainer* jsonRoot = docContainer->childAt(rootElement);
    ContainerTotals             totals;
    countJsonContainer(*jsonRoot, true, totals);
    // Heap-allocated: appendChild adopts the pointer (ref-counted).
    auto* tomlRoot = new hrsd::QHrsdContainer;
    tomlRoot->reserveParse(totals.elements, totals.children, totals.bytes);
    if(!jsonContainerToToml(*jsonRoot, true, tomlRoot, nullptr, error))
    {
        delete tomlRoot;
        return false;
    }
    // Wrap the root table into a value (shares the container).
    hrsd::QHrsdContainer wrapper;
    wrapper.appendChild(QTomlValue::Object, tomlRoot);
    *out = wrapper.tomlValueFromElement(0);
    return true;
}
