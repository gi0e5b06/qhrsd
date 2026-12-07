// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "qtomldocument.h"
#include "qtomlparseerror.h"
#include "qjsondocument.h"
#include "qjsonparseerror.h"
#include "tomlvalidate.h"

#include <QtCore/qcommandlineparser.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qhash.h>
#include <QtCore/qsavefile.h>
#include <QtCore/qtextstream.h>

#include <cstdio>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

enum ExitCode
{
    ExitOk      = 0,  // every input conforms to the schema
    ExitInvalid = 1,  // at least one input violates the schema
    ExitIoError = 2,
    ExitUsage   = 3,  // bad options or invalid/unreadable schema
    ExitSyntax  = 5   // input is not valid TOML
};

bool readBytes(const QString& path, QByteArray& out, QString& error)
{
    QFile file(path);
    if(path == u"-"_s)
    {
        if(!file.open(stdin, QIODevice::ReadOnly))
        {
            error = u"toml-validate: cannot read standard input: %1"_s.arg(
                    file.errorString());
            return false;
        }
    }
    else if(!file.open(QIODevice::ReadOnly))
    {
        error = u"toml-validate: cannot open %1: %2"_s.arg(
                path, file.errorString());
        return false;
    }
    out = file.readAll();
    return true;
}

// Loads a schema file: JSON first, then the equivalent TOML encoding
// (the two grammars are disjoint at document level).
bool loadSchemaFile(const QString&               path,
                    osange::json::QJsonDocument* out,
                    QString&                     error)
{
    QByteArray bytes;
    if(!readBytes(path, bytes, error))
        return false;
    osange::json::QJsonParseError jsonError;
    *out = osange::json::QJsonDocument::fromJson(bytes, &jsonError);
    if(jsonError.error == osange::json::QJsonParseError::NoError
       && !out->isNull())
        return true;
    QTomlParseError     tomlParseError;
    const QTomlDocument tomlSchema
            = QTomlDocument::fromUtf8(bytes, &tomlParseError);
    QString convertError;
    if(tomlParseError.error == QTomlParseError::NoError
       && TomlValidate::schemaFromToml(tomlSchema, out, &convertError))
        return true;
    if(tomlParseError.error != QTomlParseError::NoError)
    {
        error = u"toml-validate: invalid JSON schema: %1"
                u" (not valid TOML either: %2)"_s.arg(
                        jsonError.errorString(),
                        tomlParseError.errorString());
    }
    else
    {
        error = u"toml-validate: schema: %1"_s.arg(convertError);
    }
    return false;
}

// Turns a schema URI into the base name of its local file, as in
// https://json-schema.org/draft-07/schema -> json-schema_org_draft-07_schema
// (the fragment is dropped, every / and . becomes _, anything outside
// [-_a-zA-Z0-9] is removed).
QString uriToFileName(QString uri)
{
    const qsizetype fragment = uri.indexOf(u'#');
    if(fragment >= 0)
        uri.truncate(fragment);
    const qsizetype scheme = uri.indexOf(u"://"_s);
    if(scheme >= 0)
        uri.remove(0, scheme + 3);
    QString out;
    for(const QChar c: uri)
    {
        if(c == u'/' || c == u'.')
            out += u'_';
        else if(c.isLetterOrNumber() || c == u'-' || c == u'_')
            out += c;
    }
    return out;
}

bool isAsciiAlphanumeric(QChar c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z')
           || (c >= u'0' && c <= u'9');
}

QString collapseUnderscores(QString s)
{
    while(s.contains(u"__"_s))
        s.replace(u"__"_s, u"_"_s);
    return s;
}

