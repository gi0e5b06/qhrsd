// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlarray.h"
#include "qtomlobject.h"
#include "qtomlwriter_p.h"
#include "tqeval_p.h"

#include <QtCore/qregularexpression.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace TqHelpers
{

QString typeName(const QTomlValue& value)
{
    switch(value.type())
    {
        case QTomlValue::Undefined:
            return u"null"_s;
        case QTomlValue::Boolean:
            return u"boolean"_s;
        case QTomlValue::Integer:
        case QTomlValue::Float:
            return u"number"_s;
        case QTomlValue::String:
            return u"string"_s;
        case QTomlValue::OffsetDateTime:
            return u"datetime"_s;
        case QTomlValue::LocalDateTime:
            return u"datetime-local"_s;
        case QTomlValue::LocalDate:
            return u"date-local"_s;
        case QTomlValue::LocalTime:
            return u"time-local"_s;
        case QTomlValue::Array:
            return u"array"_s;
        case QTomlValue::Object:
            return u"object"_s;
    }
    return u"null"_s;
}

// jq type ordering: null < false < true < numbers < strings < arrays <
// objects
static int typeRank(const QTomlValue& value)
{
    switch(value.type())
    {
        case QTomlValue::Undefined:
            return 0;
        case QTomlValue::Boolean:
            return value.toBool() ? 2 : 1;
        case QTomlValue::Integer:
        case QTomlValue::Float:
            return 3;
        case QTomlValue::String:
            return 4;
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
            return 4;  // dates order like strings
        case QTomlValue::Array:
            return 5;
        case QTomlValue::Object:
            return 6;
    }
    return 0;
}

static QString sortKeyText(const QTomlValue& value)
{
    switch(value.type())
    {
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
            return value.rawText();
        default:
            return value.toString();
    }
}

int cmpValues(const QTomlValue& a, const QTomlValue& b)
{
    const int ra = typeRank(a);
    const int rb = typeRank(b);
    if(ra != rb)
        return ra < rb ? -1 : 1;
    switch(a.type())
    {
        case QTomlValue::Undefined:
        case QTomlValue::Boolean:
            return 0;
        case QTomlValue::Integer:
        case QTomlValue::Float:
        {
            if(a.type() == QTomlValue::Integer
               && b.type() == QTomlValue::Integer)
            {
                const qint64 x = a.toInteger();
                const qint64 y = b.toInteger();
                return x < y ? -1 : x > y ? 1 : 0;
            }
            const double x = a.type() == QTomlValue::Integer ? a.toInteger()
                                                             : a.toDouble();
            const double y = b.type() == QTomlValue::Integer ? b.toInteger()
                                                             : b.toDouble();
            return x < y ? -1 : x > y ? 1 : 0;
        }
        case QTomlValue::String:
        case QTomlValue::OffsetDateTime:
        case QTomlValue::LocalDateTime:
        case QTomlValue::LocalDate:
        case QTomlValue::LocalTime:
        {
            const int c = sortKeyText(a).compare(sortKeyText(b));
            return c < 0 ? -1 : c > 0 ? 1 : 0;
        }
        case QTomlValue::Array:
        {
            const QTomlArray x = a.toArray();
            const QTomlArray y = b.toArray();
            const qsizetype  n = qMin(x.size(), y.size());
            for(qsizetype i = 0; i < n; ++i)
            {
                const int c = cmpValues(x.at(i), y.at(i));
                if(c != 0)
                    return c;
            }
            return x.size() < y.size() ? -1 : x.size() > y.size() ? 1 : 0;
        }
        case QTomlValue::Object:
        {
            const QTomlObject x  = a.toObject();
            const QTomlObject y  = b.toObject();
            QStringList       kx = x.keys();
            QStringList       ky = y.keys();
            kx.sort();
            ky.sort();
            if(kx != ky)
            {
                const int c = kx.join(u'\0').compare(ky.join(u'\0'));
                return c < 0 ? -1 : 1;
            }
            for(const QString& key: kx)
            {
                const int c = cmpValues(x.value(key), y.value(key));
                if(c != 0)
                    return c;
            }
            return 0;
        }
    }
    return 0;
}

bool valuesEqual(const QTomlValue& a, const QTomlValue& b)
{
    return cmpValues(a, b) == 0;
}

bool isTruthy(const QTomlValue& value)
{
    // Only false and null are falsy in jq
    if(value.isUndefined())
        return false;
    if(value.isBoolean())
        return value.toBool();
    return true;
}

QTomlValue numberValue(double value)
{
    if(std::floor(value) == value && std::fabs(value) < 9.0e15)
        return QTomlValue(qint64(value));
    return QTomlValue(value);
}

QTomlValue arrayValue(const QList<QTomlValue>& items)
{
    QTomlArray array;
    for(const QTomlValue& item: items)
        array.append(item);
    return QTomlValue(array);
}

QTomlValue applyOperator(QChar op, const QTomlValue& a, const QTomlValue& b)
{
    const bool numA = a.type() == QTomlValue::Integer
                      || a.type() == QTomlValue::Float;
    const bool numB = b.type() == QTomlValue::Integer
                      || b.type() == QTomlValue::Float;
    if(op == u'+')
    {
        if(a.isUndefined())
            return b;
        if(b.isUndefined())
            return a;
        if(numA && numB)
            return numApply(op, a, b);
        if(a.isString() && b.isString())
            return QTomlValue(a.toString() + b.toString());
        if(a.isArray() && b.isArray())
        {
            QTomlArray array = a.toArray();
            for(const QTomlValue& v: b.toArray())
                array.append(v);
            return QTomlValue(array);
        }
        if(a.isObject() && b.isObject())
        {
            QTomlObject       table = a.toObject();
            const QTomlObject bt    = b.toObject();
            for(auto it = bt.cbegin(); it != bt.cend(); ++it)
                table.insert(it.key(), it.value());
            return QTomlValue(table);
        }
    }
    if(op == u'-')
    {
        if(numA && numB)
            return numApply(op, a, b);
        if(a.isArray() && b.isArray())
        {
            QTomlArray array = a.toArray();
            for(const QTomlValue& v: b.toArray())
            {
                for(qsizetype i = array.size() - 1; i >= 0; --i)
                {
                    if(valuesEqual(array.at(i), v))
                        array.removeAt(i);
                }
            }
            return QTomlValue(array);
        }
    }
    if(op == u'*')
    {
        if(numA && numB)
            return numApply(op, a, b);
        if(a.isString() && b.type() == QTomlValue::Integer)
        {
            const qint64 n = b.toInteger();
            if(n <= 0)
                return QTomlValue();
            return QTomlValue(a.toString().repeated(int(n)));
        }
    }
    if(op == u'/')
    {
        if(numA && numB)
            return numApply(op, a, b);
        if(a.isString() && b.isString())
        {
            QTomlArray        array;
            const QStringList parts = a.toString().split(b.toString());
            for(const QString& part: parts)
                array.append(QTomlValue(part));
            return QTomlValue(array);
        }
    }
    if(op == u'%' && a.type() == QTomlValue::Integer
       && b.type() == QTomlValue::Integer)
    {
        if(b.toInteger() == 0)
            throw TqEvalError{
                    u"%1 and %2 cannot be divided because the divisor is zero"_s
                            .arg(typeName(a), typeName(b))};
        return QTomlValue(a.toInteger() % b.toInteger());
    }
    throw TqEvalError{u"%1 (%2) and %3 (%4) cannot be %5"_s.arg(
            toText(a), typeName(a), toText(b), typeName(b),
            op == u'+'   ? u"added"_s
            : op == u'-' ? u"subtracted"_s
            : op == u'*' ? u"multiplied"_s
                         : u"divided"_s)};
}

QTomlValue numApply(QChar op, const QTomlValue& a, const QTomlValue& b)
{
    if(a.type() == QTomlValue::Integer && b.type() == QTomlValue::Integer)
    {
        const qint64 x = a.toInteger();
        const qint64 y = b.toInteger();
        switch(op.unicode())
        {
            case u'+':
                if((y > 0 && x > std::numeric_limits<qint64>::max() - y)
                   || (y < 0 && x < std::numeric_limits<qint64>::min() - y))
                    return QTomlValue(double(x) + double(y));
                return QTomlValue(x + y);
            case u'-':
                if((y < 0 && x > std::numeric_limits<qint64>::max() + y)
                   || (y > 0 && x < std::numeric_limits<qint64>::min() + y))
                    return QTomlValue(double(x) - double(y));
                return QTomlValue(x - y);
            case u'*':
            {
                if(x != 0 && y != 0
                   && (std::abs(x)
                       > std::numeric_limits<qint64>::max() / std::abs(y)))
                    return QTomlValue(double(x) * double(y));
                return QTomlValue(x * y);
            }
            case u'/':
                if(y == 0)
                    throw TqEvalError{
                            u"%1 and %2 cannot be divided because the divisor is zero"_s
                                    .arg(typeName(a), typeName(b))};
                if(x % y == 0)
                    return QTomlValue(x / y);
                return QTomlValue(double(x) / double(y));
            default:
                break;
        }
    }
    const double x
            = a.type() == QTomlValue::Integer ? a.toInteger() : a.toDouble();
    const double y
            = b.type() == QTomlValue::Integer ? b.toInteger() : b.toDouble();
    switch(op.unicode())
    {
        case u'+':
            return numberValue(x + y);
        case u'-':
            return numberValue(x - y);
        case u'*':
            return numberValue(x * y);
        case u'/':
            if(y == 0.0)
                throw TqEvalError{
                        u"%1 and %2 cannot be divided because the divisor is zero"_s
                                .arg(typeName(a), typeName(b))};
            return numberValue(x / y);
        default:
            break;
    }
    throw TqEvalError{u"invalid numeric operation"_s};
}

QString toText(const QTomlValue& value)
{
    if(value.isUndefined())
        return u"null"_s;
    return QTomlWriter::writeValue(value);
}

QByteArray toTextBytes(const QTomlValue& value)
{
    if(value.isUndefined())
        return QByteArrayLiteral("null");
    return QTomlWriter::writeValueBytes(value);
}

}  // namespace TqHelpers

