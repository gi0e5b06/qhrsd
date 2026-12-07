// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomldocument.h"
#include "qtomlparseerror.h"
#include "tomlpp.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qfile.h>
#include <QtCore/qsavefile.h>
#include <QtCore/qtextstream.h>

#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

// 1-based line and column of a parse offset
static void
        lineColumn(QByteArrayView data, int offset, int* line, int* column)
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

// Exit codes: 0 ok, 2 I/O error, 3 usage error, 5 invalid TOML
enum ExitCode
{
    ExitOk          = 0,
    ExitIoError     = 2,
    ExitUsageCode   = 3,
    ExitSyntaxError = 5
};

static bool readInput(const QString& path, QByteArray& out, QString& error)
{
    QFile file(path);
    if(path == u"-"_s)
    {
        if(!file.open(stdin, QIODevice::ReadOnly))
        {
            error = u"toml-fmt: cannot read standard input: %1"_s.arg(
                    file.errorString());
            return false;
        }
    }
    else if(!file.open(QIODevice::ReadOnly))
    {
        error = u"toml-fmt: cannot open %1: %2"_s.arg(path,
                                                      file.errorString());
        return false;
    }
    out = file.readAll();
    return true;
}

static bool writeOutput(const QString& path,
                        const QString& content,
                        QString&       error)
{
    if(path.isEmpty())
    {
        QTextStream stream(stdout);
        stream.setEncoding(QStringConverter::Utf8);
        stream << content;
        return true;
    }
    // Atomic write, like sort/sed -i: temp file + rename (QSaveFile). The
    // original is never lost, even if the write fails midway.
    QSaveFile file(path);
    // User-edited files: the Qt documentation recommends the direct-write
    // fallback when the directory is not writable (only the file is).
    // Atomicity is lost in that fallback case only.
    file.setDirectWriteFallback(true);
    if(!file.open(QIODevice::WriteOnly))
    {
        error = u"toml-fmt: cannot write %1: %2"_s.arg(path,
                                                       file.errorString());
        return false;
    }
    file.write(content.toUtf8());
    if(!file.commit())
    {
        error = u"toml-fmt: cannot write %1: %2"_s.arg(path,
                                                       file.errorString());
        return false;
    }
    return true;
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"Osange"_s);
    QCoreApplication::setApplicationName(u"toml-fmt"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(
            u"Format a TOML document like toml-pp (canonical values, "
            "single spaces, collapsed blank lines, tables keep their "
            "original mode, comments preserved) and additionally align "
            "the '=' and the trailing comments of consecutive entries, "
            "and wrap arrays whose single-line form exceeds the width. "
            "Strings are canonicalized to the single-line form when it "
            "fits; otherwise literals are kept verbatim and basic strings "
            "are folded."_s);
    const QCommandLineOption helpOption    = parser.addHelpOption();
    const QCommandLineOption versionOption = parser.addVersionOption();

    const QCommandLineOption compactOption(
            QStringList{u"c"_s, u"compact"_s},
            u"No indentation, no blank lines, no alignment"_s);
    const QCommandLineOption stripOption(u"strip-comments"_s,
                                         u"Remove all comments"_s);
    const QCommandLineOption noAlignOption(
            QStringList{u"no-align"_s}, u"Do not align '=' and comments"_s);
    const QCommandLineOption indentOption(
            QStringList{u"I"_s, u"indent"_s},
            u"Indent keys by <n> spaces per table level (default: 0, keys "
            "in column 0 as in the specification examples)"_s,
            u"n"_s, u"0"_s);
    const QCommandLineOption widthOption(
            QStringList{u"w"_s, u"width"_s},
            u"Wrap arrays wider than <n> columns, one element per line "
            "(default: 80, 0: never wrap)"_s,
            u"n"_s, u"80"_s);
    const QCommandLineOption outputOption(
            QStringList{u"o"_s, u"output"_s},
            u"Write to <file> instead of standard output"_s, u"file"_s);
    const QCommandLineOption inPlaceOption(
            QStringList{u"i"_s, u"in-place"_s},
            u"Edit the input file in place instead of writing to standard "
            "output (no backup)"_s);
    const QCommandLineOption sortKeysOption(
            QStringList{u"s"_s, u"sort-keys"_s},
            u"Sort the entries of each table (code-point order of the full "
            "key; the table headers, including [[array of tables]], keep "
            "their order; comments follow their entry)"_s);
    const QCommandLineOption normalizeDatesOption(
            QStringList{u"d"_s, u"normalize-dates"_s},
            u"Normalize the spelling of date/time values (uppercase T and "
            "Z; the values themselves are unchanged)"_s);
    const QCommandLineOption utcOption(
            u"utc"_s,
            u"Shift offset date-times to UTC, keeping the fraction digits "
            "(local date-times are untouched)"_s);
    const QCommandLineOption unfoldOption(
            QStringList{u"U"_s, u"unfold"_s},
            u"De-inline inline tables into [table] headers and entries"_s);
    const QCommandLineOption foldOption(
            QStringList{u"F"_s, u"fold"_s},
            u"Fold [table] headers into inline tables (only without any "
            "comment, without sub-table, and fitting the width; never "
            "[[array of tables]])"_s);
    const QCommandLineOption showErrorsOption(
            u"show-errors"_s,
            u"Show error messages on standard error (default)"_s);
    const QCommandLineOption hideErrorsOption(
            u"hide-errors"_s,
            u"Hide error messages; only the exit code reports them"_s);
    parser.addOption(compactOption);
    parser.addOption(stripOption);
    parser.addOption(noAlignOption);
    parser.addOption(indentOption);
    parser.addOption(widthOption);
    parser.addOption(outputOption);
    parser.addOption(inPlaceOption);
    parser.addOption(sortKeysOption);
    parser.addOption(normalizeDatesOption);
    parser.addOption(utcOption);
    parser.addOption(unfoldOption);
    parser.addOption(foldOption);
    parser.addOption(showErrorsOption);
    parser.addOption(hideErrorsOption);
    parser.addPositionalArgument(
            u"file"_s,
            u"TOML file to format; '-' or no argument reads standard "
            "input"_s,
            u"[file]"_s);

    if(!parser.parse(app.arguments()))
    {
        std::fprintf(stderr, "toml-fmt: %s\n",
                     qPrintable(parser.errorText()));
        return ExitUsageCode;
    }
    if(parser.isSet(helpOption))
        parser.showHelp(ExitOk);
    if(parser.isSet(versionOption))
    {
        parser.showVersion();
        return ExitOk;
    }

    const bool hideErrors = parser.isSet(hideErrorsOption);

    bool            indentOk = false;
    bool            widthOk  = false;
    const int       indent   = parser.value(indentOption).toInt(&indentOk);
    const int       width    = parser.value(widthOption).toInt(&widthOk);
    TomlPp::Options options;
    options.indent         = indent;
    options.compact        = parser.isSet(compactOption);
    options.stripComments  = parser.isSet(stripOption);
    options.align          = !parser.isSet(noAlignOption) && !options.compact;
    options.width          = width;
    options.sortKeys       = parser.isSet(sortKeysOption);
    options.normalizeDates = parser.isSet(normalizeDatesOption);
    options.utc            = parser.isSet(utcOption);
    options.unfold         = parser.isSet(unfoldOption);
    options.fold           = parser.isSet(foldOption);

    const QStringList positionals = parser.positionalArguments();
    if(positionals.size() > 1 || !indentOk || indent < 0 || !widthOk
       || width < 0 || (options.unfold && options.fold))
    {
        std::fprintf(stderr, "toml-fmt: invalid usage\n");
        if(options.unfold && options.fold)
            std::fprintf(stderr,
                         "toml-fmt: --unfold and --fold are mutually "
                         "exclusive\n");
        parser.showHelp(ExitUsageCode);
    }

    const QString inputPath
            = positionals.isEmpty() ? u"-"_s : positionals.first();
    // --in-place edits a real file: no standard input, no --output
    if(parser.isSet(inPlaceOption)
       && (inputPath == u"-"_s || parser.isSet(outputOption)))
    {
        std::fprintf(stderr,
                     "toml-fmt: --in-place requires an input file and "
                     "excludes --output\n");
        parser.showHelp(ExitUsageCode);
    }

    QByteArray bytes;
    QString    error;
    if(!readInput(inputPath, bytes, error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "%s\n", qPrintable(error));
        return ExitIoError;
    }

    QTomlParseError parseError;
    QString         input;
    QTomlDocument::fromUtf8(bytes, &parseError, &input);
    if(parseError.error != QTomlParseError::NoError)
    {
        if(!hideErrors)
        {
            int line = 0, column = 0;
            lineColumn(bytes, parseError.offset, &line, &column);
            std::fprintf(stderr, "%s:%d:%d: %s [toml-fmt]\n",
                         qPrintable(inputPath), line, column,
                         qPrintable(parseError.errorString()));
        }
        return ExitSyntaxError;
    }

    QString output;
    if(!TomlPp::format(input, options, &output, &error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "%s\n", qPrintable(error));
        return ExitSyntaxError;
    }

    if(!writeOutput(parser.isSet(inPlaceOption) ? inputPath
                                                : parser.value(outputOption),
                    output, error))
    {
        if(!hideErrors)
            std::fprintf(stderr, "%s\n", qPrintable(error));
        return ExitIoError;
    }
    return ExitOk;
}
