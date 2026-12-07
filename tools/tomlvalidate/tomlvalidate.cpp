// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tomlvalidate.h"

#include "qtomlarray.h"
#include "qtomldocument.h"
#include "qtomlvalue.h"
#include "qjsonarray.h"
#include "qjsonobject.h"

#include <QtCore/qregularexpression.h>

#include <cmath>
#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

constexpr int kMaxDepth = 128;  // guards against circular $ref

struct Ctx
{
    osange::json::QJsonValue    root;  // whole schema, for $ref
    QList<TomlValidate::Error>* errors = nullptr;
    int                         depth  = 0;      // $ref recursion guard
    bool                        broken = false;  // schema error occurred
    QString                     brokenMessage;

    void add(const QString& path, const QString& message)
    {
        if(errors)
            errors->append({path, message});
    }
};

// TOML date/time values count as strings (taplo convention).
QString typeOf(const QTomlValue& v)
{
    if(v.isObject())
        return u"object"_s;
    if(v.isArray())
        return u"array"_s;
    if(v.isBoolean())
        return u"boolean"_s;
    if(v.isInteger())
        return u"integer"_s;
    if(v.isDouble())
        return u"number"_s;
    if(v.isString() || v.isOffsetDateTime() || v.isLocalDateTime()
       || v.isLocalDate() || v.isLocalTime())
        return u"string"_s;
    return u"undefined"_s;
}

// True when the TOML value equals the JSON literal (enum/const keywords).
bool jsonEquals(const QTomlValue& v, const osange::json::QJsonValue& s)
{
    if(s.isBool())
        return v.isBoolean() && v.toBool() == s.toBool();
    if(s.isDouble() || s.isInteger())  // our reader keeps exact integers
        return v.isInteger() ? double(v.toInteger()) == s.toDouble()
                             : v.isDouble() && v.toDouble() == s.toDouble();
    if(s.isString())
    {
        if(v.isString())
            return v.toString() == s.toString();
        // date/time values compare through their canonical text
        return (v.isOffsetDateTime() || v.isLocalDateTime() || v.isLocalDate()
                || v.isLocalTime())
               && v.rawText() == s.toString();
    }
    if(s.isObject())
    {
        if(!v.isObject())
            return false;
        const osange::json::QJsonObject so = s.toObject();
        const QTomlObject               tv = v.toObject();
        if(so.size() != tv.size())
            return false;
        for(auto it = so.begin(); it != so.end(); ++it)
        {
            if(!tv.contains(it.key())
               || !jsonEquals(tv.value(it.key()), it.value()))
                return false;
        }
        return true;
    }
    if(s.isArray())
    {
        if(!v.isArray())
            return false;
        const osange::json::QJsonArray sa = s.toArray();
        const QTomlArray               ta = v.toArray();
        if(sa.size() != ta.size())
            return false;
        for(qsizetype i = 0; i < sa.size(); ++i)
        {
            if(!jsonEquals(ta.at(i), sa.at(i)))
                return false;
        }
        return true;
    }
    return false;  // JSON null: no TOML equivalent
}