// ---------------------------------------------------------------- evaluation

QList<QTomlValue> TqEval::run(const QTomlFilter::Node& node,
                              const QTomlValue&        input,
                              QString*                 runtimeError,
                              const QTomlValue&        args)
{
    if(runtimeError)
        runtimeError->clear();
    TqEval evaluator;
    evaluator.m_args = args;
    try
    {
        return evaluator.eval(node, input);
    }
    catch(const TqEvalError& error)
    {
        if(runtimeError)
            *runtimeError = error.message;
        return {};
    }
}

QList<QTomlValue> TqEval::eval(const QTomlFilter::Node& node,
                               const QTomlValue&        input)
{
    using K = QTomlFilter::Node::Kind;
    switch(node.kind)
    {
        case K::Identity:
            return {input};
        case K::Literal:
            return {node.literal};
        case K::Field:
            return evalField(node, input);
        case K::Index:
            return evalIndex(node, input);
        case K::Iterate:
            return evalIterate(node, input);
        case K::Optional:
        {
            try
            {
                return eval(node.children.first(), input);
            }
            catch(const TqEvalError&)
            {
                return {};
            }
        }
        case K::Comma:
        {
            QList<QTomlValue> out = eval(node.children.at(0), input);
            out.append(eval(node.children.at(1), input));
            return out;
        }
        case K::Pipe:
        {
            QList<QTomlValue>       out;
            const QList<QTomlValue> lefts = eval(node.children.at(0), input);
            for(const QTomlValue& left: lefts)
                out.append(eval(node.children.at(1), left));
            return out;
        }
        case K::Alternative:
        {
            QList<QTomlValue> out;
            try
            {
                const QList<QTomlValue> lefts
                        = eval(node.children.at(0), input);
                for(const QTomlValue& left: lefts)
                {
                    if(TqHelpers::isTruthy(left))
                        out.append(left);
                }
            }
            catch(const TqEvalError&)
            {
                // errors on the left side fall through to the right side
            }
            if(out.isEmpty())
                out = eval(node.children.at(1), input);
            return out;
        }
        case K::Or:
            return evalLogical(node, input, true);
        case K::And:
            return evalLogical(node, input, false);
        case K::Compare:
            return evalCompare(node, input);
        case K::Arithmetic:
            return evalArithmetic(node, input);
        case K::Negate:
        {
            QList<QTomlValue> out;
            for(const QTomlValue& v: eval(node.children.first(), input))
            {
                if(v.type() != QTomlValue::Integer
                   && v.type() != QTomlValue::Float)
                    throw TqEvalError{u"%1 (%2) cannot be negated"_s.arg(
                            TqHelpers::toText(v), TqHelpers::typeName(v))};
                if(v.type() == QTomlValue::Integer)
                    out.append(QTomlValue(-v.toInteger()));
                else
                    out.append(QTomlValue(-v.toDouble()));
            }
            return out;
        }
        case K::ArrayConstruct:
        {
            QTomlArray array;
            if(!node.children.isEmpty())
            {
                for(const QTomlValue& v: eval(node.children.first(), input))
                    array.append(v);
            }
            return {QTomlValue(array)};
        }
        case K::ObjectConstruct:
            return evalObjectConstruct(node, input);
        case K::If:
            return evalIf(node, input);
        case K::FuncCall:
            return callFunction(node, input);
    }
    throw TqEvalError{u"unhandled node kind"_s};
}

QList<QTomlValue> TqEval::evalLogical(const QTomlFilter::Node& node,
                                      const QTomlValue&        input,
                                      bool                     isOr)
{
    QList<QTomlValue> out;
    for(const QTomlValue& a: eval(node.children.at(0), input))
    {
        const bool ta = TqHelpers::isTruthy(a);
        // short-circuit: 'or' keeps truthy left, 'and' keeps falsy left
        if(ta == isOr)
        {
            out.append(QTomlValue(ta));
            continue;
        }
        for(const QTomlValue& b: eval(node.children.at(1), input))
            out.append(QTomlValue(TqHelpers::isTruthy(b)));
    }
    return out;
}

QList<QTomlValue> TqEval::evalField(const QTomlFilter::Node& node,
                                    const QTomlValue&        input)
{
    QList<QTomlValue> out;
    for(const QTomlValue& base: eval(node.children.first(), input))
    {
        if(base.isUndefined())
        {
            out.append(QTomlValue());  // null.a is null in jq
        }
        else if(base.isObject())
        {
            out.append(
                    base.toObject().value(node.name));  // missing key: null
        }
        else
        {
            throw TqEvalError{u"Cannot index %1 with \"%2\""_s.arg(
                    TqHelpers::typeName(base), node.name)};
        }
    }
    return out;
}

