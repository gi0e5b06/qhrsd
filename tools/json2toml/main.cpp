// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomlwriter_p.h"
#include "qjsondocument.h"
#include "qjsonparseerror.h"

#include "../convert/convertio.h"
#include "../convert/tomljsonconvert.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>

#include <cstdio>

namespace oj = osange::json;
using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// 1-based line and column of a byte offset (our oj::QJsonParseError offsets
// are byte offsets, like the TOML parser's)
void lineColumn(QByteArrayView data, int offset, int* line, int* column)
{
    int             l   = 1;
    int             c   = 1;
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
    QCoreApplication::setApplicationName(u"json2toml"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    QCommandLineParser cli;
    cli.setApplicationDescription(
            u"json2toml - convert a JSON document to TOML.\n"
            u"All-or-nothing: if any value has no TOML equivalent (null,\n"
            u"non-object root), nothing is written and the exit code is 6.\n"
            u"Integral numbers become TOML integers, the others floats."_s);
    const QCommandLineOption helpOption    = cli.addHelpOption();
    const QCommandLineOption versionOption = cli.addVersionOption();
    ConvertIo::addOptions(&cli);
    const QCommandLineOption showErrorsOption(
            u"show-errors"_s,
            u"Show error messages on standard error (default)"_s);
    const QCommandLineOption hideErrorsOption(
            u"hide-errors"_s,
            u"Hide error messages; only the exit code reports them"_s);
    cli.addOption(showErrorsOption);
    cli.addOption(hideErrorsOption);
    cli.addPositionalArgument(u"file"_s,
                              u"JSON file ('-' or none: standard input)"_s,
                              u"[file]"_s);
    if(!cli.parse(app.arguments()))
    {
        std::fprintf(stderr, "json2toml: %s\n", qPrintable(cli.errorText()));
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

    const ConvertIo io(cli, cli.positionalArguments());

    QByteArray bytes;
    QString    error;
    if(!io.readInput(&bytes, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "json2toml: %s\n", qPrintable(error));
        return ExitIoError;
    }

    oj::QJsonParseError     parseError;
    const oj::QJsonDocument document
            = oj::QJsonDocument::fromJson(bytes, &parseError);
    if(parseError.error != oj::QJsonParseError::NoError)
    {
        if(!hideErrors)
        {
            int line = 0, column = 0;
            lineColumn(bytes, parseError.offset, &line, &column);
            std::fprintf(stderr, "%s:%d:%d: invalid JSON: %s [json2toml]\n",
                         qPrintable(io.inputPath()), line, column,
                         qPrintable(parseError.errorString()));
        }
        return ExitSyntaxError;
    }

    // Direct engine-to-engine conversion (no QJsonValue/QTomlValue
    // tree walk); a non-object root fails here too (a TOML document is
    // always a table).
    QTomlValue value;
    if(!TomlJsonConvert::jsonToToml(document, &value, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "json2toml: cannot convert: %s\n",
                         qPrintable(error));
        return ExitIncompatible;
    }

    QByteArray out = QTomlWriter::writeBytes(value.toObject());
    if(!out.endsWith('\n'))
        out += '\n';
    if(!io.writeOutput(out, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "json2toml: %s\n", qPrintable(error));
        return ExitIoError;
    }
    return ExitOk;
}
