// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tqfilter.h"

#include "tqeval_p.h"

#include <QtCore/qstringlist.h>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

bool isBareKeyChar(QChar c)
{
    return c.isLetterOrNumber() || c == u'_' || c == u'-';
}

// ---------------------------------------------------------------- lexer

struct Token
{
    enum Kind
    {
        End,
        Field,
        Ident,
        Number,
        String,
        Punct
    };
    Kind       kind = End;
    QString    text;
    QTomlValue literal;
};

class Lexer
{
  public:
    explicit Lexer(const QString& text) : m_text(text)
    {
    }

    QList<Token> run(QString* error)
    {
        QList<Token> tokens;
        while(!m_failed)
        {
            skipTrivia();
            if(atEnd())
                break;
            tokens.append(next());
        }
        if(!m_failed)
        {
            Token end;
            end.kind = Token::End;
            tokens.append(end);
        }
        if(m_failed)
            *error = m_error;
        return tokens;
    }

  private:
    bool atEnd() const
    {
        return m_pos >= m_text.size();
    }
    QChar peek(qsizetype ahead = 0) const
    {
        const qsizetype i = m_pos + ahead;
        return i < m_text.size() ? m_text.at(i) : QChar();
    }

    void skipTrivia()
    {
        while(!atEnd())
        {
            const QChar c = peek();
            if(c.isSpace())
            {
                ++m_pos;
            }
            else if(c == u'#')
            {
                while(!atEnd() && peek() != u'\n')
                    ++m_pos;
            }
            else
            {
                break;
            }
        }
    }

    Token next()
    {
        const QChar c = peek();
        if(c == u'.' && (isBareKeyChar(peek(1)) || peek(1) == u'"'))
            return fieldToken();
        if(c == u'"')
            return stringToken();
        if(c.isDigit())
            return numberToken();
        if(c == u'$')
            return variableToken();
        if(c.isLetter() || c == u'_')
            return identToken();
        return punctToken();
    }

    Token variableToken()
    {
        ++m_pos;  // consume '$'
        Token token;
        token.kind = Token::Ident;
        QString name;
        while(isBareKeyChar(peek()))
        {
            name.append(peek());
            ++m_pos;
        }
        if(name.isEmpty())
            return fail(u"expected a variable name after '$'"_s);
        token.text = u"$"_s + name;
        return token;
    }

    Token fieldToken()
    {
        ++m_pos;  // consume '.'
        Token token;
        token.kind = Token::Field;
        if(peek() == u'"')
        {
            const Token str = stringToken();
            token.text      = str.text;
            token.literal   = str.literal;
            return token;
        }
        while(isBareKeyChar(peek()))
        {
            token.text.append(peek());
            ++m_pos;
        }
        return token;
    }

    Token stringToken()
    {
        ++m_pos;  // consume opening quote
        Token token;
        token.kind = Token::String;
        QString text;
        while(true)
        {
            if(atEnd())
                return fail(u"unterminated string in filter"_s);
            const QChar c = peek();
            if(c == u'"')
            {
                ++m_pos;
                token.text    = text;
                token.literal = QTomlValue(text);
                return token;
            }
            if(c == u'\\')
            {
                ++m_pos;
                const QChar e = peek();
                switch(e.unicode())
                {
                    case u'"':
                    case u'\\':
                    case u'/':
                        text.append(e);
                        ++m_pos;
                        continue;
                    case u'n':
                        text.append(u'\n');
                        ++m_pos;
                        continue;
                    case u't':
                        text.append(u'\t');
                        ++m_pos;
                        continue;
                    case u'r':
                        text.append(u'\r');
                        ++m_pos;
                        continue;
                    default:
                        return fail(
                                u"unsupported escape \\%1 in filter string"_s
                                        .arg(e));
                }
            }
            text.append(c);
            ++m_pos;
        }
    }

