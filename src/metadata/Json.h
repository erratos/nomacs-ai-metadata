// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace aimeta
{

/// Parses JSON written by Python tools: accepts NaN/Infinity (read as null) and text after the
/// closing brace, and keeps integers too large for QJsonValue (64-bit seeds) as strings.
QJsonValue parseJson(const QString &text);
QJsonObject parseJsonObject(const QString &text);

/// Text of a number or string without rounding noise (0.30000000000000004 becomes 0.3).
QString scalarText(const QJsonValue &value);

/// "Flux.2\\my_lora.safetensors" becomes "my_lora".
QString modelBaseName(const QString &path);

/// Picks the text for the system language: the interface is in English or French.
QString loc(const char *english, const char *french);

}
