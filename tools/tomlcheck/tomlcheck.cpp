// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "tomlcheck.h"

#include "qtomldocument.h"
#include "qtomlparseerror.h"

#include <QtCore/qfile.h>

using namespace osange::toml;

using namespace Qt::StringLiterals;

namespace
{

// Reads an input as raw bytes; on failure fills error and returns false.
// The strict UTF-8 decoding is done by QTomlDocument::fromUtf8.
bool readInput(const QString& path, QByteArray& bytes, QString& error)
{
    QFile file(path);
    if(path == u"-"_s)
    {
        if(!file.open(stdin, QIODevice::ReadOnly))
        {
            error = u"toml-check: cannot read stdin: %1"_s.arg(
                    file.errorString());
            return false;
        }
    }
    else if(!file.open(QIODevice::ReadOnly))
    {
        error = u"toml-check: cannot open %1: %2"_s.arg(path,
                                                        file.errorString());
        return false;
    }
    bytes = file.readAll();
    return true;
}

// 1-based line and column of a parse offset
void lineColumn(const QString& text, int offset, int* line, int* column)
{
    if(offset < 0)
        return;
    int l = 1;
    int c = 1;
    for(int i = 0; i < offset && i < text.size(); ++i)
    {
        if(text[i] == u'\n')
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

TomlCheck::Status TomlCheck::check(const QStringList& paths, Report* first)
{
    if(first)
        *first = Report();
    QStringList inputs = paths;
    if(inputs.isEmpty())
        inputs.append(u"-"_s);

    for(const QString& path: inputs)
    {
        QByteArray bytes;
        QString    error;
        if(!readInput(path, bytes, error))
        {
            if(first)
            {
                first->file    = path == u"-"_s ? u"<stdin>"_s : path;
                first->message = error;
            }
            return Status::IoError;
        }

        QTomlParseError parseError;
        QString         text;
        QTomlDocument::fromUtf8(bytes, &parseError, &text);
        if(parseError.error != QTomlParseError::NoError)
        {
            if(first)
            {
                first->file = path == u"-"_s ? u"<stdin>"_s : path;
                lineColumn(text, parseError.offset, &first->line,
                           &first->column);
                // The parser stops at the first error: that is the one shown
                first->message = parseError.errorString();
            }
            return Status::Invalid;
        }
    }
    return Status::Valid;
}