QList<QTomlValue> TqEval::evalIndex(const QTomlFilter::Node& node,
                                    const QTomlValue&        input)
{
    QList<QTomlValue>       out;
    const QList<QTomlValue> bases = eval(node.children.at(0), input);
    for(const QTomlValue& base: bases)
    {
        for(const QTomlValue& index: eval(node.children.at(1), input))
        {
            if(index.isString())
            {
                if(base.isObject())
                    out.append(base.toObject().value(index.toString()));
                else if(base.isUndefined())
                    out.append(QTomlValue());
                else
                    throw TqEvalError{u"Cannot index %1 with \"%2\""_s.arg(
                            TqHelpers::typeName(base), index.toString())};
            }
            else if(index.type() == QTomlValue::Integer)
            {
                const qint64 i = index.toInteger();
                if(base.isArray())
                {
                    const QTomlArray array = base.toArray();
                    qint64           n     = i;
                    if(n < 0)
                        n += array.size();
                    out.append(n >= 0 && n < array.size() ? array.at(n)
                                                          : QTomlValue());
                }
                else if(base.isUndefined())
                {
                    out.append(QTomlValue());
                }
                else
                {
                    throw TqEvalError{u"Cannot index %1 with number"_s.arg(
                            TqHelpers::typeName(base))};
                }
            }
            else
            {
                throw TqEvalError{u"Cannot index %1 with %2"_s.arg(
                        TqHelpers::typeName(base),
                        TqHelpers::typeName(index))};
            }
        }
    }
    return out;
}

QList<QTomlValue> TqEval::evalIterate(const QTomlFilter::Node& node,
                                      const QTomlValue&        input)
{
    QList<QTomlValue> out;
    for(const QTomlValue& base: eval(node.children.first(), input))
    {
        if(base.isArray())
        {
            for(const QTomlValue& element: base.toArray())
                out.append(element);
        }
        else if(base.isObject())
        {
            const QTomlObject bt = base.toObject();
            for(auto it = bt.cbegin(); it != bt.cend(); ++it)
                out.append(it.value());
        }
        else
        {
            throw TqEvalError{u"Cannot iterate over %1"_s.arg(
                    TqHelpers::typeName(base))};
        }
    }
    return out;
}

QList<QTomlValue> TqEval::evalCompare(const QTomlFilter::Node& node,
                                      const QTomlValue&        input)
{
    QList<QTomlValue> out;
    const QChar       op = node.op;
    const QChar second   = node.name.isEmpty() ? QChar() : node.name.at(0);
    for(const QTomlValue& a: eval(node.children.at(0), input))
    {
        for(const QTomlValue& b: eval(node.children.at(1), input))
        {
            bool result = false;
            if(op == u'=')
            {
                result = TqHelpers::valuesEqual(a, b);
            }
            else if(op == u'!')
            {
                result = !TqHelpers::valuesEqual(a, b);
            }
            else
            {
                const int c = TqHelpers::cmpValues(a, b);
                if(op == u'<')
                    result = second == u'=' ? c <= 0 : c < 0;
                else
                    result = second == u'=' ? c >= 0 : c > 0;
            }
            out.append(QTomlValue(result));
        }
    }
    return out;
}

QList<QTomlValue> TqEval::evalArithmetic(const QTomlFilter::Node& node,
                                         const QTomlValue&        input)
{
    QList<QTomlValue> out;
    for(const QTomlValue& a: eval(node.children.at(0), input))
    {
        for(const QTomlValue& b: eval(node.children.at(1), input))
            out.append(TqHelpers::applyOperator(node.op, a, b));
    }
    return out;
}

QList<QTomlValue> TqEval::evalObjectConstruct(const QTomlFilter::Node& node,
                                              const QTomlValue&        input)
{
    // Cartesian product over the outputs of each entry, like jq
    QList<QList<QTomlValue>> keyStream;
    QList<QList<QTomlValue>> valueStream;
    for(const auto& entry: node.pairs)
    {
        keyStream.append(eval(entry.first, input));
        valueStream.append(eval(entry.second, input));
        if(keyStream.last().isEmpty() || valueStream.last().isEmpty())
            return {};
    }
    QList<QList<QTomlValue>> combos = {{}};
    for(qsizetype i = 0; i < node.pairs.size(); ++i)
    {
        QList<QList<QTomlValue>> next;
        for(const QList<QTomlValue>& combo: combos)
        {
            for(const QTomlValue& k: keyStream.at(i))
            {
                for(const QTomlValue& v: valueStream.at(i))
                {
                    QList<QTomlValue> copy = combo;
                    copy.append(k);
                    copy.append(v);
                    next.append(copy);
                }
            }
        }
        combos = next;
    }
    QList<QTomlValue> out;
    for(const QList<QTomlValue>& combo: combos)
    {
        QTomlObject table;
        for(qsizetype i = 0; i < combo.size(); i += 2)
        {
            if(!combo.at(i).isString())
                throw TqEvalError{u"Object keys must be strings"_s};
            table.insert(combo.at(i).toString(), combo.at(i + 1));
        }
        out.append(QTomlValue(table));
    }
    return out;
}

QList<QTomlValue> TqEval::evalIf(const QTomlFilter::Node& node,
                                 const QTomlValue&        input)
{
    QList<QTomlValue> out;
    for(const QTomlValue& cond: eval(node.children.at(0), input))
    {
        const QTomlFilter::Node& branch = TqHelpers::isTruthy(cond)
                                                  ? node.children.at(1)
                                                  : node.children.at(2);
        out.append(eval(branch, input));
    }
    return out;
}

// ----------------------------------------------------------------- builtins

static void recurseCollect(const QTomlValue& value, QList<QTomlValue>& out)
{
    out.append(value);
    if(value.isArray())
    {
        for(const QTomlValue& element: value.toArray())
            recurseCollect(element, out);
    }
    else if(value.isObject())
    {
        const QTomlObject vt = value.toObject();
        for(auto it = vt.cbegin(); it != vt.cend(); ++it)
            recurseCollect(it.value(), out);
    }
}