// Resolves a local JSON pointer ("#", "#/$defs/x", "#/properties/a/0")
// against the schema root, by value.
bool resolveRef(Ctx& ctx, const QString& ref, osange::json::QJsonValue* out)
{
    osange::json::QJsonValue current = ctx.root;
    if(ref != u"#"_s && !ref.isEmpty())
    {
        if(!ref.startsWith(u"#/"_s))
        {
            ctx.broken = true;
            ctx.brokenMessage
                    = u"unsupported $ref (only local pointers #/...): %1"_s
                              .arg(ref);
            return false;
        }
        const QStringList tokens = ref.mid(2).split(u'/', Qt::KeepEmptyParts);
        for(const QString& token: tokens)
        {
            const QString key = QString(token)
                                        .replace(u"~1"_s, u"/"_s)
                                        .replace(u"~0"_s, u"~"_s);
            if(current.isObject())
            {
                const osange::json::QJsonObject object = current.toObject();
                if(!object.contains(key))
                {
                    ctx.broken        = true;
                    ctx.brokenMessage = u"$ref: unknown key '%1'"_s.arg(key);
                    return false;
                }
                current = object.value(key);
            }
            else if(current.isArray())
            {
                bool                           ok    = false;
                const qsizetype                index = key.toLongLong(&ok);
                const osange::json::QJsonArray array = current.toArray();
                if(!ok || index < 0 || index >= array.size())
                {
                    ctx.broken = true;
                    ctx.brokenMessage
                            = u"$ref: unknown index '%1'"_s.arg(key);
                    return false;
                }
                current = array.at(index);
            }
            else
            {
                ctx.broken = true;
                ctx.brokenMessage
                        = u"$ref: '%1' does not resolve to a container"_s.arg(
                                key);
                return false;
            }
        }
    }
    *out = current;
    return true;
}

bool validateValue(const QTomlValue&               value,
                   const osange::json::QJsonValue& schemaValue,
                   const QString&                  path,
                   Ctx&                            ctx);

// Validates without recording instance errors (anyOf/oneOf/not probes).
bool matches(const QTomlValue&               value,
             const osange::json::QJsonValue& schema,
             Ctx&                            ctx)
{
    Ctx probe;
    probe.root    = ctx.root;
    const bool ok = validateValue(value, schema, QString(), probe);
    if(probe.broken)  // propagate schema errors
    {
        ctx.broken        = true;
        ctx.brokenMessage = probe.brokenMessage;
    }
    return ok;
}

QString childPath(const QString& path, const QString& key)
{
    return path.isEmpty() ? key : path + u'.' + key;
}

// Keywords of the supported subset plus the standard annotation keywords
// (draft 7 / 2019-09 / 2020-12), which carry no constraint. Anything else
// is a schema error: a misspelled keyword must not be silently ignored.
bool isKnownKeyword(const QString& key)
{
    static const QSet<QString> known = {
            // constraints of the subset
            u"type"_s,
            u"enum"_s,
            u"const"_s,
            u"required"_s,
            u"properties"_s,
            u"patternProperties"_s,
            u"additionalProperties"_s,
            u"propertyNames"_s,
            u"minProperties"_s,
            u"maxProperties"_s,
            u"items"_s,
            u"prefixItems"_s,
            u"additionalItems"_s,
            u"minItems"_s,
            u"maxItems"_s,
            u"uniqueItems"_s,
            u"minLength"_s,
            u"maxLength"_s,
            u"pattern"_s,
            u"minimum"_s,
            u"maximum"_s,
            u"exclusiveMinimum"_s,
            u"exclusiveMaximum"_s,
            u"multipleOf"_s,
            u"allOf"_s,
            u"anyOf"_s,
            u"oneOf"_s,
            u"not"_s,
            u"if"_s,
            u"then"_s,
            u"else"_s,
            // schema containers and references
            u"$ref"_s,
            u"$defs"_s,
            u"definitions"_s,
            // standard annotations, no constraint
            u"$schema"_s,
            u"$id"_s,
            u"$comment"_s,
            u"title"_s,
            u"description"_s,
            u"default"_s,
            u"examples"_s,
            u"deprecated"_s,
            u"readOnly"_s,
            u"writeOnly"_s,
            u"format"_s,
            u"contentMediaType"_s,
            u"contentEncoding"_s,
    };
    return known.contains(key);
}

