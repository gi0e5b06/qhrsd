// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tomlcheck.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>

#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

// Exit codes, unified across the QToml tools: 0 every input is valid,
// 2 I/O error, 3 usage error, 5 at least one input is invalid TOML
enum ExitCode
{
    ExitValid       = 0,
    ExitIoError     = 2,
    ExitUsageError  = 3,
    ExitSyntaxError = 5
};

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"Osange"_s);
    QCoreApplication::setApplicationName(u"toml-check"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(
            u"Validate TOML documents without "_s
            "producing any output: exit 0 when "
            "every input is valid, 1 when one is "
            "invalid. Used to run parser "
            "conformance batteries."_s);
    const QCommandLineOption helpOption    = parser.addHelpOption();
    const QCommandLineOption versionOption = parser.addVersionOption();

    const QCommandLineOption showErrorsOption(
            QStringList{u"e"_s, u"show-errors"_s},
            u"Show the error of the first invalid input on standard error "_s
            "(the parser stops at the first error)"_s);
    parser.addOption(showErrorsOption);
    parser.addPositionalArgument(
            u"file"_s,
            u"TOML files to check; '-' or no argument reads standard input; "_s
            "checking stops at the first invalid file"_s,
            u"[file...]"_s);

    if(!parser.parse(app.arguments()))
    {
        std::fprintf(stderr, "toml-check: %s\n",
                     qPrintable(parser.errorText()));
        return ExitUsageError;
    }
    if(parser.isSet(helpOption))
        parser.showHelp(ExitValid);
    if(parser.isSet(versionOption))
    {
        parser.showVersion();
        return ExitValid;
    }

    TomlCheck::Report       report;
    const TomlCheck::Status status
            = TomlCheck::check(parser.positionalArguments(), &report);
    if(status == TomlCheck::Status::Valid)
        return ExitValid;

    if(parser.isSet(showErrorsOption) && !report.message.isEmpty())
    {
        QString where = report.file;
        if(report.line > 0)
            where += u":%1:%2"_s.arg(report.line).arg(report.column);
        std::fprintf(stderr, "%s: %s [toml-check]\n", qPrintable(where),
                     qPrintable(report.message));
    }
    return status == TomlCheck::Status::IoError ? ExitIoError
                                                : ExitSyntaxError;
}
