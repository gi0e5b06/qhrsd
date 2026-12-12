// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#ifndef TQFILTER_H
#define TQFILTER_H

#include "qtomlvalue.h"

#include <QtCore/qlist.h>
#include <QtCore/qpair.h>
#include <QtCore/qstring.h>

class TqEval;

// jq-compatible filter language interpreter working on TOML values.
// Supported: pipe |, comma, parentheses, field access, indexes (incl.
// negative), iteration, optional '?', literals, alternative //, and/or,
// comparisons, arithmetic, array/object construction, if/elif/else/end and a
// set of builtins.
class QTomlFilter
{
  public:
    explicit QTomlFilter(const QString& text);
    QTomlFilter(const QTomlFilter&)            = delete;
    QTomlFilter& operator=(const QTomlFilter&) = delete;
    ~QTomlFilter();

    bool    isValid() const;
    QString errorString() const;

    // Evaluates the filter; on a runtime error fills runtimeError and returns
    // the results produced so far (jq stops at the first error too).
    QList<osange::toml::QTomlValue>
            evaluate(const osange::toml::QTomlValue& input,
                     QString* runtimeError = nullptr) const;
    // Same, with the value of the $ARGS variable ({named: {...},
    // positional: [...]})
    QList<osange::toml::QTomlValue>
            evaluate(const osange::toml::QTomlValue& input,
                     const osange::toml::QTomlValue& args,
                     QString* runtimeError = nullptr) const;

    // Syntax tree node, public so the lexer/parser/evaluator (tqfilter.cpp,
    // tqeval.cpp) can build and walk it. Internal to the tq tool.
    struct Node
    {
        enum class Kind
        {
            Identity,
            Literal,
            Field,
            Index,
            Iterate,
            Optional,
            Comma,
            Pipe,
            Alternative,
            Or,
            And,
            Compare,
            Arithmetic,
            Negate,
            ArrayConstruct,
            ObjectConstruct,
            If,
            FuncCall
        };

        Kind    kind = Kind::Identity;
        QChar   op;    // operator character of Compare/Arithmetic
        QString name;  // field key, comparison suffix, or function name
        osange::toml::QTomlValue literal;
        QList<Node>              children;  // generic children
        QList<QPair<Node, Node>> pairs;     // object construction entries
    };

  private:
    friend class TqEval;

    Node*   m_ast = nullptr;
    QString m_error;
};

#endif  // TQFILTER_H