// Resolves the $schema reference of a document to a local file: a plain
// path (relative to the document's directory or the current directory) or
// a URI whose transformed base name is looked up — exactly, then with
// collapsed underscores — with the usual schema suffixes, in the
// document's directory, the current directory and the -D list.
// No network: an unresolvable URI is an error.
bool resolveSchemaRef(const QString&     ref,
                      const QString&     docDir,
                      const QStringList& dirs,
                      QString*           out,
                      QString&           error)
{
    static const QStringList suffixes
            = {u""_s, u".json"_s, u".toml"_s, u".schema.json"_s,
               u".schema.toml"_s};
    QStringList   searchDirs;
    QStringList   tried;
    const bool    isUri = ref.contains(u"://"_s);
    const QString base  = isUri ? uriToFileName(ref) : QString();
    if(isUri
       && (base.isEmpty()
           || !isAsciiAlphanumeric(base.at(0))))  // must start [a-zA-Z0-9]
    {
        error = u"cannot resolve $schema '%1': the transformed name '%2' is "
                u"empty or does not start with [a-zA-Z0-9]"_s.arg(ref, base);
        return false;
    }
    const QFileInfo refInfo(ref);
    if(refInfo.isAbsolute() || refInfo.exists())
        searchDirs.append(QString());
    else
        searchDirs.append(docDir);
    searchDirs.append(u"."_s);
    searchDirs.append(dirs);
    for(const QString& dir: searchDirs)
    {
        QStringList names;
        if(isUri)
        {
            for(const QString& suffix: suffixes)
                names.append(base + suffix);
            // files written with doubled underscores (host_path style)
            const QString collapsed = collapseUnderscores(base);
            if(collapsed != base)
            {
                for(const QString& suffix: suffixes)
                    names.append(collapsed + suffix);
            }
        }
        else
        {
            names.append(ref);
        }
        const QDir directory(dir.isEmpty() ? QString() : dir);
        for(const QString& name: names)
        {
            QString candidate = directory.filePath(name);
            // isFile() follows symlinks (kept on purpose) and rejects
            // directories, FIFOs, sockets and devices
            if(QFileInfo(candidate).isFile())
            {
                *out = candidate;
                return true;
            }
            if(isUri)
                tried.append(candidate);
        }
    }
    // relaxed pass: compare with every underscore run collapsed, so a
    // file named json-schema.org__draft-07_schema… matches either spelling
    if(isUri)
    {
        const QString collapsed = collapseUnderscores(base);
        for(const QString& dir: searchDirs)
        {
            const QDir          directory(dir.isEmpty() ? QString() : dir);
            const QFileInfoList entries
                    = directory.entryInfoList(QDir::Files);
            for(const QFileInfo& entry: entries)
            {
                if(!entry.isFile())  // skip FIFOs, sockets and devices
                    continue;
                const QString stem = collapseUnderscores(entry.fileName());
                for(const QString& suffix: suffixes)
                {
                    if(stem == collapsed + suffix)
                    {
                        *out = entry.absoluteFilePath();
                        return true;
                    }
                }
            }
        }
    }
    error = u"cannot resolve $schema '%1' to a local file"
            u" (no network; tried %2 files)"_s.arg(ref)
                    .arg(tried.size());
    return false;
}

