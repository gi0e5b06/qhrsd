// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlarray.h"
#include "qtomldocument.h"
#include "qtomlobject.h"
#include "tqeval_p.h"
#include "tqfilter.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qfile.h>
#include <QtCore/qjsonarray.h>
#include <QtCore/qjsondocument.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qjsonvalue.h>

#include <cmath>
#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// 1-based line and column of a parse byte offset
void lineColumn(QByteArrayView data, int offset, int* line, int* column)
{
    int l = 1;
    int c = 1;
    if(data.startsWith(QByteArrayView("\xEF\xBB\xBF", 3)))
        data = data.sliced(3);
    const qsizetype end = qMin(offset < 0 ? qsizetype(0) : qsizetype(offset),
                               data.size());
    for(qsizetype i = 0; i < end; ++i)
    {
        if(data[i] == '\n')
        {
            ++l;
            c = 1;
        }
        else
        {
            ++c;
        }
    }
    *line   = l;
    *column = c;
}

}  // namespace

// Exit codes: jq 1.7 for evaluation (0-5 where jq defines them), unified
// input classification (2 I/O, 5 syntax, 3 usage) shared by the QToml tools
enum ExitCode
{
    ExitOk           = 0,
    ExitFalseOrNull  = 1,  // with --exit-status: last output false or null
    ExitIoError      = 2,  // unreadable file
    ExitFilterError  = 3,  // filter does not compile (jq 3)
    ExitNoOutput     = 4,  // with --exit-status: no output at all (jq 4)
    ExitSyntaxError  = 5,  // invalid TOML in the input
    ExitRuntimeError = 6,  // error raised during evaluation (jq 5)
    ExitUsageError   = 3   // bad command line
};

static bool readInput(const QString& path, QByteArray& out, QString& error)
{
    QFile file(path);
    if(path == u"-"_s)
    {
        if(!file.open(stdin, QIODevice::ReadOnly))
        {
            error = u"tq: cannot read standard input: %1"_s.arg(
                    file.errorString());
            return false;
        }
    }
    else if(!file.open(QIODevice::ReadOnly))
    {
        error = u"tq: cannot open %1: %2"_s.arg(path, file.errorString());
        return false;
    }
    out = file.readAll();
    return true;
}

// JSON text (for --argjson / --jsonargs) to a QTomlValue
static bool
        jsonToValue(const QJsonValue& json, QTomlValue* out, QString* error)
{
    switch(json.type())
    {
        case QJsonValue::Null:
            *out = QTomlValue();
            return true;
        case QJsonValue::Bool:
            *out = QTomlValue(json.toBool());
            return true;
        case QJsonValue::Double:
        {
            const double number = json.toDouble();
            if(std::floor(number) == number && std::fabs(number) < 9.0e15)
                *out = QTomlValue(qint64(number));
            else
                *out = QTomlValue(number);
            return true;
        }
        case QJsonValue::String:
            *out = QTomlValue(json.toString());
            return true;
        case QJsonValue::Array:
        {
            QTomlArray array;
            for(const QJsonValue& element: json.toArray())
            {
                QTomlValue converted;
                if(!jsonToValue(element, &converted, error))
                    return false;
                array.append(converted);
            }
            *out = QTomlValue(array);
            return true;
        }
        case QJsonValue::Object:
        {
            QTomlObject       table;
            const QJsonObject object = json.toObject();
            for(auto it = object.begin(); it != object.end(); ++it)
            {
                QTomlValue converted;
                if(!jsonToValue(it.value(), &converted, error))
                    return false;
                table.insert(it.key(), converted);
            }
            *out = QTomlValue(table);
            return true;
        }
        default:
            *error = u"unsupported JSON value"_s;
            return false;
    }
}

static bool
        jsonTextToValue(const QString& text, QTomlValue* out, QString* error)
{
    QJsonParseError     parseError;
    const QJsonDocument document
            = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if(parseError.error == QJsonParseError::NoError && !document.isNull())
    {
        if(document.isArray())
            return jsonToValue(QJsonValue(document.array()), out, error);
        return jsonToValue(QJsonValue(document.object()), out, error);
    }
    // QJsonDocument does not wrap standalone scalars on every Qt version
    const QString trimmed = text.trimmed();
    if(trimmed == u"null"_s)
    {
        *out = QTomlValue();
        return true;
    }
    if(trimmed == u"true"_s)
    {
        *out = QTomlValue(true);
        return true;
    }
    if(trimmed == u"false"_s)
    {
        *out = QTomlValue(false);
        return true;
    }
    bool         ok     = false;
    const double number = trimmed.toDouble(&ok);
    if(ok)
    {
        if(std::floor(number) == number && std::fabs(number) < 9.0e15)
            *out = QTomlValue(qint64(number));
        else
            *out = QTomlValue(number);
        return true;
    }
    *error = u"invalid JSON: %1"_s.arg(parseError.errorString());
    return false;
}