bool applyKeywords(const QTomlValue&                value,
                   const osange::json::QJsonObject& schema,
                   const QString&                   path,
                   Ctx&                             ctx)
{
    if(++ctx.depth > kMaxDepth)
    {
        ctx.broken        = true;
        ctx.brokenMessage = u"schema too deeply nested or circular $ref"_s;
        return false;
    }
    bool ok   = true;
    auto fail = [&](const QString& message)
    {
        ok = false;
        ctx.add(path, message);
    };

    // unknown keywords
    // ------------------------------------------------------- The subset is
    // strict: a misspelled keyword would silently weaken the validation.
    // Standard annotation keywords carry no constraint and are accepted (and
    // ignored).
    for(const QString& key: schema.keys())
    {
        if(!isKnownKeyword(key))
        {
            ctx.broken        = true;
            ctx.brokenMessage = u"unknown keyword '%1'"_s.arg(key);
            --ctx.depth;
            return false;
        }
    }

    // $ref: the rest of the object is ignored (spec: $ref cannot have
    // sibling keywords before 2019-09; we keep that simple rule)
    if(schema.contains(u"$ref"_s))
    {
        osange::json::QJsonValue target;
        if(!resolveRef(ctx, schema.value(u"$ref"_s).toString(), &target))
        {
            --ctx.depth;
            return false;
        }
        const bool result = validateValue(value, target, path, ctx);
        --ctx.depth;
        return result && !ctx.broken;
    }

    // type ------------------------------------------------------------------
    if(schema.contains(u"type"_s))
    {
        const osange::json::QJsonValue t = schema.value(u"type"_s);
        QStringList                    allowed;
        if(t.isString())
            allowed.append(t.toString());
        else if(t.isArray())
        {
            for(const osange::json::QJsonValue& item: t.toArray())
                allowed.append(item.toString());
        }
        else
        {
            ctx.broken        = true;
            ctx.brokenMessage = u"'type' must be a string or an array"_s;
            --ctx.depth;
            return false;
        }
        const QString actual = typeOf(value);
        if(!allowed.contains(actual))
        {
            // "number" accepts integers too (JSON Schema semantics)
            const bool numberOk
                    = actual == u"integer"_s && allowed.contains(u"number"_s);
            if(!numberOk)
            {
                fail(u"expected type %1, got %2"_s.arg(allowed.join(u'|'),
                                                       actual));
            }
        }
    }

    // const / enum ----------------------------------------------------------
    if(schema.contains(u"const"_s)
       && !jsonEquals(value, schema.value(u"const"_s)))
    {
        fail(u"value does not equal the const"_s);
    }
    if(schema.contains(u"enum"_s))
    {
        const osange::json::QJsonValue e = schema.value(u"enum"_s);
        if(!e.isArray())
        {
            ctx.broken        = true;
            ctx.brokenMessage = u"'enum' must be an array"_s;
            --ctx.depth;
            return false;
        }
        bool found = false;
        for(const osange::json::QJsonValue& item: e.toArray())
        {
            if(jsonEquals(value, item))
            {
                found = true;
                break;
            }
        }
        if(!found)
            fail(u"value is not one of the enum members"_s);
    }

    // object keywords -------------------------------------------------------
    if(value.isObject())
    {
        const QTomlObject object = value.toObject();

        if(schema.contains(u"required"_s))
        {
            const osange::json::QJsonValue r = schema.value(u"required"_s);
            if(!r.isArray())
            {
                ctx.broken        = true;
                ctx.brokenMessage = u"'required' must be an array"_s;
                --ctx.depth;
                return false;
            }
            for(const osange::json::QJsonValue& item: r.toArray())
            {
                const QString key = item.toString();
                if(!object.contains(key))
                    fail(u"missing required property '%1'"_s.arg(key));
            }
        }

        osange::json::QJsonObject properties;
        if(schema.contains(u"properties"_s))
        {
            if(!schema.value(u"properties"_s).isObject())
            {
                ctx.broken        = true;
                ctx.brokenMessage = u"'properties' must be an object"_s;
                --ctx.depth;
                return false;
            }
            properties = schema.value(u"properties"_s).toObject();
        }
        osange::json::QJsonObject patterns;
        if(schema.contains(u"patternProperties"_s)
           && schema.value(u"patternProperties"_s).isObject())
        {
            patterns = schema.value(u"patternProperties"_s).toObject();
        }

        for(const QString& key: object.keys())
        {
            const QString subPath = childPath(path, key);
            if(properties.contains(key))
            {
                ok = validateValue(object.value(key), properties.value(key),
                                   subPath, ctx)
                     && ok;
            }
            bool patterned = false;
            for(auto it = patterns.begin(); it != patterns.end(); ++it)
            {
                const QRegularExpression re(it.key());
                if(re.isValid() && re.match(key).hasMatch())
                {
                    patterned = true;
                    ok = validateValue(object.value(key), it.value(), subPath,
                                       ctx)
                         && ok;
                }
            }
            const bool hasAdditional
                    = schema.contains(u"additionalProperties"_s);
            if(hasAdditional && !properties.contains(key) && !patterned)
            {
                const osange::json::QJsonValue add
                        = schema.value(u"additionalProperties"_s);
                if(add.isBool())
                {
                    if(!add.toBool())
                    {
                        ok = false;
                        ctx.add(subPath,
                                u"unexpected property '%1'"_s.arg(key));
                    }
                }
                else
                {
                    ok = validateValue(object.value(key), add, subPath, ctx)
                         && ok;
                }
            }
        }

        if(schema.contains(u"propertyNames"_s))
        {
            for(const QString& key: object.keys())
            {
                const QTomlValue nameValue = QTomlValue(key);
                ok                         = validateValue(nameValue,
                                                           schema.value(u"propertyNames"_s),
                                                           childPath(path, key), ctx)
                     && ok;
            }
        }

        if(schema.contains(u"minProperties"_s)
           && object.size() < qsizetype(
                      schema.value(u"minProperties"_s).toDouble()))
            fail(u"too few properties (minimum %1)"_s.arg(
                    schema.value(u"minProperties"_s).toDouble()));
        if(schema.contains(u"maxProperties"_s)
           && object.size() > qsizetype(
                      schema.value(u"maxProperties"_s).toDouble()))
            fail(u"too many properties (maximum %1)"_s.arg(
                    schema.value(u"maxProperties"_s).toDouble()));
    }

    // array keywords --------------------------------------------------------
    if(value.isArray())
    {
        const QTomlArray array = value.toArray();

        QList<osange::json::QJsonValue> prefix;  // prefixItems (2019-09)
        if(schema.contains(u"prefixItems"_s)
           && schema.value(u"prefixItems"_s).isArray())
        {
            for(const osange::json::QJsonValue& item:
                schema.value(u"prefixItems"_s).toArray())
                prefix.append(item);
        }

        const osange::json::QJsonValue items
                = schema.contains(u"items"_s) ? schema.value(u"items"_s)
                                              : osange::json::QJsonValue();

        if(schema.contains(u"items"_s) && items.isArray())
        {
            // draft-7 tuple form
            const osange::json::QJsonArray tuple = items.toArray();
            const qsizetype n = qMin(qsizetype(tuple.size()), array.size());
            for(qsizetype i = 0; i < n; ++i)
            {
                ok = validateValue(array.at(i), tuple.at(i),
                                   u"%1[%2]"_s.arg(path).arg(i), ctx)
                     && ok;
            }
            if(schema.contains(u"additionalItems"_s))
            {
                const osange::json::QJsonValue add
                        = schema.value(u"additionalItems"_s);
                for(qsizetype i = tuple.size(); i < array.size(); ++i)
                {
                    if(add.isBool())
                    {
                        if(!add.toBool())
                            fail(u"unexpected item at index %1"_s.arg(i));
                    }
                    else
                    {
                        ok = validateValue(array.at(i), add,
                                           u"%1[%2]"_s.arg(path).arg(i), ctx)
                             && ok;
                    }
                }
            }
        }
        else
        {
            const qsizetype prefixCount
                    = qMin(qsizetype(prefix.size()), array.size());
            for(qsizetype i = 0; i < prefixCount; ++i)
            {
                ok = validateValue(array.at(i), prefix.at(i),
                                   u"%1[%2]"_s.arg(path).arg(i), ctx)
                     && ok;
            }
            // NB: in Qt 6 a default-constructed osange::json::QJsonValue is
            // Null, not Undefined, so an absent 'items' must be filtered
            // explicitly
            if(!items.isUndefined() && !items.isNull())
            {
                const qsizetype start = prefix.isEmpty() ? 0 : prefixCount;
                for(qsizetype i = start; i < array.size(); ++i)
                {
                    ok = validateValue(array.at(i), items,
                                       u"%1[%2]"_s.arg(path).arg(i), ctx)
                         && ok;
                }
            }
        }

        if(schema.contains(u"minItems"_s)
           && array.size()
                      < qsizetype(schema.value(u"minItems"_s).toDouble()))
            fail(u"too few items (minimum %1)"_s.arg(
                    schema.value(u"minItems"_s).toDouble()));
        if(schema.contains(u"maxItems"_s)
           && array.size()
                      > qsizetype(schema.value(u"maxItems"_s).toDouble()))
            fail(u"too many items (maximum %1)"_s.arg(
                    schema.value(u"maxItems"_s).toDouble()));
        if(schema.contains(u"uniqueItems"_s)
           && schema.value(u"uniqueItems"_s).toBool())
        {
            for(qsizetype i = 0; i + 1 < array.size(); ++i)
            {
                for(qsizetype j = i + 1; j < array.size(); ++j)
                {
                    if(array.at(i) == array.at(j))
                        fail(u"duplicate items at %1 and %2"_s.arg(i).arg(j));
                }
            }
        }
    }

    // string keywords -------------------------------------------------------
    if(value.isString() || value.isOffsetDateTime() || value.isLocalDateTime()
       || value.isLocalDate() || value.isLocalTime())
    {
        const QString text
                = value.isString() ? value.toString() : value.rawText();
        if(schema.contains(u"minLength"_s)
           && qsizetype(text.size())
                      < qsizetype(schema.value(u"minLength"_s).toDouble()))
            fail(u"string too short (minimum %1)"_s.arg(
                    schema.value(u"minLength"_s).toDouble()));
        if(schema.contains(u"maxLength"_s)
           && qsizetype(text.size())
                      > qsizetype(schema.value(u"maxLength"_s).toDouble()))
            fail(u"string too long (maximum %1)"_s.arg(
                    schema.value(u"maxLength"_s).toDouble()));
        if(schema.contains(u"pattern"_s))
        {
            const QRegularExpression re(
                    schema.value(u"pattern"_s).toString());
            if(!re.isValid())
            {
                ctx.broken = true;
                ctx.brokenMessage
                        = u"invalid 'pattern': %1"_s.arg(re.errorString());
                --ctx.depth;
                return false;
            }
            if(!re.match(text).hasMatch())
                fail(u"string does not match the pattern"_s);
        }
    }

    // number keywords -------------------------------------------------------
    if(value.isInteger() || value.isDouble())
    {
        const double n        = value.isInteger() ? double(value.toInteger())
                                                  : value.toDouble();
        const auto   asNumber = [&](const char* key, bool* present)
        {
            *present = schema.contains(key);
            return schema.value(key).toDouble();
        };
        bool   present;
        double bound;
        bound = asNumber("minimum", &present);
        if(present && n < bound)
            fail(u"%1 is less than the minimum %2"_s.arg(n).arg(bound));
        bound = asNumber("maximum", &present);
        if(present && n > bound)
            fail(u"%1 is greater than the maximum %2"_s.arg(n).arg(bound));
        // exclusiveMinimum/Maximum: numeric (2019-09) or boolean (draft 7)
        if(schema.contains(u"exclusiveMinimum"_s))
        {
            const osange::json::QJsonValue ex
                    = schema.value(u"exclusiveMinimum"_s);
            if(ex.isBool())
            {
                if(ex.toBool() && schema.contains(u"minimum"_s)
                   && n <= schema.value(u"minimum"_s).toDouble())
                    fail(u"%1 must be greater than the minimum %2"_s.arg(n)
                                 .arg(schema.value(u"minimum"_s).toDouble()));
            }
            else if(n <= ex.toDouble())
            {
                fail(u"%1 is not greater than %2"_s.arg(n).arg(
                        ex.toDouble()));
            }
        }
        if(schema.contains(u"exclusiveMaximum"_s))
        {
            const osange::json::QJsonValue ex
                    = schema.value(u"exclusiveMaximum"_s);
            if(ex.isBool())
            {
                if(ex.toBool() && schema.contains(u"maximum"_s)
                   && n >= schema.value(u"maximum"_s).toDouble())
                    fail(u"%1 must be less than the maximum %2"_s.arg(n).arg(
                            schema.value(u"maximum"_s).toDouble()));
            }
            else if(n >= ex.toDouble())
            {
                fail(u"%1 is not less than %2"_s.arg(n).arg(ex.toDouble()));
            }
        }
        if(schema.contains(u"multipleOf"_s))
        {
            const double m = schema.value(u"multipleOf"_s).toDouble();
            if(m > 0)
            {
                const double q = n / m;
                if(std::fabs(q - std::round(q)) > 1e-9)
                    fail(u"%1 is not a multiple of %2"_s.arg(n).arg(m));
            }
        }
    }

    // combinators -----------------------------------------------------------
    if(schema.contains(u"allOf"_s))
    {
        for(const osange::json::QJsonValue& sub:
            schema.value(u"allOf"_s).toArray())
            ok = validateValue(value, sub, path, ctx) && ok;
    }
    if(schema.contains(u"anyOf"_s))
    {
        bool any = false;
        for(const osange::json::QJsonValue& sub:
            schema.value(u"anyOf"_s).toArray())
        {
            if(matches(value, sub, ctx))
            {
                any = true;
                break;
            }
        }
        if(!any)
            fail(u"no anyOf branch matches"_s);
    }
    if(schema.contains(u"oneOf"_s))
    {
        int count = 0;
        for(const osange::json::QJsonValue& sub:
            schema.value(u"oneOf"_s).toArray())
        {
            if(matches(value, sub, ctx))
                ++count;
        }
        if(count != 1)
            fail(u"%1 oneOf branches match, expected exactly one"_s.arg(
                    count));
    }
    if(schema.contains(u"not"_s))
    {
        if(matches(value, schema.value(u"not"_s), ctx))
            fail(u"schema must not match"_s);
    }

    // conditional sub-schemas (draft 7): then/else without if are ignored,
    // as the spec requires
    if(schema.contains(u"if"_s))
    {
        const osange::json::QJsonValue ifSchema = schema.value(u"if"_s);
        if(!ifSchema.isObject() && !ifSchema.isBool())
        {
            ctx.broken = true;
            ctx.brokenMessage
                    = u"'if' must be a schema (object or boolean)"_s;
            --ctx.depth;
            return false;
        }
        const bool                     cond = matches(value, ifSchema, ctx);
        const osange::json::QJsonValue branch
                = schema.value(cond ? u"then"_s : u"else"_s);
        if(!branch.isUndefined() && !branch.isNull())
            ok = validateValue(value, branch, path, ctx) && ok;
    }

    --ctx.depth;
    return ok && !ctx.broken;
}