QList<QTomlValue> TqEval::callFunction(const QTomlFilter::Node& node,
                                       const QTomlValue&        input)
{
    const QString& name = node.name;
    // sort_by family and map apply their argument per element, so their
    // argument must NOT be pre-evaluated on the whole input
    const bool lazyArgs = name == u"sort_by" || name == u"min_by"
                          || name == u"max_by" || name == u"group_by"
                          || name == u"unique_by" || name == u"map"
                          || name == u"with_entries" || name == u"walk";
    QList<QList<QTomlValue>> argResults;
    if(!lazyArgs)
    {
        argResults.reserve(node.children.size());
        for(const QTomlFilter::Node& arg: node.children)
            argResults.append(eval(arg, input));
    }

    if(name == u"empty")
        return {};
    if(name == u"error")
    {
        QString message;
        if(!argResults.isEmpty())
        {
            if(argResults.first().isEmpty())
                throw TqEvalError{u"null (null) cannot be raised"_s};
            message = TqHelpers::toText(argResults.first().first());
        }
        else
        {
            message = TqHelpers::toText(input);
        }
        throw TqEvalError{message};
    }
    if(name == u"not")
        return {QTomlValue(!TqHelpers::isTruthy(input))};
    if(name == u"type")
        return {QTomlValue(TqHelpers::typeName(input))};
    if(name == u"tostring" || name == u"tojson")
    {
        if(name == u"tostring" && (input.isString()))
            return {input};
        return {QTomlValue(TqHelpers::toText(input))};
    }
    if(name == u"values")
    {
        // select(. != null)
        return input.isUndefined() ? QList<QTomlValue>{}
                                   : QList<QTomlValue>{input};
    }
    if(name == u"length")
        return {lengthValue(input)};
    if(name == u"keys")
        return {keysValue(input)};
    if(name == u"add")
        return {addValue(input)};
    if(name == u"any" || name == u"all")
        return {anyAllValue(name, node.children, argResults, input)};
    if(name == u"first" || name == u"last")
        return firstLast(name, node.children, argResults, input);
    if(name == u"sort" || name == u"unique" || name == u"min"
       || name == u"max" || name == u"reverse")
        return sortFamily(name, input);
    if(name == u"sort_by" || name == u"min_by" || name == u"max_by"
       || name == u"group_by" || name == u"unique_by")
    {
        // Evaluate the key filter on every element of the input array; jq
        // compares the array [f] of all outputs, not just the first one
        if(!input.isArray())
            throw TqEvalError{u"Cannot iterate over %1"_s.arg(
                    TqHelpers::typeName(input))};
        QList<QTomlValue> keys;
        for(const QTomlValue& element: input.toArray())
        {
            QTomlArray outputs;
            for(const QTomlValue& value: eval(node.children.first(), element))
                outputs.append(value);
            keys.append(QTomlValue(outputs));
        }
        return byFamily(name, keys, input);
    }
    if(name == u"map")
    {
        if(!input.isArray() && !input.isObject())
            throw TqEvalError{u"Cannot iterate over %1"_s.arg(
                    TqHelpers::typeName(input))};
        QList<QTomlValue> results;
        if(input.isArray())
        {
            for(const QTomlValue& element: input.toArray())
                results.append(eval(node.children.first(), element));
        }
        else
        {
            const QTomlObject it_ = input.toObject();
            for(auto it = it_.cbegin(); it != it_.cend(); ++it)
                results.append(eval(node.children.first(), it.value()));
        }
        return mapValue(results, input);
    }
    if(name == u"select")
    {
        if(node.children.isEmpty())
            throw TqEvalError{u"select requires a filter argument"_s};
        return selectValue(argResults.first(), input);
    }
    if(name == u"flatten")
        return {flattenValue(argResults, input)};
    if(name == u"has")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"has requires an argument"_s};
        return {hasValue(argResults.first(), input)};
    }
    if(name == u"floor" || name == u"ceil" || name == u"fabs"
       || name == u"sqrt")
        return {mathValue(name, input)};
    if(name == u"tonumber")
        return {toNumber(input)};
    if(name == u"join")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"join requires a separator"_s};
        return {joinValue(argResults.first(), input)};
    }
    if(name == u"split")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"split requires a separator"_s};
        return {splitValue(argResults.first(), input)};
    }
    if(name == u"ltrimstr" || name == u"rtrimstr")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"%1 requires a string argument"_s.arg(name)};
        return {trimStr(name, argResults.first(), input)};
    }
    if(name == u"startswith" || name == u"endswith")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"%1 requires a string argument"_s.arg(name)};
        return {startsWithEndsWith(name, argResults.first(), input)};
    }
    if(name == u"ascii_downcase" || name == u"ascii_upcase")
        return {changeCase(name, input)};
    if(name == u"test")
        return {testValue(argResults, input)};
    if(name == u"range")
        return rangeFunction(argResults);
    if(name == u"recurse" && node.children.isEmpty())
    {
        QList<QTomlValue> out;
        recurseCollect(input, out);
        return out;
    }
    if(name == u"ARGS")
        return {m_args};
    if(name == u"to_entries")
        return {entriesValue(input)};
    if(name == u"from_entries")
        return {fromEntriesValue(input)};
    if(name == u"with_entries")
    {
        if(node.children.isEmpty())
            throw TqEvalError{u"with_entries requires a filter argument"_s};
        // with_entries(f) = to_entries | map(f) | from_entries
        const QTomlValue entries = entriesValue(input);
        return {fromEntriesValue(TqHelpers::arrayValue(
                mapEntries(node.children.first(), entries)))};
    }
    if(name == u"walk")
    {
        if(node.children.isEmpty())
            throw TqEvalError{u"walk requires a filter argument"_s};
        return walkFunction(node.children.first(), input);
    }
    if(name == u"keys_unsorted")
        return {keysUnsortedValue(input)};
    if(name == u"contains")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"contains requires an argument"_s};
        return {containsValue(input, argResults.first().first())};
    }
    if(name == u"inside")
    {
        if(argResults.isEmpty() || argResults.first().isEmpty())
            throw TqEvalError{u"inside requires an argument"_s};
        // inside(b) = b contains the input
        return {containsValue(argResults.first().first(), input)};
    }
    if(name == u"index" || name == u"rindex" || name == u"indices")
        return indexFunction(name, argResults, input);
    if(name == u"splits")
        return splitsFunction(argResults, input);
    if(name == u"explode" || name == u"implode" || name == u"utf8bytelength")
        return {stringTransform(name, input)};
    if(name == u"nan")
        return {QTomlValue(std::numeric_limits<double>::quiet_NaN())};
    if(name == u"infinite")
        return {QTomlValue(std::numeric_limits<double>::infinity())};
    if(name == u"isnan" || name == u"isinfinite" || name == u"isnormal")
        return {numberPredicate(name, input)};
    if(name == u"arrays" || name == u"objects" || name == u"iterables"
       || name == u"scalars" || name == u"strings" || name == u"numbers"
       || name == u"booleans" || name == u"nulls")
        return isTypeMatch(name, input) ? QList<QTomlValue>{input}
                                        : QList<QTomlValue>{};

    throw TqEvalError{
            u"%1/%2 is not defined"_s.arg(name).arg(node.children.size())};
}

QTomlValue TqEval::lengthValue(const QTomlValue& input)
{
    switch(input.type())
    {
        case QTomlValue::Undefined:
            return QTomlValue(qint64(0));
        case QTomlValue::Boolean:
            throw TqEvalError{u"boolean (%1) has no length"_s.arg(
                    TqHelpers::toText(input))};
        case QTomlValue::Integer:
            return QTomlValue(qint64(std::abs(input.toInteger())));
        case QTomlValue::Float:
            return QTomlValue(std::fabs(input.toDouble()));
        case QTomlValue::String:
            return QTomlValue(input.toString().size());
        case QTomlValue::Array:
            return QTomlValue(input.toArray().size());
        case QTomlValue::Object:
            return QTomlValue(input.toObject().size());
        default:
            throw TqEvalError{
                    u"%1 has no length"_s.arg(TqHelpers::typeName(input))};
    }
}

QTomlValue TqEval::keysValue(const QTomlValue& input)
{
    QTomlValue unsorted = keysUnsortedValue(input);
    if(!unsorted.isArray())
        return unsorted;
    QList<QTomlValue> items;
    for(const QTomlValue& key: unsorted.toArray())
        items.append(key);
    std::stable_sort(items.begin(), items.end(),
                     [](const QTomlValue& a, const QTomlValue& b)
                     { return TqHelpers::cmpValues(a, b) < 0; });
    return TqHelpers::arrayValue(items);
}