// -S / --sort-keys: rebuild every table with sorted keys, recursively
static QTomlValue sortKeysDeep(const QTomlValue& value)
{
    if(value.isObject())
    {
        const QTomlObject source = value.toObject();
        QStringList       keys   = source.keys();
        keys.sort();
        QTomlObject sorted;
        for(const QString& key: keys)
            sorted.insert(key, sortKeysDeep(source.value(key)));
        return QTomlValue(sorted);
    }
    if(value.isArray())
    {
        QTomlArray sorted;
        for(const QTomlValue& element: value.toArray())
            sorted.append(sortKeysDeep(element));
        return QTomlValue(sorted);
    }
    return value;
}

struct TqOptions
{
    bool       rawOutput  = false;
    bool       exitStatus = false;
    bool       hideErrors = false;
    bool       nullInput  = false;  // -n
    bool       slurp      = false;  // -s
    bool       rawInput   = false;  // -R
    bool       joinOutput = false;  // -j (implies raw strings, no newline)
    bool       sortKeys   = false;  // -S
    QTomlValue argsValue;           // value of $ARGS
};

static int run(const QString&     filterText,
               const QStringList& files,
               const TqOptions&   options)
{
    const QTomlFilter filter(filterText);
    if(!filter.isValid())
    {
        if(!options.hideErrors)
            std::fprintf(stderr, "tq: compile error: %s\n",
                         qPrintable(filter.errorString()));
        return ExitFilterError;
    }

    QStringList paths = files;
    if(paths.isEmpty())
        paths.append(u"-"_s);

    // The stream of inputs, in jq order: -n gives one null input without
    // reading anything; -R turns lines (or the whole text with -s) into
    // strings; -s collects all documents into one array.
    QList<QTomlValue> inputs;
    if(options.nullInput)
    {
        inputs.append(QTomlValue());
    }
    else if(options.rawInput && options.slurp)
    {
        QByteArray all;
        for(const QString& path: paths)
        {
            QByteArray bytes;
            QString    error;
            if(!readInput(path, bytes, error))
            {
                if(!options.hideErrors)
                    std::fprintf(stderr, "%s\n", qPrintable(error));
                return ExitIoError;
            }
            all += bytes;
        }
        inputs.append(QTomlValue(QString::fromUtf8(all)));
    }
    else if(options.rawInput)
    {
        for(const QString& path: paths)
        {
            QByteArray bytes;
            QString    error;
            if(!readInput(path, bytes, error))
            {
                if(!options.hideErrors)
                    std::fprintf(stderr, "%s\n", qPrintable(error));
                return ExitIoError;
            }
            qsizetype start = 0;
            while(start < bytes.size())
            {
                const qsizetype newline = bytes.indexOf('\n', start);
                const qsizetype end = newline >= 0 ? newline : bytes.size();
                inputs.append(QTomlValue(
                        QString::fromUtf8(bytes.mid(start, end - start))));
                start = newline >= 0 ? newline + 1 : bytes.size();
            }
        }
    }
    else if(options.slurp)
    {
        QTomlArray all;
        for(const QString& path: paths)
        {
            QByteArray bytes;
            QString    error;
            if(!readInput(path, bytes, error))
            {
                if(!options.hideErrors)
                    std::fprintf(stderr, "%s\n", qPrintable(error));
                return ExitIoError;
            }
            QTomlParseError     parseError;
            const QTomlDocument document
                    = QTomlDocument::fromUtf8(bytes, &parseError);
            if(parseError.error != QTomlParseError::NoError)
            {
                if(!options.hideErrors)
                {
                    int line = 0, column = 0;
                    lineColumn(bytes, parseError.offset, &line, &column);
                    std::fprintf(stderr, "%s:%d:%d: %s [tq]\n",
                                 qPrintable(path), line, column,
                                 qPrintable(parseError.errorString()));
                }
                return ExitSyntaxError;
            }
            all.append(QTomlValue(document.object()));
        }
        inputs.append(QTomlValue(all));
    }
    else
    {
        for(const QString& path: paths)
        {
            QByteArray bytes;
            QString    error;
            if(!readInput(path, bytes, error))
            {
                if(!options.hideErrors)
                    std::fprintf(stderr, "%s\n", qPrintable(error));
                return ExitIoError;
            }
            // jq: an empty input is no document at all, so it produces no
            // output (and --exit-status then reports 4). Checked on the raw
            // bytes: no decode detour.
            QByteArrayView content(bytes);
            if(content.startsWith(QByteArrayView("\xEF\xBB\xBF", 3)))
                content = content.sliced(3);
            bool hasContent = false;
            for(const char ch: content)
            {
                if(ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r'
                   && ch != '\v' && ch != '\f')
                {
                    hasContent = true;
                    break;
                }
            }
            if(!hasContent)
                continue;
            QTomlParseError     parseError;
            const QTomlDocument document
                    = QTomlDocument::fromUtf8(bytes, &parseError);
            if(parseError.error != QTomlParseError::NoError)
            {
                if(!options.hideErrors)
                {
                    int line = 0, column = 0;
                    lineColumn(bytes, parseError.offset, &line, &column);
                    std::fprintf(stderr, "%s:%d:%d: %s [tq]\n",
                                 qPrintable(path), line, column,
                                 qPrintable(parseError.errorString()));
                }
                return ExitSyntaxError;
            }
            inputs.append(QTomlValue(document.object()));
        }
    }

    bool lastWasFalse = false;
    bool hadOutput    = false;
    for(const QTomlValue& input: inputs)
    {
        QString                 runtimeError;
        const QList<QTomlValue> results
                = filter.evaluate(input, options.argsValue, &runtimeError);
        // Results accumulate as UTF-8 bytes (no QString detour) and go
        // to stdout in one write; jq also prints what it produced
        // before raising a runtime error.
        QByteArray out;
        for(const QTomlValue& value: results)
        {
            hadOutput    = true;
            lastWasFalse = value.isUndefined()
                           || (value.isBoolean() && !value.toBool());
            const QTomlValue written
                    = options.sortKeys ? sortKeysDeep(value) : value;
            if((options.rawOutput || options.joinOutput)
               && written.isString())
                out += written.toString().toUtf8();
            else
                out += TqHelpers::toTextBytes(written);
            if(!options.joinOutput)
                out += '\n';
        }
        if(!out.isEmpty())
            std::fwrite(out.constData(), 1, out.size(), stdout);
        if(!runtimeError.isEmpty())
        {
            if(!options.hideErrors)
                std::fprintf(stderr, "tq: error: %s\n",
                             qPrintable(runtimeError));
            return ExitRuntimeError;
        }
    }
    if(options.exitStatus)
    {
        if(!hadOutput)
            return ExitNoOutput;
        if(lastWasFalse)
            return ExitFalseOrNull;
    }
    return ExitOk;
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"Osange"_s);
    QCoreApplication::setApplicationName(u"tq"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    // --arg/--argjson carry two values each and --args/--jsonargs change
    // the meaning of the remaining positionals, so they are lifted out
    // before QCommandLineParser sees them.
    QStringList       arguments;
    QTomlObject       namedArguments;
    QTomlArray        positionalArguments;
    bool              argsMode     = false;
    bool              jsonArgsMode = false;
    const QStringList argvList     = app.arguments();
    arguments.reserve(argvList.size());
    for(int i = 0; i < argvList.size(); ++i)
    {
        const QString& token = argvList.at(i);
        if(i == 0)
        {
            arguments.append(token);
            continue;
        }
        if(token == u"--args"_s)
        {
            argsMode = true;
            continue;
        }
        if(token == u"--jsonargs"_s)
        {
            jsonArgsMode = true;
            continue;
        }
        if(token == u"--arg"_s || token == u"--argjson"_s)
        {
            if(i + 2 >= argvList.size())
            {
                std::fprintf(stderr,
                             "tq: %s requires two values: name and value\n"
                             "Try 'tq --help' for more information.\n",
                             qPrintable(token));
                return ExitUsageError;
            }
            if(token == u"--arg"_s)
            {
                namedArguments.insert(argvList.at(i + 1),
                                      QTomlValue(argvList.at(i + 2)));
            }
            else
            {
                QTomlValue value;
                QString    error;
                if(!jsonTextToValue(argvList.at(i + 2), &value, &error))
                {
                    std::fprintf(stderr, "tq: --argjson %s: %s\n",
                                 qPrintable(argvList.at(i + 1)),
                                 qPrintable(error));
                    return ExitUsageError;
                }
                namedArguments.insert(argvList.at(i + 1), value);
            }
            i += 2;
            continue;
        }
        arguments.append(token);
    }

    QCommandLineParser cli;
    cli.setApplicationDescription(
            u"tq - filter TOML documents with jq-like expressions.\n"
            u"jq 1.7 language subset working on TOML values: pipes |, "
            u"comma,\n"
            u"field access, indexes, iteration, alternative //, and/or,\n"
            u"comparisons, arithmetic, [..] {..} construction, if/then/end\n"
            u"and a set of builtins (length, map, select, sort_by, ...)."_s);
    const QCommandLineOption helpOption    = cli.addHelpOption();
    const QCommandLineOption versionOption = cli.addVersionOption();
    const QCommandLineOption rawOption({u"r"_s, u"raw-output"_s},
                                       u"Output strings without quotes"_s);
    const QCommandLineOption exitOption(
            {u"e"_s, u"exit-status"_s},
            u"Exit 1 if the last output was false or null, 4 if there was "
            u"no output"_s);
    const QCommandLineOption showErrorsOption(
            u"show-errors"_s,
            u"Show error messages on standard error (default)"_s);
    const QCommandLineOption hideErrorsOption(
            u"hide-errors"_s,
            u"Hide error messages; only the exit code reports them"_s);
    const QCommandLineOption nullOption(
            {u"n"_s, u"null-input"_s},
            u"Use null as the single input value; do not read any input"_s);
    const QCommandLineOption slurpOption(
            {u"s"_s, u"slurp"_s},
            u"Read all inputs into an array and run the filter once"_s);
    const QCommandLineOption rawInputOption(
            {u"R"_s, u"raw-input"_s},
            u"Read each input line as a string (the whole text with -s)"_s);
    const QCommandLineOption compactOption(
            {u"c"_s, u"compact-output"_s},
            u"Compact output (already the tq default, accepted for jq "
            u"compatibility)"_s);
    const QCommandLineOption tabOption(
            u"tab"_s,
            u"Use tabs for indentation (no-op: tq output is single-line, "
            u"accepted for jq compatibility)"_s);
    const QCommandLineOption joinOption(
            {u"j"_s, u"join-output"_s},
            u"Like -r, with no newline between the outputs"_s);
    const QCommandLineOption sortKeysOption(
            {u"S"_s, u"sort-keys"_s},
            u"Sort the keys of every object on output"_s);
    cli.addOption(rawOption);
    cli.addOption(exitOption);
    cli.addOption(showErrorsOption);
    cli.addOption(hideErrorsOption);
    cli.addOption(nullOption);
    cli.addOption(slurpOption);
    cli.addOption(rawInputOption);
    cli.addOption(compactOption);
    cli.addOption(tabOption);
    cli.addOption(joinOption);
    cli.addOption(sortKeysOption);
    cli.addPositionalArgument(u"filter"_s,
                              u"Path filter, for example '.owner.name'"_s);
    cli.addPositionalArgument(u"file"_s,
                              u"TOML files ('-' or none: standard input); "
                              u"with --args or --jsonargs, the values "
                              u"instead of files"_s,
                              u"[file...]"_s);
    if(!cli.parse(arguments))
    {
        std::fprintf(stderr, "tq: %s\n", qPrintable(cli.errorText()));
        return ExitUsageError;
    }
    if(cli.isSet(helpOption))
        cli.showHelp(ExitOk);
    if(cli.isSet(versionOption))
    {
        cli.showVersion();
        return ExitOk;
    }

    const QStringList positional = cli.positionalArguments();
    if(positional.isEmpty())
        cli.showHelp(ExitUsageError);
    const QString filterText = positional.first();

    TqOptions options;
    options.rawOutput  = cli.isSet(rawOption);
    options.exitStatus = cli.isSet(exitOption);
    options.hideErrors = cli.isSet(hideErrorsOption);
    options.nullInput  = cli.isSet(nullOption);
    options.slurp      = cli.isSet(slurpOption);
    options.rawInput   = cli.isSet(rawInputOption);
    options.joinOutput = cli.isSet(joinOption);
    options.sortKeys   = cli.isSet(sortKeysOption);

    // With --args / --jsonargs everything after the filter is an argument,
    // not a file
    QStringList files;
    if(!argsMode && !jsonArgsMode)
        files = positional.mid(1);
    else
    {
        for(int i = 1; i < positional.size(); ++i)
        {
            if(!jsonArgsMode)
            {
                positionalArguments.append(QTomlValue(positional.at(i)));
                continue;
            }
            QTomlValue value;
            QString    error;
            if(!jsonTextToValue(positional.at(i), &value, &error))
            {
                std::fprintf(stderr, "tq: --jsonargs: %s: %s\n",
                             qPrintable(positional.at(i)), qPrintable(error));
                return ExitUsageError;
            }
            positionalArguments.append(value);
        }
    }
    QTomlObject argsObject;
    argsObject.insert(u"positional"_s, QTomlValue(positionalArguments));
    argsObject.insert(u"named"_s, QTomlValue(namedArguments));
    options.argsValue = QTomlValue(argsObject);

    return run(filterText, files, options);
}