bool validateValue(const QTomlValue&               value,
                   const osange::json::QJsonValue& schemaValue,
                   const QString&                  path,
                   Ctx&                            ctx)
{
    if(schemaValue.isBool())
    {
        if(!schemaValue.toBool())
        {
            ctx.add(path, u"schema is false: nothing is valid"_s);
            return false;
        }
        return true;
    }
    if(!schemaValue.isObject())
    {
        ctx.broken        = true;
        ctx.brokenMessage = u"schema must be an object or a boolean"_s;
        return false;
    }
    return applyKeywords(value, schemaValue.toObject(), path, ctx);
}

}  // namespace

bool TomlValidate::validate(const QTomlDocument&               doc,
                            const osange::json::QJsonDocument& schema,
                            QList<TomlValidate::Error>*        errors)
{
    Ctx ctx;
    ctx.root            = schema.isObject()
                                  ? osange::json::QJsonValue(schema.object())
                                  : osange::json::QJsonValue(
                                 schema.isArray()
                                         ? schema.array()
                                         : osange::json::QJsonValue());
    ctx.errors          = errors;
    const bool conforms = validateValue(QTomlValue(doc.object()), ctx.root,
                                        QString(), ctx);
    if(ctx.broken)
    {
        // schema error: report it alone, with an empty path
        if(errors)
            errors->append({QString(), ctx.brokenMessage, true});
        return false;
    }
    return conforms;
}