QTomlValue TqEval::keysUnsortedValue(const QTomlValue& input)
{
    if(input.isObject())
    {
        QTomlArray array;
        for(const QString& key: input.toObject().keys())
            array.append(QTomlValue(key));
        return QTomlValue(array);
    }
    if(input.isArray())
    {
        QTomlArray array;
        for(qsizetype i = 0; i < input.toArray().size(); ++i)
            array.append(QTomlValue(i));
        return QTomlValue(array);
    }
    throw TqEvalError{u"%1 (%2) has no keys"_s.arg(TqHelpers::typeName(input),
                                                   TqHelpers::toText(input))};
}

QTomlValue TqEval::addValue(const QTomlValue& input)
{
    if(!input.isArray())
        throw TqEvalError{
                u"Cannot iterate over %1"_s.arg(TqHelpers::typeName(input))};
    QTomlValue sum;
    for(const QTomlValue& element: input.toArray())
    {
        if(sum.isUndefined())
            sum = element;
        else
            sum = TqHelpers::applyOperator(u'+', sum, element);
    }
    return sum;
}

QTomlValue TqEval::anyAllValue(
        const QString&                                   name,
        const QList<QTomlFilter::Node>&                  args,
        [[maybe_unused]] const QList<QList<QTomlValue>>& argResults,
        const QTomlValue&                                input)
{
    const bool any = name == u"any";
    if(!input.isArray())
        throw TqEvalError{
                u"Cannot iterate over %1"_s.arg(TqHelpers::typeName(input))};
    const QTomlArray elements = input.toArray();
    if(args.isEmpty())
    {
        for(const QTomlValue& element: elements)
        {
            if(TqHelpers::isTruthy(element) == any)
                return QTomlValue(any);
        }
        return QTomlValue(!any);
    }
    // any(f): true if f yields a truthy value for some element
    for(const QTomlValue& element: elements)
    {
        for(const QTomlValue& result: eval(args.first(), element))
        {
            if(TqHelpers::isTruthy(result) == any)
                return QTomlValue(any);
        }
    }
    return QTomlValue(!any);
}

QList<QTomlValue>
        TqEval::firstLast(const QString&                  name,
                          const QList<QTomlFilter::Node>& args,
                          const QList<QList<QTomlValue>>& argResults,
                          const QTomlValue&               input)
{
    if(args.isEmpty())
    {
        if(!input.isArray())
            throw TqEvalError{u"Cannot index %1 with number"_s.arg(
                    TqHelpers::typeName(input))};
        const QTomlArray array = input.toArray();
        if(array.isEmpty())
            return {QTomlValue()};
        return {name == u"first" ? array.first() : array.last()};
    }
    const QList<QTomlValue> results = argResults.first();
    if(results.isEmpty())
        return {};
    return {name == u"first" ? results.first() : results.last()};
}

QList<QTomlValue> TqEval::sortFamily(const QString&    name,
                                     const QTomlValue& input)
{
    if(!input.isArray())
        throw TqEvalError{
                u"%1 (%2) cannot be sorted, as it is not an array"_s.arg(
                        TqHelpers::typeName(input),
                        TqHelpers::toText(input))};
    QList<QTomlValue> items;
    for(const QTomlValue& element: input.toArray())
        items.append(element);
    if(name == u"reverse")
    {
        std::reverse(items.begin(), items.end());
        return {TqHelpers::arrayValue(items)};
    }
    if(name == u"min" || name == u"max")
    {
        if(items.isEmpty())
            return {QTomlValue()};
        QTomlValue best = items.first();
        for(const QTomlValue& item: items)
        {
            const int c = TqHelpers::cmpValues(item, best);
            if((name == u"min" && c < 0) || (name == u"max" && c > 0))
                best = item;
        }
        return {best};
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const QTomlValue& a, const QTomlValue& b)
                     { return TqHelpers::cmpValues(a, b) < 0; });
    if(name == u"unique")
    {
        QList<QTomlValue> out;
        for(const QTomlValue& item: items)
        {
            if(out.isEmpty() || !TqHelpers::valuesEqual(out.last(), item))
                out.append(item);
        }
        return {TqHelpers::arrayValue(out)};
    }
    return {TqHelpers::arrayValue(items)};
}

QList<QTomlValue> TqEval::byFamily(const QString&           name,
                                   const QList<QTomlValue>& keys,
                                   const QTomlValue&        input)
{
    const QTomlArray elements = input.toArray();
    const qsizetype  n        = qMin(elements.size(), keys.size());
    QList<qsizetype> order;
    order.reserve(n);
    for(qsizetype i = 0; i < n; ++i)
        order.append(i);
    std::stable_sort(
            order.begin(), order.end(), [&keys](qsizetype a, qsizetype b)
            { return TqHelpers::cmpValues(keys.at(a), keys.at(b)) < 0; });

    if(name == u"group_by")
    {
        QTomlArray groups;
        qsizetype  start = 0;
        while(start < n)
        {
            qsizetype end = start + 1;
            while(end < n
                  && TqHelpers::valuesEqual(keys.at(order.at(start)),
                                            keys.at(order.at(end))))
                ++end;
            QTomlArray group;
            for(qsizetype i = start; i < end; ++i)
                group.append(elements.at(order.at(i)));
            groups.append(QTomlValue(group));
            start = end;
        }
        return {QTomlValue(groups)};
    }
    if(name == u"sort_by" || name == u"unique_by")
    {
        QTomlArray out;
        qsizetype  lastKept = -1;
        for(qsizetype i: order)
        {
            if(name == u"unique_by" && lastKept >= 0
               && TqHelpers::valuesEqual(keys.at(i), keys.at(lastKept)))
                continue;
            out.append(elements.at(i));
            lastKept = i;
        }
        return {QTomlValue(out)};
    }
    if(n == 0)
        return {QTomlValue()};
    const qsizetype bestIndex
            = name == u"min_by" ? order.first() : order.last();
    return {elements.at(bestIndex)};
}

QList<QTomlValue> TqEval::mapValue(const QList<QTomlValue>& results,
                                   const QTomlValue&        input)
{
    if(input.isObject())
    {
        QTomlObject table = input.toObject();
        qsizetype   i     = 0;
        for(auto it = table.begin(); it != table.end(); ++it, ++i)
        {
            if(i < results.size())
                it.value() = results.at(i);
        }
        return {QTomlValue(table)};
    }
    QTomlArray array;
    for(const QTomlValue& result: results)
        array.append(result);
    return {QTomlValue(array)};
}

QList<QTomlValue> TqEval::selectValue(const QList<QTomlValue>& results,
                                      const QTomlValue&        input)
{
    QList<QTomlValue> out;
    for(const QTomlValue& result: results)
    {
        if(TqHelpers::isTruthy(result))
            out.append(input);
    }
    return out;
}

static void
        flattenInto(const QTomlValue& value, qsizetype depth, QTomlArray& out)
{
    if(value.isArray() && depth != 0)
    {
        for(const QTomlValue& element: value.toArray())
            flattenInto(element, depth - 1, out);
    }
    else
    {
        out.append(value);
    }
}

QTomlValue TqEval::flattenValue(const QList<QList<QTomlValue>>& argResults,
                                const QTomlValue&               input)
{
    if(!input.isArray())
        throw TqEvalError{
                u"Cannot flatten %1"_s.arg(TqHelpers::typeName(input))};
    qsizetype depth = std::numeric_limits<qsizetype>::max();
    if(!argResults.isEmpty() && !argResults.first().isEmpty())
    {
        const QTomlValue& arg = argResults.first().first();
        if(arg.type() != QTomlValue::Integer
           && arg.type() != QTomlValue::Float)
            throw TqEvalError{u"flatten depth must be a number"_s};
        depth = arg.type() == QTomlValue::Integer ? arg.toInteger()
                                                  : qsizetype(arg.toDouble());
        if(depth < 0)
            throw TqEvalError{u"flatten depth must not be negative"_s};
    }
    QTomlArray out;
    flattenInto(input, depth, out);
    return QTomlValue(out);
}