    Token numberToken()
    {
        Token token;
        token.kind            = Token::Number;
        const qsizetype start = m_pos;
        while(peek().isDigit())
            ++m_pos;
        bool isFloat = false;
        if(peek() == u'.')
        {
            isFloat = true;
            ++m_pos;
            while(peek().isDigit())
                ++m_pos;
        }
        if(peek() == u'e' || peek() == u'E')
        {
            isFloat = true;
            ++m_pos;
            if(peek() == u'+' || peek() == u'-')
                ++m_pos;
            while(peek().isDigit())
                ++m_pos;
        }
        const QString raw = m_text.mid(start, m_pos - start);
        bool          ok  = false;
        if(isFloat)
        {
            const double value = raw.toDouble(&ok);
            if(!ok)
                return fail(u"invalid number in filter"_s);
            token.literal = QTomlValue(value);
        }
        else
        {
            const qint64 value = raw.toLongLong(&ok);
            if(!ok)
                return fail(u"invalid number in filter"_s);
            token.literal = QTomlValue(value);
        }
        token.text = raw;
        return token;
    }

    Token identToken()
    {
        Token token;
        token.kind = Token::Ident;
        while(isBareKeyChar(peek()) || peek() == u'_')
        {
            token.text.append(peek());
            ++m_pos;
        }
        return token;
    }

    Token punctToken()
    {
        static const QStringList twoChar
                = {u"//"_s, u"=="_s, u"!="_s, u"<="_s, u">="_s, u".."_s};
        const QStringView rest = QStringView(m_text).sliced(m_pos);
        for(const QString& op: twoChar)
        {
            if(rest.startsWith(op))
            {
                m_pos += 2;
                return {.kind = Token::Punct, .text = op, .literal = {}};
            }
        }
        static constexpr QStringView oneChar = u"|(),[]{}:;?<>=+-*/%.";
        if(oneChar.contains(peek()))
        {
            const QChar c = peek();
            ++m_pos;
            return {.kind = Token::Punct, .text = QString(c), .literal = {}};
        }
        return fail(u"unexpected character %1 in filter"_s.arg(peek()));
    }

    Token fail(const QString& message)
    {
        if(!m_failed)
        {
            m_failed = true;
            m_error  = message;
        }
        return {};  // End token: value-initialized
    }

    QString   m_text;
    qsizetype m_pos    = 0;
    bool      m_failed = false;
    QString   m_error;
};

// ---------------------------------------------------------------- parser

class Parser
{
  public:
    Parser(const QList<Token>& tokens, QString* error) :
          m_tokens(tokens), m_error(error)
    {
    }

    QTomlFilter::Node* run()
    {
        // an empty filter is the identity, like jq with an empty program
        if(peek().kind == Token::End)
        {
            QTomlFilter::Node* node = new QTomlFilter::Node;
            node->kind              = QTomlFilter::Node::Kind::Identity;
            return node;
        }
        QTomlFilter::Node* node = parsePipe();
        if(!m_failed && peek().kind != Token::End)
            return fail(u"unexpected token after end of filter"_s);
        if(m_failed)
            return nullptr;
        return node;
    }

  private:
    using Node = QTomlFilter::Node;

    const Token& peek() const
    {
        return m_pos < m_tokens.size() ? m_tokens.at(m_pos) : m_tokens.last();
    }

    bool accept(Token::Kind kind, const QString& text = QString())
    {
        if(peek().kind == kind && (text.isEmpty() || peek().text == text))
        {
            ++m_pos;
            return true;
        }
        return false;
    }

    bool acceptPunct(const QString& text)
    {
        return accept(Token::Punct, text);
    }

    bool expectPunct(const QString& text)
    {
        if(acceptPunct(text))
            return true;
        return fail(u"expected '%1'"_s.arg(text));
    }

    Node* fail(const QString& message)
    {
        if(!m_failed)
            *m_error = message;
        m_failed = true;
        return nullptr;
    }

    Node* binary(Node::Kind     kind,
                 Node*          left,
                 Node*          right,
                 QChar          op   = QChar(),
                 const QString& name = QString())
    {
        Node* node = new Node;
        node->kind = kind;
        node->op   = op;
        node->name = name;
        node->children.append(*left);
        node->children.append(*right);
        delete left;
        delete right;
        return node;
    }