// --- schemaFromToml
// ---------------------------------------------------------

namespace
{

constexpr qint64 kMaxExactInteger = 9007199254740992LL;  // 2^53

bool convertSchemaValue(const QTomlValue&         value,
                        osange::json::QJsonValue* out,
                        QString*                  error,
                        int                       depth)
{
    if(depth > kMaxDepth)
    {
        *error = u"schema too deeply nested"_s;
        return false;
    }
    if(value.isObject())
    {
        osange::json::QJsonObject object;
        const QTomlObject         table = value.toObject();
        for(const QString& key: table.keys())
        {
            osange::json::QJsonValue child;
            if(!convertSchemaValue(table.value(key), &child, error,
                                   depth + 1))
                return false;
            object.insert(key, child);
        }
        *out = object;
        return true;
    }
    if(value.isArray())
    {
        osange::json::QJsonArray array;
        const QTomlArray&        items = value.toArray();
        for(const QTomlValue& item: items)
        {
            osange::json::QJsonValue child;
            if(!convertSchemaValue(item, &child, error, depth + 1))
                return false;
            array.append(child);
        }
        *out = array;
        return true;
    }
    if(value.isString())
    {
        *out = value.toString();
        return true;
    }
    if(value.isBoolean())
    {
        *out = value.toBool();
        return true;
    }
    if(value.isInteger())
    {
        const qint64 v = value.toInteger();
        if(v > kMaxExactInteger || v < -kMaxExactInteger)
        {
            *error = u"integer %1 exceeds the exact JSON number range"
                     u" (|n| > 2^53)"_s.arg(v);
            return false;
        }
        *out = double(v);
        return true;
    }
    if(value.isDouble())
    {
        const double v = value.toDouble();
        if(!qIsFinite(v))
        {
            *error = u"inf/nan are not allowed in a schema"_s;
            return false;
        }
        *out = v;
        return true;
    }
    // date/time values have no JSON equivalent
    *error = u"date/time values are not allowed in a schema"_s;
    return false;
}

}  // namespace

bool TomlValidate::schemaFromToml(const QTomlDocument&         toml,
                                  osange::json::QJsonDocument* out,
                                  QString*                     errorMessage)
{
    if(!toml.isObject())
    {
        if(errorMessage)
            *errorMessage = u"invalid TOML document"_s;
        return false;
    }
    osange::json::QJsonValue root;
    QString                  error;
    if(!convertSchemaValue(QTomlValue(toml.object()), &root, &error, 0))
    {
        if(errorMessage)
            *errorMessage = error;
        return false;
    }
    *out = osange::json::QJsonDocument(root.toObject());
    return true;
}