QTomlValue TqEval::hasValue(const QList<QTomlValue>& arg,
                            const QTomlValue&        input)
{
    const QTomlValue key = arg.first();
    if(input.isObject())
    {
        if(!key.isString())
            throw TqEvalError{
                    u"Cannot check whether object has a %1 key"_s.arg(
                            TqHelpers::typeName(key))};
        return QTomlValue(input.toObject().contains(key.toString()));
    }
    if(input.isArray())
    {
        if(key.type() != QTomlValue::Integer)
            throw TqEvalError{
                    u"Cannot check whether array has a %1 key"_s.arg(
                            TqHelpers::typeName(key))};
        return QTomlValue(key.toInteger() >= 0
                          && key.toInteger() < input.toArray().size());
    }
    throw TqEvalError{u"Cannot check whether %1 has a key"_s.arg(
            TqHelpers::typeName(input))};
}

QTomlValue TqEval::mathValue(const QString& name, const QTomlValue& input)
{
    if(input.type() != QTomlValue::Integer
       && input.type() != QTomlValue::Float)
        throw TqEvalError{u"%1 (%2) number required (%3)"_s.arg(
                name, TqHelpers::typeName(input), TqHelpers::toText(input))};
    const double x = input.type() == QTomlValue::Integer ? input.toInteger()
                                                         : input.toDouble();
    double       result = 0.0;
    if(name == u"floor")
        result = std::floor(x);
    else if(name == u"ceil")
        result = std::ceil(x);
    else if(name == u"fabs")
        result = std::fabs(x);
    else if(name == u"sqrt")
        result = std::sqrt(x);
    return TqHelpers::numberValue(result);
}

QTomlValue TqEval::toNumber(const QTomlValue& input)
{
    if(input.type() == QTomlValue::Integer
       || input.type() == QTomlValue::Float)
        return input;
    if(input.isString())
    {
        const QString text    = input.toString().trimmed();
        bool          ok      = false;
        const qint64  integer = text.toLongLong(&ok);
        if(ok)
            return QTomlValue(integer);
        const double floating = text.toDouble(&ok);
        if(ok)
            return TqHelpers::numberValue(floating);
        throw TqEvalError{u"Cannot parse '%1' as number"_s.arg(text)};
    }
    throw TqEvalError{u"%1 (%2) cannot be parsed as a number"_s.arg(
            TqHelpers::typeName(input), TqHelpers::toText(input))};
}

QTomlValue TqEval::joinValue(const QList<QTomlValue>& arg,
                             const QTomlValue&        input)
{
    const QTomlValue& separator = arg.first();
    if(!separator.isString())
        throw TqEvalError{u"join() requires a string separator"_s};
    if(!input.isArray())
        throw TqEvalError{
                u"Cannot iterate over %1"_s.arg(TqHelpers::typeName(input))};
    QString out;
    bool    first = true;
    for(const QTomlValue& element: input.toArray())
    {
        if(!first)
            out += separator.toString();
        first = false;
        if(element.isUndefined())
            continue;
        if(element.isString())
            out += element.toString();
        else if(element.type() == QTomlValue::Integer
                || element.type() == QTomlValue::Float || element.isBoolean())
            out += TqHelpers::toText(element);
        else
            throw TqEvalError{u"Cannot join with %1"_s.arg(
                    TqHelpers::typeName(element))};
    }
    return QTomlValue(out);
}

QTomlValue TqEval::splitValue(const QList<QTomlValue>& arg,
                              const QTomlValue&        input)
{
    if(!input.isString())
        throw TqEvalError{u"split input must be a string"_s};
    if(!arg.first().isString())
        throw TqEvalError{u"split separator must be a string"_s};
    QTomlArray        array;
    const QStringList parts = input.toString().split(arg.first().toString());
    for(const QString& part: parts)
        array.append(QTomlValue(part));
    return QTomlValue(array);
}

QTomlValue TqEval::trimStr(const QString&           name,
                           const QList<QTomlValue>& arg,
                           const QTomlValue&        input)
{
    if(!arg.first().isString())
        throw TqEvalError{u"%1 requires a string argument"_s.arg(name)};
    if(!input.isString())
        return input;  // jq passes non-strings through unchanged
    const QString prefix = arg.first().toString();
    if(name == u"ltrimstr")
        return QTomlValue(input.toString().startsWith(prefix)
                                  ? input.toString().mid(prefix.size())
                                  : input.toString());
    return QTomlValue(input.toString().endsWith(prefix)
                              ? input.toString().left(input.toString().size()
                                                      - prefix.size())
                              : input.toString());
}

QTomlValue TqEval::startsWithEndsWith(const QString&           name,
                                      const QList<QTomlValue>& arg,
                                      const QTomlValue&        input)
{
    if(!input.isString())
        throw TqEvalError{u"%1 input must be a string"_s.arg(name)};
    if(!arg.first().isString())
        throw TqEvalError{u"%1 requires a string argument"_s.arg(name)};
    const bool result
            = name == u"startswith"
                      ? input.toString().startsWith(arg.first().toString())
                      : input.toString().endsWith(arg.first().toString());
    return QTomlValue(result);
}

QTomlValue TqEval::changeCase(const QString& name, const QTomlValue& input)
{
    if(!input.isString())
        throw TqEvalError{u"%1 input must be a string"_s.arg(name)};
    return QTomlValue(name == u"ascii_downcase" ? input.toString().toLower()
                                                : input.toString().toUpper());
}

QTomlValue TqEval::testValue(const QList<QList<QTomlValue>>& argResults,
                             const QTomlValue&               input)
{
    if(!input.isString())
        throw TqEvalError{
                u"%1 (%2) cannot be matched, as it is not a string"_s.arg(
                        TqHelpers::typeName(input),
                        TqHelpers::toText(input))};
    if(argResults.isEmpty() || argResults.first().isEmpty()
       || !argResults.first().first().isString())
        throw TqEvalError{u"test requires a string pattern"_s};
    QString pattern = argResults.first().first().toString();
    QString flags;
    if(argResults.size() > 1 && !argResults.at(1).isEmpty()
       && argResults.at(1).first().isString())
        flags = argResults.at(1).first().toString();
    // jq (Oniguruma) flag semantics: s = single line (^$ = text anchors),
    // m = multi line ('.' matches newlines)
    QRegularExpression::PatternOptions flagsPattern
            = QRegularExpression::NoPatternOption;
    if(flags.contains(u'i'))
        flagsPattern |= QRegularExpression::CaseInsensitiveOption;
    if(flags.contains(u'x'))
        flagsPattern |= QRegularExpression::ExtendedPatternSyntaxOption;
    if(flags.contains(u's'))
        flagsPattern |= QRegularExpression::MultilineOption;
    if(flags.contains(u'm'))
        flagsPattern |= QRegularExpression::DotMatchesEverythingOption;
    QRegularExpression regex(pattern, flagsPattern);
    if(!regex.isValid())
        throw TqEvalError{u"%1 is not a valid regex"_s.arg(pattern)};
    return QTomlValue(regex.match(input.toString()).hasMatch());
}

