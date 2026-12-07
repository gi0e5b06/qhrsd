// SPDX-License-Identifier: CC0-1.0
// Author: gi0e5b06, lab.osange.com, 2026
// Repository: https://github.com/gi0e5b06/qhrsd/

#include "convertio.h"

#include <QtCore/qfile.h>
#include <QtCore/qsavefile.h>

#include <cstdio>

using namespace Qt::StringLiterals;

ConvertIo::ConvertIo(const QCommandLineParser& cli,
                     const QStringList&        positional) :
      m_cli(cli), m_positional(positional)
{
}

void ConvertIo::addOptions(QCommandLineParser* cli)
{
    // No short option: -i means --in-place in the whole tool suite (and
    // an in-place converter would overwrite its input with another format)
    static const QCommandLineOption input(
            {u"input"_s}, u"Read from <file> instead of standard input"_s,
            u"file"_s);
    static const QCommandLineOption output(
            {u"o"_s, u"output"_s},
            u"Write to <file> instead of standard output"_s, u"file"_s);
    cli->addOption(input);
    cli->addOption(output);
}

QString ConvertIo::inputPath() const
{
    if(m_cli.isSet(u"input"_s))
        return m_cli.value(u"input"_s);
    if(!m_positional.isEmpty())
        return m_positional.first();
    return u"-"_s;
}

bool ConvertIo::readInput(QByteArray* out, QString* error) const
{
    const QString path = inputPath();

    QFile file;
    if(path == u"-"_s)
    {
        if(!file.open(stdin, QIODevice::ReadOnly))
        {
            *error = u"cannot read standard input: %1"_s.arg(
                    file.errorString());
            return false;
        }
    }
    else
    {
        file.setFileName(path);
        if(!file.open(QIODevice::ReadOnly))
        {
            *error = u"cannot open %1: %2"_s.arg(path, file.errorString());
            return false;
        }
    }
    *out = file.readAll();
    return true;
}

bool ConvertIo::writeOutput(const QByteArray& data, QString* error) const
{
    if(!m_cli.isSet(u"output"_s))
    {
        std::fwrite(data.constData(), 1, data.size(), stdout);
        return true;
    }
    const QString path = m_cli.value(u"output"_s);
    // Atomic write (temporary file + rename), like the other tools.
    QSaveFile file(path);
    file.setDirectWriteFallback(true);
    if(!file.open(QIODevice::WriteOnly))
    {
        *error = u"cannot write %1: %2"_s.arg(path, file.errorString());
        return false;
    }
    file.write(data);
    if(!file.commit())
    {
        *error = u"cannot write %1: %2"_s.arg(path, file.errorString());
        return false;
    }
    return true;
}
