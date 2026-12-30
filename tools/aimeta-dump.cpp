// SPDX-License-Identifier: GPL-3.0-or-later
// Prints what the plugin would show for each file. Development tool, not installed.
#include "GenerationInfo.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTextStream>

using namespace aimeta;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QStringList args = app.arguments().mid(1);
    const bool summary = args.removeAll(QStringLiteral("--summary")) > 0; // one line per file, without the texts
    if (args.isEmpty()) {
        out << "aimeta-dump [--summary] FILE|FOLDER...\n";
        return 1;
    }

    QStringList files;
    for (const QString &a : std::as_const(args)) {
        if (!QFileInfo(a).isDir()) {
            files += a;
            continue;
        }
        QDirIterator it(a,
                        {QStringLiteral("*.png"), QStringLiteral("*.jp*g"), QStringLiteral("*.webp"), QStringLiteral("*.avif"), QStringLiteral("*.jxl")},
                        QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
            files += it.next();
    }

    for (const QString &path : std::as_const(files)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            out << "cannot open " << path << "\n";
            continue;
        }
        const RawMetadata raw = readImageText(file);
        const GenerationInfo info = interpret(raw, QFileInfo(path).fileName());
        if (summary) {
            QStringList names;
            for (const Param &p : info.params)
                names += p.name + QLatin1Char('=') + p.value.left(24).simplified();
            out << info.tool << "\tmodel=" << info.model << "\tprompt=" << info.prompt.size()
                << "\tnegative=" << info.negativePrompt.size() << "\tloras=" << info.loras.size()
                << "\tpasses=" << info.otherPasses.size() << "\tnotes=" << info.notes.size() << "\traw=" << raw.entries.size()
                << "\t" << names.mid(0, 8).join(QLatin1Char(';')) << "\t" << path << "\n";
        } else {
            out << "== " << path << "\n" << info.toPlainText() << "\n\n";
        }
    }
    return 0;
}