void lineColumn(QByteArrayView data, int offset, int* line, int* column)
{
    if(data.startsWith(QByteArrayView("\xEF\xBB\xBF", 3)))
        data = data.sliced(3);
    if(offset < 0 || qsizetype(offset) > data.size())
    {
        *line   = 0;
        *column = 0;
        return;
    }
    int l = 1;
    int c = 1;
    for(qsizetype i = 0; i < offset; ++i)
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

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"Osange"_s);
    QCoreApplication::setApplicationName(u"toml-validate"_s);
    QCoreApplication::setApplicationVersion(QString::fromUtf8(QHRSD_VERSION));

    QCommandLineParser cli;
    cli.setApplicationDescription(
            u"toml-validate - validate TOML documents against a JSON "
            u"Schema.\n"
            u"The schema is plain JSON (draft 7 core subset, plus\n"
            u"prefixItems/$defs) or the equivalent TOML encoding; TOML\n"
            u"date/time values are validated as strings, as taplo does.\n"
            u"With -S the given schema is used; otherwise each document's\n"
            u"$schema is resolved to a LOCAL file (URI -> file name, no "
            u"network).\n"
            u"Exit 0 when every input conforms, 1 when one violates the\n"
            u"schema."_s);
    cli.addHelpOption();
    cli.addVersionOption();

    const QCommandLineOption schemaOption(
            QStringList{u"S"_s, u"schema"_s},
            u"Schema file to validate against, JSON or TOML."_s, u"file"_s);
    const QCommandLineOption hideErrorsOption(
            QStringList{u"hide-errors"_s},
            u"Do not print the violations on standard error."_s);
    const QCommandLineOption showErrorsOption(
            QStringList{u"show-errors"_s},
            u"Print the violations (default)."_s);
    const QCommandLineOption schemaDirOption(
            QStringList{u"D"_s, u"schema-directory"_s},
            u"Additional directory searched when a document's $schema is "
            u"resolved to a local file (repeatable, no network)."_s,
            u"dir"_s);
    cli.addOption(schemaOption);
    cli.addOption(hideErrorsOption);
    cli.addOption(showErrorsOption);
    cli.addOption(schemaDirOption);
    cli.addPositionalArgument(
            u"file"_s,
            u"TOML files to validate; '-' or no argument reads standard "
            u"input; every file is validated against -S or its own $schema"_s,
            u"[file...]"_s);
    cli.process(app);

    if(cli.isSet(schemaOption) && cli.value(schemaOption) == u"-"_s)
    {
        std::fprintf(stderr,
                     "toml-validate: --schema requires a file name"
                     " (no schema on standard input)\n");
        return ExitUsage;
    }

    // Schema: -S wins; otherwise each document's $schema is resolved to a
    // local file (no network).
    QString                     error;
    osange::json::QJsonDocument schemaDoc;
    bool                        haveSchema = false;
    if(cli.isSet(schemaOption))
    {
        if(!loadSchemaFile(cli.value(schemaOption), &schemaDoc, error))
        {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return error.startsWith(u"toml-validate: cannot"_s) ? ExitIoError
                                                                : ExitUsage;
        }
        haveSchema = true;
    }
    QStringList schemaDirs = cli.values(schemaDirOption);
    QHash<QString, osange::json::QJsonDocument> schemaCache;

    const bool showErrors = !cli.isSet(hideErrorsOption);

    // Inputs ---------------------------------------------------------------
    QStringList inputs = cli.positionalArguments();
    if(inputs.isEmpty())
        inputs.append(u"-"_s);

    bool anyError = false;
    for(const QString& path: inputs)
    {
        QByteArray bytes;
        if(!readBytes(path, bytes, error))
        {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return ExitIoError;
        }

        QTomlParseError     parseError;
        const QTomlDocument doc = QTomlDocument::fromUtf8(bytes, &parseError);
        if(parseError.error != QTomlParseError::NoError)
        {
            int line   = 0;
            int column = 0;
            lineColumn(bytes, parseError.offset, &line, &column);
            std::fprintf(stderr, "%s:%d:%d: %s [toml-validate]\n",
                         qPrintable(path), line, column,
                         qPrintable(parseError.errorString()));
            return ExitSyntax;
        }

        if(!haveSchema)
        {
            const QTomlObject root = doc.object();
            const QTomlValue  ref  = root.value(u"$schema"_s);
            if(!ref.isString())
            {
                std::fprintf(stderr,
                             "toml-validate: %s: no schema available"
                             " (no -S and no $schema in the document)\n",
                             qPrintable(path));
                return ExitUsage;
            }
            const QString refText = ref.toString();
            if(schemaCache.contains(refText))
            {
                schemaDoc = schemaCache.value(refText);
            }
            else
            {
                const QString docDir = QFileInfo(path).absolutePath();
                QString       resolved;
                if(!resolveSchemaRef(refText, docDir, schemaDirs, &resolved,
                                     error))
                {
                    std::fprintf(stderr, "toml-validate: %s: %s\n",
                                 qPrintable(path), qPrintable(error));
                    return ExitUsage;
                }
                if(!loadSchemaFile(resolved, &schemaDoc, error))
                {
                    std::fprintf(stderr, "%s\n", qPrintable(error));
                    return ExitUsage;
                }
                schemaCache.insert(refText, schemaDoc);
            }
        }

        QList<TomlValidate::Error> violations;
        if(!TomlValidate::validate(doc, schemaDoc, &violations))
        {
            anyError = true;
            for(const TomlValidate::Error& v: violations)
            {
                if(v.schema)
                {
                    // schema error, not a document violation
                    std::fprintf(stderr, "toml-validate: schema: %s\n",
                                 qPrintable(v.message));
                    return ExitUsage;
                }
                if(showErrors)
                {
                    std::fprintf(stderr, "%s:/%s: %s [toml-validate]\n",
                                 qPrintable(path), qPrintable(v.path),
                                 qPrintable(v.message));
                }
            }
        }
    }

    return anyError ? ExitInvalid : ExitOk;
}