QList<QTomlValue>
        TqEval::rangeFunction(const QList<QList<QTomlValue>>& argResults)
{
    auto asNumber = [](const QTomlValue& value) -> double
    {
        if(value.type() == QTomlValue::Integer)
            return value.toInteger();
        if(value.type() == QTomlValue::Float)
            return value.toDouble();
        throw TqEvalError{u"range arguments must be numbers"_s};
    };
    double from = 0.0;
    double to   = 0.0;
    double step = 1.0;
    if(argResults.size() == 1)
    {
        if(argResults.first().isEmpty())
            return {};
        to = asNumber(argResults.first().first());
    }
    else if(argResults.size() >= 2)
    {
        if(argResults.at(0).isEmpty() || argResults.at(1).isEmpty())
            return {};
        from = asNumber(argResults.at(0).first());
        to   = asNumber(argResults.at(1).first());
    }
    if(argResults.size() >= 3)
    {
        if(argResults.at(2).isEmpty())
            return {};
        step = asNumber(argResults.at(2).first());
    }
    if(step == 0.0)
        throw TqEvalError{u"range step cannot be 0"_s};
    QList<QTomlValue> out;
    for(double x = from; step > 0 ? x < to : x > to; x += step)
        out.append(TqHelpers::numberValue(x));
    return out;
}

QTomlValue TqEval::entriesValue(const QTomlValue& input)
{
    if(!input.isObject())
        throw TqEvalError{u"Cannot iterate over %1. Use to_entries?"_s.arg(
                TqHelpers::typeName(input))};
    QTomlArray        out;
    const QTomlObject object = input.toObject();
    for(auto it = object.cbegin(); it != object.cend(); ++it)
    {
        QTomlObject entry;
        entry.insert(u"key"_s, QTomlValue(it.key()));
        entry.insert(u"value"_s, it.value());
        out.append(QTomlValue(entry));
    }
    return QTomlValue(out);
}

QTomlValue TqEval::fromEntriesValue(const QTomlValue& entries)
{
    if(!entries.isArray())
        throw TqEvalError{u"Cannot iterate over %1. Use from_entries?"_s.arg(
                TqHelpers::typeName(entries))};
    const QStringList keyNames
            = {u"key"_s, u"k"_s, u"Key"_s, u"K"_s, u"name"_s, u"Name"_s};
    const QStringList valueNames = {u"value"_s, u"v"_s, u"Value"_s, u"V"_s};
    QTomlObject       table;
    for(const QTomlValue& entry: entries.toArray())
    {
        if(!entry.isObject())
            throw TqEvalError{u"Cannot use %1 as an object entry"_s.arg(
                    TqHelpers::typeName(entry))};
        const QTomlObject object = entry.toObject();
        QTomlValue        key;
        bool              haveKey = false;
        for(const QString& name: keyNames)
        {
            const QTomlValue candidate = object.value(name);
            if(!candidate.isUndefined())
            {
                key     = candidate;
                haveKey = true;
                break;
            }
        }
        if(!haveKey || key.isUndefined()
           || (key.isString() && key.toString().isEmpty()))
            throw TqEvalError{u"Cannot use %1 as object key"_s.arg(
                    TqHelpers::toText(key))};
        QTomlValue value;
        for(const QString& name: valueNames)
        {
            const QTomlValue candidate = object.value(name);
            if(!candidate.isUndefined())
            {
                value = candidate;
                break;
            }
        }
        // jq converts number and boolean keys to their text form
        QString keyText;
        if(key.isString())
            keyText = key.toString();
        else if(key.type() == QTomlValue::Integer
                || key.type() == QTomlValue::Float || key.isBoolean())
            keyText = TqHelpers::toText(key);
        else
            throw TqEvalError{u"Cannot use %1 (%2) as object key"_s.arg(
                    TqHelpers::toText(key), TqHelpers::typeName(key))};
        table.insert(keyText, value);
    }
    return QTomlValue(table);
}

QList<QTomlValue> TqEval::mapEntries(const QTomlFilter::Node& filter,
                                     const QTomlValue&        entries)
{
    QList<QTomlValue> results;
    for(const QTomlValue& entry: entries.toArray())
        results.append(eval(filter, entry));
    return results;
}

QTomlValue TqEval::containsValue(const QTomlValue& haystack,
                                 const QTomlValue& needle)
{
    if(haystack.isString() && needle.isString())
        return QTomlValue(haystack.toString().contains(needle.toString()));
    if(haystack.isArray() && needle.isArray())
    {
        // every element of the needle is contained in some element of the
        // haystack
        for(const QTomlValue& wanted: needle.toArray())
        {
            bool found = false;
            for(const QTomlValue& offered: haystack.toArray())
            {
                if(containsValue(offered, wanted).toBool())
                {
                    found = true;
                    break;
                }
            }
            if(!found)
                return QTomlValue(false);
        }
        return QTomlValue(true);
    }
    if(haystack.isObject() && needle.isObject())
    {
        const QTomlObject needled = needle.toObject();
        const QTomlObject hay     = haystack.toObject();
        for(auto it = needled.cbegin(); it != needled.cend(); ++it)
        {
            if(!hay.contains(it.key())
               || !containsValue(hay.value(it.key()), it.value()).toBool())
                return QTomlValue(false);
        }
        return QTomlValue(true);
    }
    // scalars: containment is equality when the types match, an error
    // otherwise (jq raises "cannot have their containment checked")
    if(TqHelpers::typeName(haystack) == TqHelpers::typeName(needle))
        return QTomlValue(TqHelpers::valuesEqual(haystack, needle));
    throw TqEvalError{
            u"%1 (%2) and %3 (%4) cannot have their containment checked"_s
                    .arg(TqHelpers::typeName(haystack),
                         TqHelpers::toText(haystack),
                         TqHelpers::typeName(needle),
                         TqHelpers::toText(needle))};
}

QList<QTomlValue>
        TqEval::indexFunction(const QString&                  name,
                              const QList<QList<QTomlValue>>& argResults,
                              const QTomlValue&               input)
{
    if(input.isUndefined())
        return {QTomlValue()};
    if(argResults.isEmpty() || argResults.first().isEmpty())
        throw TqEvalError{u"%1 requires an argument"_s.arg(name)};
    const QTomlValue needle = argResults.first().first();
    if(input.isString())
    {
        if(!needle.isString())
            throw TqEvalError{u"Cannot index %1 with %2"_s.arg(
                    TqHelpers::typeName(input), TqHelpers::typeName(needle))};
        const QString    haystack = input.toString();
        const QString    piece    = needle.toString();
        QList<qsizetype> positions;
        if(!piece.isEmpty())
        {
            qsizetype pos = haystack.indexOf(piece);
            while(pos >= 0)
            {
                positions.append(pos);
                pos = haystack.indexOf(piece, pos + 1);
            }
        }
        if(name == u"index")
            return {positions.isEmpty() ? QTomlValue()
                                        : QTomlValue(positions.first())};
        if(name == u"rindex")
            return {positions.isEmpty() ? QTomlValue()
                                        : QTomlValue(positions.last())};
        QTomlArray out;
        for(const qsizetype position: positions)
            out.append(QTomlValue(position));
        return {QTomlValue(out)};
    }
    if(input.isArray())
    {
        const QTomlArray haystack = input.toArray();
        QList<qsizetype> positions;
        const bool       subArray = needle.isArray();
        const QTomlArray needleArray
                = subArray ? needle.toArray() : QTomlArray();
        for(qsizetype i = 0; i < haystack.size(); ++i)
        {
            bool match = false;
            if(subArray)
            {
                if(i + needleArray.size() <= haystack.size())
                {
                    match = true;
                    for(qsizetype j = 0; j < needleArray.size(); ++j)
                    {
                        if(!TqHelpers::valuesEqual(haystack.at(i + j),
                                                   needleArray.at(j)))
                        {
                            match = false;
                            break;
                        }
                    }
                }
            }
            else
            {
                match = TqHelpers::valuesEqual(haystack.at(i), needle);
            }
            if(match)
                positions.append(i);
        }
        if(name == u"index")
            return {positions.isEmpty() ? QTomlValue()
                                        : QTomlValue(positions.first())};
        if(name == u"rindex")
            return {positions.isEmpty() ? QTomlValue()
                                        : QTomlValue(positions.last())};
        QTomlArray out;
        for(const qsizetype position: positions)
            out.append(QTomlValue(position));
        return {QTomlValue(out)};
    }
    throw TqEvalError{u"Cannot index %1 with %2"_s.arg(
            TqHelpers::typeName(input), TqHelpers::typeName(needle))};
}