    Node* parsePipe()
    {
        Node* left = parseComma();
        while(!m_failed && acceptPunct(u"|"_s))
        {
            Node* right = parseComma();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Pipe, left, right);
        }
        return left;
    }

    Node* parseComma()
    {
        Node* left = parseAlternative();
        while(!m_failed && acceptPunct(u","_s))
        {
            Node* right = parseAlternative();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Comma, left, right);
        }
        return left;
    }

    Node* parseAlternative()
    {
        Node* left = parseOr();
        while(!m_failed && acceptPunct(u"//"_s))
        {
            Node* right = parseOr();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Alternative, left, right);
        }
        return left;
    }

    Node* parseOr()
    {
        Node* left = parseAnd();
        while(!m_failed && peek().kind == Token::Ident
              && peek().text == u"or")
        {
            ++m_pos;
            Node* right = parseAnd();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Or, left, right);
        }
        return left;
    }

    Node* parseAnd()
    {
        Node* left = parseCompare();
        while(!m_failed && peek().kind == Token::Ident
              && peek().text == u"and")
        {
            ++m_pos;
            Node* right = parseCompare();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::And, left, right);
        }
        return left;
    }

    Node* parseCompare()
    {
        Node* left = parseAdditive();
        if(m_failed)
            return nullptr;
        if(peek().kind == Token::Punct
           && (peek().text == u"==" || peek().text == u"!="
               || peek().text == u"<" || peek().text == u"<="
               || peek().text == u">" || peek().text == u">="))
        {
            const QString op = peek().text;
            ++m_pos;
            Node* right = parseAdditive();
            if(m_failed)
                return nullptr;
            return binary(Node::Kind::Compare, left, right, op.at(0),
                          op.size() == 2 ? QString(op.at(1)) : QString());
        }
        return left;
    }

    Node* parseAdditive()
    {
        Node* left = parseMultiplicative();
        while(!m_failed && peek().kind == Token::Punct
              && (peek().text == u"+" || peek().text == u"-"))
        {
            const QChar op = peek().text.at(0);
            ++m_pos;
            Node* right = parseMultiplicative();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Arithmetic, left, right, op);
        }
        return left;
    }

    Node* parseMultiplicative()
    {
        Node* left = parseUnary();
        while(!m_failed && peek().kind == Token::Punct
              && (peek().text == u"*" || peek().text == u"/"
                  || peek().text == u"%"))
        {
            const QChar op = peek().text.at(0);
            ++m_pos;
            Node* right = parseUnary();
            if(m_failed)
                return nullptr;
            left = binary(Node::Kind::Arithmetic, left, right, op);
        }
        return left;
    }

    Node* parseUnary()
    {
        if(acceptPunct(u"-"_s))
        {
            Node* child = parsePostfix();
            if(m_failed)
                return nullptr;
            Node* node = new Node;
            node->kind = Node::Kind::Negate;
            node->children.append(*child);
            delete child;
            return node;
        }
        return parsePostfix();
    }

    Node* parsePostfix()
    {
        Node* node = parsePrimary();
        while(!m_failed)
        {
            if(peek().kind == Token::Field)
            {
                const QString key = peek().text;
                ++m_pos;
                Node* child = new Node;
                child->kind = Node::Kind::Field;
                child->name = key;
                child->children.append(*node);
                delete node;
                node = child;
            }
            else if(peek().kind == Token::Punct && peek().text == u"[")
            {
                ++m_pos;
                if(acceptPunct(u"]"_s))
                {
                    Node* child = new Node;
                    child->kind = Node::Kind::Iterate;
                    child->children.append(*node);
                    delete node;
                    node = child;
                }
                else
                {
                    Node* index = parsePipe();
                    if(m_failed || !expectPunct(u"]"_s))
                        return nullptr;
                    Node* child = new Node;
                    child->kind = Node::Kind::Index;
                    child->children.append(*node);
                    child->children.append(*index);
                    delete node;
                    delete index;
                    node = child;
                }
            }
            else if(peek().kind == Token::Punct && peek().text == u"?")
            {
                ++m_pos;
                Node* child = new Node;
                child->kind = Node::Kind::Optional;
                child->children.append(*node);
                delete node;
                node = child;
            }
            else
            {
                break;
            }
        }
        return node;
    }

    Node* parsePrimary()
    {
        const Token token = peek();
        switch(token.kind)
        {
            case Token::Field:
            {
                ++m_pos;
                Node* node = new Node;
                node->kind = Node::Kind::Field;
                node->name = token.text;
                Node identity;
                identity.kind = Node::Kind::Identity;
                node->children.append(identity);
                return node;
            }
            case Token::Number:
            case Token::String:
            {
                ++m_pos;
                Node* node    = new Node;
                node->kind    = Node::Kind::Literal;
                node->literal = token.literal;
                return node;
            }
            case Token::Ident:
                return parseIdent();
            case Token::Punct:
                if(acceptPunct(u"."_s))
                {
                    Node* node = new Node;
                    node->kind = Node::Kind::Identity;
                    return node;
                }
                if(acceptPunct(u".."_s))
                {
                    // recursive descent, like jq's '..'
                    Node* node = new Node;
                    node->kind = Node::Kind::FuncCall;
                    node->name = u"recurse"_s;
                    return node;
                }
                if(acceptPunct(u"("_s))
                {
                    Node* inner = parsePipe();
                    if(m_failed || !expectPunct(u")"_s))
                        return nullptr;
                    return inner;
                }
                if(acceptPunct(u"["_s))
                {
                    Node* node = new Node;
                    node->kind = Node::Kind::ArrayConstruct;
                    if(!acceptPunct(u"]"_s))
                    {
                        Node* inner = parsePipe();
                        if(m_failed || !expectPunct(u"]"_s))
                            return nullptr;
                        node->children.append(*inner);
                        delete inner;
                    }
                    return node;
                }
                if(acceptPunct(u"{"_s))
                    return parseObjectConstruct();
                return fail(u"unexpected token '%1'"_s.arg(token.text));
            case Token::End:
                return fail(u"unexpected end of filter"_s);
        }
        return fail(u"unexpected token"_s);
    }

    Node* parseIdent()
    {
        const QString name = peek().text;
        ++m_pos;
        if(name.startsWith(u'$'))
        {
            if(name != u"$ARGS")
                return fail(
                        u"unknown variable '%1' (only $ARGS is "
                        u"supported)"_s.arg(name));
            Node* node = new Node;
            node->kind = Node::Kind::FuncCall;
            node->name = u"ARGS"_s;
            return node;
        }
        if(name == u"true" || name == u"false" || name == u"null")
        {
            Node* node    = new Node;
            node->kind    = Node::Kind::Literal;
            node->literal = name == u"null" ? QTomlValue()
                                            : QTomlValue(name == u"true");
            return node;
        }
        if(name == u"if")
            return parseIf();
        if(name == u"and" || name == u"or" || name == u"then"
           || name == u"elif" || name == u"else" || name == u"end")
            return fail(u"unexpected keyword '%1'"_s.arg(name));
        Node* node = new Node;
        node->kind = Node::Kind::FuncCall;
        node->name = name;
        if(acceptPunct(u"("_s))
        {
            while(true)
            {
                Node* arg = parsePipe();
                if(m_failed)
                    return nullptr;
                node->children.append(*arg);
                delete arg;
                if(acceptPunct(u";"_s))
                    continue;
                if(expectPunct(u")"_s))
                    break;
                return nullptr;
            }
        }
        return node;
    }

    Node* parseIf()
    {
        // Every If node always has exactly three children: condition, then
        // branch, else branch (an Identity placeholder until filled).
        Node* node = new Node;
        node->kind = Node::Kind::If;
        Node* cond = parsePipe();
        if(m_failed)
            return nullptr;
        if(!(peek().kind == Token::Ident && peek().text == u"then"))
        {
            delete cond;
            return fail(u"expected 'then'"_s);
        }
        ++m_pos;
        Node* thenBranch = parsePipe();
        if(m_failed)
        {
            delete cond;
            return nullptr;
        }
        Node identity;
        identity.kind = Node::Kind::Identity;
        node->children.append(*cond);
        node->children.append(*thenBranch);
        node->children.append(identity);
        delete cond;
        delete thenBranch;
        // elif chains nest as further If nodes on the else side
        Node* current = node;
        while(!m_failed && peek().kind == Token::Ident
              && peek().text == u"elif")
        {
            ++m_pos;
            Node* elifCond = parsePipe();
            if(m_failed)
                return nullptr;
            if(!(peek().kind == Token::Ident && peek().text == u"then"))
            {
                delete elifCond;
                return fail(u"expected 'then'"_s);
            }
            ++m_pos;
            Node* elifThen = parsePipe();
            if(m_failed)
            {
                delete elifCond;
                return nullptr;
            }
            Node* next = new Node;
            next->kind = Node::Kind::If;
            next->children.append(*elifCond);
            next->children.append(*elifThen);
            next->children.append(identity);
            delete elifCond;
            delete elifThen;
            current->children[2] = *next;
            delete next;
            current = &current->children[2];
        }
        if(peek().kind == Token::Ident && peek().text == u"else")
        {
            ++m_pos;
            Node* elseBranch = parsePipe();
            if(m_failed)
                return nullptr;
            current->children[2] = *elseBranch;  // fill the placeholder
            delete elseBranch;
        }
        if(!(peek().kind == Token::Ident && peek().text == u"end"))
            return fail(u"expected 'end'"_s);
        ++m_pos;
        return node;
    }

    Node* parseObjectConstruct()
    {
        Node* node = new Node;
        node->kind = Node::Kind::ObjectConstruct;
        if(acceptPunct(u"}"_s))
            return node;
        while(!m_failed)
        {
            Node key;
            if(peek().kind == Token::Ident)
            {
                key.kind    = Node::Kind::Literal;
                key.literal = QTomlValue(peek().text);
                ++m_pos;
            }
            else if(peek().kind == Token::String)
            {
                key.kind    = Node::Kind::Literal;
                key.literal = peek().literal;
                ++m_pos;
            }
            else if(acceptPunct(u"("_s))
            {
                Node* expr = parsePipe();
                if(m_failed || !expectPunct(u")"_s))
                    return nullptr;
                key = *expr;
                delete expr;
            }
            else
            {
                return fail(u"expected an object key"_s);
            }
            Node value;
            if(acceptPunct(u":"_s))
            {
                Node* expr = parseAlternative();  // object values bind
                                                  // tighter than ','
                if(m_failed)
                    return nullptr;
                value = *expr;
                delete expr;
            }
            else
            {
                // shorthand {a} means a: .a
                value.kind = Node::Kind::Field;
                value.name = key.literal.toString();
                Node identity;
                identity.kind = Node::Kind::Identity;
                value.children.append(identity);
            }
            node->pairs.append({key, value});
            if(acceptPunct(u","_s))
                continue;
            if(expectPunct(u"}"_s))
                break;
        }
        return node;
    }

    const QList<Token>& m_tokens;
    QString*            m_error;
    qsizetype           m_pos    = 0;
    bool                m_failed = false;
};

}  // namespace

QTomlFilter::QTomlFilter(const QString& text)
{
    QString            lexError;
    const QList<Token> tokens = Lexer(text).run(&lexError);
    if(!lexError.isEmpty())
    {
        m_error = lexError;
        return;
    }
    QString parseError;
    m_ast = Parser(tokens, &parseError).run();
    if(!parseError.isEmpty())
        m_error = parseError;
}

QTomlFilter::~QTomlFilter()
{
    delete m_ast;
}

bool QTomlFilter::isValid() const
{
    return m_error.isEmpty();
}

QString QTomlFilter::errorString() const
{
    return m_error;
}

QList<QTomlValue> QTomlFilter::evaluate(const QTomlValue& input,
                                        QString*          runtimeError) const
{
    return evaluate(input, QTomlValue(), runtimeError);
}

QList<QTomlValue> QTomlFilter::evaluate(const QTomlValue& input,
                                        const QTomlValue& args,
                                        QString*          runtimeError) const
{
    if(runtimeError)
        runtimeError->clear();
    if(!m_ast)
        return {};
    return TqEval::run(*m_ast, input, runtimeError, args);
}
