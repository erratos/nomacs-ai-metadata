// SPDX-License-Identifier: GPL-3.0-or-later
#include "Json.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>

namespace aimeta
{

QJsonValue parseJson(const QString &text)
{
    const QString in = text.trimmed();
    if (!in.startsWith(QLatin1Char('{')) && !in.startsWith(QLatin1Char('[')))
        return {};

    QString out;
    out.reserve(in.size() + 64);
    int depth = 0;
    qsizetype i = 0;
    while (i < in.size()) {
        const QChar c = in[i];
        if (c == QLatin1Char('"')) {
            const qsizetype start = i++;
            while (i < in.size() && in[i] != QLatin1Char('"'))
                i += in[i] == QLatin1Char('\\') ? 2 : 1;
            i++;
            out += QStringView(in).mid(start, i - start);
        } else if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('+')) {
            const qsizetype start = i;
            while (i < in.size()
                   && (in[i].isLetterOrNumber() || in[i] == QLatin1Char('-') || in[i] == QLatin1Char('+')
                       || in[i] == QLatin1Char('.')))
                i++;
            const QStringView token = QStringView(in).mid(start, i - start);
            bool isNumber = false;
            (void)token.toDouble(&isNumber);
            if (token.endsWith(QLatin1String("NaN")) || token.endsWith(QLatin1String("Infinity"))) {
                out += QLatin1String("null");
            } else if (isNumber && token.size() > 15 && !token.contains(QLatin1Char('.'))
                       && !token.contains(QLatin1Char('e'), Qt::CaseInsensitive)) {
                out += QLatin1Char('"');
                out += token;
                out += QLatin1Char('"');
            } else {
                out += token;
            }
        } else {
            out += c;
            i++;
            if (c == QLatin1Char('{') || c == QLatin1Char('['))
                depth++;
            else if ((c == QLatin1Char('}') || c == QLatin1Char(']')) && --depth == 0)
                break;
        }
    }

    const QJsonDocument doc = QJsonDocument::fromJson(out.toUtf8());
    if (doc.isObject())
        return doc.object();
    if (doc.isArray())
        return doc.array();
    return {};
}

QJsonObject parseJsonObject(const QString &text)
{
    return parseJson(text).toObject();
}

QString scalarText(const QJsonValue &value)
{
    if (value.isString())
        return value.toString().trimmed();
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isDouble()) {
        const double d = value.toDouble();
        if (qAbs(d) < 1e15 && d == static_cast<double>(static_cast<qint64>(d)))
            return QString::number(value.toInteger(static_cast<qint64>(d)));
        return QString::number(d, 'g', 6);
    }
    return {};
}

QString modelBaseName(const QString &path)
{
    static const QRegularExpression extension(QStringLiteral("\\.(safetensors|ckpt|gguf|pt|pth|bin|sft)$"),
                                              QRegularExpression::CaseInsensitiveOption);
    const qsizetype slash = qMax(path.lastIndexOf(QLatin1Char('/')), path.lastIndexOf(QLatin1Char('\\')));
    return path.mid(slash + 1).trimmed().remove(extension);
}

QString loc(const char *english, const char *french)
{
    static const bool isFrench = QLocale::system().language() == QLocale::French;
    return QString::fromUtf8(isFrench ? french : english);
}

}