QList<QTomlValue>
        TqEval::splitsFunction(const QList<QList<QTomlValue>>& argResults,
                               const QTomlValue&               input)
{
    if(!input.isString())
        throw TqEvalError{u"splits input must be a string"_s};
    if(argResults.isEmpty() || argResults.first().isEmpty()
       || !argResults.first().first().isString())
        throw TqEvalError{u"splits requires a string pattern"_s};
    QString pattern = argResults.first().first().toString();
    QString flags;
    if(argResults.size() > 1 && !argResults.at(1).isEmpty()
       && argResults.at(1).first().isString())
        flags = argResults.at(1).first().toString();
    // same flag mapping as test()
    QRegularExpression::PatternOptions flagsPattern
            = QRegularExpression::NoPatternOption;
    if(flags.contains(u'i'))
        flagsPattern |= QRegularExpression::CaseInsensitiveOption;
    if(flags.contains(u'x'))
        flagsPattern |= QRegularExpression::ExtendedPatternSyntaxOption;
    if(flags.contains(u's'))
        flagsPattern |= QRegularExpression::MultilineOption;
    if(flags.contains(u'm'))
        flagsPattern |= QRegularExpression::DotMatchesEverythingOption;
    QRegularExpression regex(pattern, flagsPattern);
    if(!regex.isValid())
        throw TqEvalError{u"%1 is not a valid regex"_s.arg(pattern)};
    const QString                   text = input.toString();
    QList<QTomlValue>               out;
    qsizetype                       previous = 0;
    QRegularExpressionMatchIterator it       = regex.globalMatch(text);
    while(it.hasNext())
    {
        const QRegularExpressionMatch match = it.next();
        out.append(QTomlValue(
                text.mid(previous, match.capturedStart() - previous)));
        previous = match.capturedEnd();
    }
    out.append(QTomlValue(text.mid(previous)));
    return out;
}

QTomlValue TqEval::stringTransform(const QString&    name,
                                   const QTomlValue& input)
{
    if(name == u"utf8bytelength")
    {
        if(!input.isString())
            throw TqEvalError{
                    u"%1 (%2) only strings have UTF-8 byte length"_s.arg(
                            TqHelpers::typeName(input),
                            TqHelpers::toText(input))};
        return QTomlValue(input.toString().toUtf8().size());
    }
    if(name == u"explode")
    {
        if(!input.isString())
            throw TqEvalError{u"%1 (%2) cannot be exploded"_s.arg(
                    TqHelpers::typeName(input), TqHelpers::toText(input))};
        const std::u32string codePoints = input.toString().toStdU32String();
        QTomlArray           out;
        for(const char32_t codePoint: codePoints)
            out.append(QTomlValue(
                    qint64(codePoint <= 0x10FFFFu ? codePoint : 0xFFFDu)));
        return QTomlValue(out);
    }
    // implode
    if(!input.isArray())
        throw TqEvalError{u"%1 (%2) cannot be imploded"_s.arg(
                TqHelpers::typeName(input), TqHelpers::toText(input))};
    QVector<char32_t> codePoints;
    for(const QTomlValue& element: input.toArray())
    {
        if(element.type() != QTomlValue::Integer)
            throw TqEvalError{u"Cannot implode with %1"_s.arg(
                    TqHelpers::typeName(element))};
        const qint64 code = element.toInteger();
        if(code < 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
            throw TqEvalError{
                    u"%1 is not a valid Unicode code point"_s.arg(code)};
        codePoints.append(static_cast<char32_t>(code));
    }
    return QTomlValue(QString::fromStdU32String(
            std::u32string(codePoints.constData(),
                           codePoints.constData() + codePoints.size())));
}

QTomlValue TqEval::numberPredicate(const QString&    name,
                                   const QTomlValue& input)
{
    if(input.type() != QTomlValue::Integer
       && input.type() != QTomlValue::Float)
        throw TqEvalError{u"%1 (%2) cannot be checked for %3"_s.arg(
                TqHelpers::typeName(input), TqHelpers::toText(input), name)};
    const double x = input.type() == QTomlValue::Integer ? input.toInteger()
                                                         : input.toDouble();
    if(name == u"isnan")
        return QTomlValue(qIsNaN(x));
    if(name == u"isinfinite")
        return QTomlValue(qIsInf(x));
    // isnormal: not nan, not infinite, not zero, not subnormal
    return QTomlValue(!qIsNaN(x) && !qIsInf(x) && x != 0.0
                      && std::fabs(x) >= std::numeric_limits<double>::min());
}

QList<QTomlValue> TqEval::walkFunction(const QTomlFilter::Node& filter,
                                       const QTomlValue&        input)
{
    // jq's walk(f): apply f to the containers after walking their
    // elements (post-order). f is applied to the whole rebuilt value.
    if(input.isArray())
    {
        QTomlArray rebuilt;
        for(const QTomlValue& element: input.toArray())
        {
            // map semantics: all outputs of f per element
            for(const QTomlValue& result: walkFunction(filter, element))
                rebuilt.append(result);
        }
        return eval(filter, QTomlValue(rebuilt));
    }
    if(input.isObject())
    {
        QTomlObject       rebuilt;
        const QTomlObject source = input.toObject();
        for(auto it = source.cbegin(); it != source.cend(); ++it)
        {
            const QList<QTomlValue> results
                    = walkFunction(filter, it.value());
            // a table member holds one value; jq multiplies the whole
            // object on multiple outputs, tq keeps the first
            rebuilt.insert(it.key(), results.isEmpty() ? QTomlValue()
                                                       : results.first());
        }
        return eval(filter, QTomlValue(rebuilt));
    }
    return eval(filter, input);
}

bool TqEval::isTypeMatch(const QString& name, const QTomlValue& value)
{
    if(name == u"arrays")
        return value.isArray();
    if(name == u"objects")
        return value.isObject();
    if(name == u"iterables")
        return value.isArray() || value.isObject();
    if(name == u"scalars")
        return !value.isArray() && !value.isObject();
    if(name == u"strings")
        return value.isString();
    if(name == u"numbers")
        return value.type() == QTomlValue::Integer
               || value.type() == QTomlValue::Float;
    if(name == u"booleans")
        return value.isBoolean();
    // nulls
    return value.isUndefined();
}
