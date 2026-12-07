// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomldocument.h"

#include "../convert/convertio.h"
#include "../convert/tomljsonconvert.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qjsondocument.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qjsonvalue.h>

#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// 1-based line and column of a parse offset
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

enum ExitCode
{
    ExitOk           = 0,
    ExitIoError      = 2,  // unreadable file
    ExitSyntaxError  = 5,  // invalid TOML/JSON in the input
    ExitIncompatible = 6,  // not translatable: nothing is written
    ExitUsageError   = 3
};

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"Osange"_s);
    QCoreApplication::setApplicationName(u"toml2json"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    QCommandLineParser cli;
    cli.setApplicationDescription(
            u"toml2json - convert a TOML document to JSON.\n"
            u"All-or-nothing: if any value has no JSON equivalent (dates,\n"
            u"inf/nan, integers beyond double precision), nothing is "
            u"written\n"
            u"and the exit code is 6."_s);
    const QCommandLineOption helpOption    = cli.addHelpOption();
    const QCommandLineOption versionOption = cli.addVersionOption();
    ConvertIo::addOptions(&cli);
    const QCommandLineOption showErrorsOption(
            u"show-errors"_s,
            u"Show error messages on standard error (default)"_s);
    const QCommandLineOption hideErrorsOption(
            u"hide-errors"_s,
            u"Hide error messages; only the exit code reports them"_s);
    const QCommandLineOption compactOption(
            u"c"_s,
            u"Write single-line JSON (no whitespace, like the default"
            u" output of jq); the default is the indented layout of"
            u" QJsonDocument"_s);
    cli.addOption(showErrorsOption);
    cli.addOption(hideErrorsOption);
    cli.addOption(compactOption);
    cli.addPositionalArgument(u"file"_s,
                              u"TOML file ('-' or none: standard input)"_s,
                              u"[file]"_s);
    if(!cli.parse(app.arguments()))
    {
        std::fprintf(stderr, "toml2json: %s\n", qPrintable(cli.errorText()));
        return ExitUsageError;
    }
    if(cli.isSet(helpOption))
        cli.showHelp(ExitOk);
    if(cli.isSet(versionOption))
    {
        cli.showVersion();
        return ExitOk;
    }

    const bool hideErrors = cli.isSet(hideErrorsOption);
    const bool compact    = cli.isSet(compactOption);

    const ConvertIo io(cli, cli.positionalArguments());

    QByteArray bytes;
    QString    error;
    if(!io.readInput(&bytes, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "toml2json: %s\n", qPrintable(error));
        return ExitIoError;
    }

    QTomlParseError     parseError;
    const QTomlDocument document
            = QTomlDocument::fromUtf8(bytes, &parseError);
    if(parseError.error != QTomlParseError::NoError)
    {
        if(!hideErrors)
        {
            int line = 0, column = 0;
            lineColumn(bytes, parseError.offset, &line, &column);
            std::fprintf(stderr, "%s:%d:%d: invalid TOML: %s [toml2json]\n",
                         qPrintable(io.inputPath()), line, column,
                         qPrintable(parseError.errorString()));
        }
        return ExitSyntaxError;
    }

    // JSON text written directly from the TOML tree: no QJsonValue/CBOR
    // intermediate representation (the QJsonDocument detour cost more
    // than the parsing itself on large documents). The indented layout
    // roughly doubles the size; compact stays near the input size.
    // Reserve once, up front.
    QByteArray jsonText;
    jsonText.reserve(compact ? bytes.size() + bytes.size() / 8
                             : bytes.size() * 2);
    if(!TomlJsonConvert::tomlToJsonText(document.object(), &jsonText, &error,
                                        compact))
    {
        if(!hideErrors)
            std::fprintf(stderr, "toml2json: cannot convert: %s\n",
                         qPrintable(error));
        return ExitIncompatible;
    }

    if(!jsonText.endsWith('\n'))
        jsonText += '\n';
    if(!io.writeOutput(jsonText, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "toml2json: %s\n", qPrintable(error));
        return ExitIoError;
    }
    return ExitOk;
}
