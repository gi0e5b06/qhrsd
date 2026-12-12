// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TQEVAL_P_H
#define TQEVAL_P_H

#include "tqfilter.h"

#include <QtCore/qlist.h>
#include <QtCore/qstring.h>

// Runtime error thrown (in C++) during filter evaluation.
struct TqEvalError
{
    QString message;
};

// Evaluator of QTomlFilter AST nodes (internal to the tq tool).
class TqEval
{
  public:
    static QList<osange::toml::QTomlValue>
            run(const QTomlFilter::Node&        node,
                const osange::toml::QTomlValue& input,
                QString*                        runtimeError,
                const osange::toml::QTomlValue& args
                = osange::toml::QTomlValue());

  private:
    TqEval() = default;

    osange::toml::QTomlValue
            m_args;  // value of the $ARGS variable ({named, positional})

    QList<osange::toml::QTomlValue>
            eval(const QTomlFilter::Node&        node,
                 const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalField(const QTomlFilter::Node&        node,
                      const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalIndex(const QTomlFilter::Node&        node,
                      const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalIterate(const QTomlFilter::Node&        node,
                        const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalLogical(const QTomlFilter::Node&        node,
                        const osange::toml::QTomlValue& input,
                        bool                            isOr);
    QList<osange::toml::QTomlValue>
            evalCompare(const QTomlFilter::Node&        node,
                        const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalArithmetic(const QTomlFilter::Node&        node,
                           const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalObjectConstruct(const QTomlFilter::Node&        node,
                                const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            evalIf(const QTomlFilter::Node&        node,
                   const osange::toml::QTomlValue& input);

    QList<osange::toml::QTomlValue>
            callFunction(const QTomlFilter::Node&        node,
                         const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue
            lengthValue(const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue keysValue(const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue addValue(const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue anyAllValue(
            const QString&                                name,
            const QList<QTomlFilter::Node>&               args,
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    QList<osange::toml::QTomlValue> firstLast(
            const QString&                                name,
            const QList<QTomlFilter::Node>&               args,
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    QList<osange::toml::QTomlValue>
            sortFamily(const QString&                  name,
                       const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            byFamily(const QString&                         name,
                     const QList<osange::toml::QTomlValue>& keys,
                     const osange::toml::QTomlValue&        input);
    QList<osange::toml::QTomlValue>
            mapValue(const QList<osange::toml::QTomlValue>& results,
                     const osange::toml::QTomlValue&        input);
    QList<osange::toml::QTomlValue>
            selectValue(const QList<osange::toml::QTomlValue>& results,
                        const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue flattenValue(
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    osange::toml::QTomlValue
            hasValue(const QList<osange::toml::QTomlValue>& arg,
                     const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue mathValue(const QString&                  name,
                                       const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue toNumber(const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue
            joinValue(const QList<osange::toml::QTomlValue>& arg,
                      const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue
            splitValue(const QList<osange::toml::QTomlValue>& arg,
                       const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue
            trimStr(const QString&                         name,
                    const QList<osange::toml::QTomlValue>& arg,
                    const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue
            startsWithEndsWith(const QString&                         name,
                               const QList<osange::toml::QTomlValue>& arg,
                               const osange::toml::QTomlValue&        input);
    osange::toml::QTomlValue
                             changeCase(const QString&                  name,
                                        const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue testValue(
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    QList<osange::toml::QTomlValue> rangeFunction(
            const QList<QList<osange::toml::QTomlValue>>& argResults);
    osange::toml::QTomlValue
            entriesValue(const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue
            fromEntriesValue(const osange::toml::QTomlValue& entries);
    osange::toml::QTomlValue
            keysUnsortedValue(const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            mapEntries(const QTomlFilter::Node&        filter,
                       const osange::toml::QTomlValue& entries);
    osange::toml::QTomlValue
            containsValue(const osange::toml::QTomlValue& haystack,
                          const osange::toml::QTomlValue& needle);
    QList<osange::toml::QTomlValue> indexFunction(
            const QString&                                name,
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    QList<osange::toml::QTomlValue> splitsFunction(
            const QList<QList<osange::toml::QTomlValue>>& argResults,
            const osange::toml::QTomlValue&               input);
    osange::toml::QTomlValue
            stringTransform(const QString&                  name,
                            const osange::toml::QTomlValue& input);
    osange::toml::QTomlValue
            numberPredicate(const QString&                  name,
                            const osange::toml::QTomlValue& input);
    QList<osange::toml::QTomlValue>
            walkFunction(const QTomlFilter::Node&        filter,
                         const osange::toml::QTomlValue& input);
    bool    isTypeMatch(const QString&                  name,
                        const osange::toml::QTomlValue& value);
};

// Shared value helpers, defined in tqeval.cpp
namespace TqHelpers
{
QString                  typeName(const osange::toml::QTomlValue& value);
int                      cmpValues(const osange::toml::QTomlValue& a,
                                   const osange::toml::QTomlValue& b);
bool                     valuesEqual(const osange::toml::QTomlValue& a,
                                     const osange::toml::QTomlValue& b);
bool                     isTruthy(const osange::toml::QTomlValue& value);
osange::toml::QTomlValue numberValue(double value);
osange::toml::QTomlValue
        arrayValue(const QList<osange::toml::QTomlValue>& items);
osange::toml::QTomlValue applyOperator(QChar                           op,
                                       const osange::toml::QTomlValue& a,
                                       const osange::toml::QTomlValue& b);
osange::toml::QTomlValue numApply(QChar                           op,
                                  const osange::toml::QTomlValue& a,
                                  const osange::toml::QTomlValue& b);
QString                  toText(const osange::toml::QTomlValue&
                                        value);  // TOML encoding used by tostring/tojson
QByteArray               toTextBytes(const osange::toml::QTomlValue&
                                             value);  // same, without the QString detour
}  // namespace TqHelpers

#endif  // TQEVAL_P_H
