// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ImageText.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace aimeta
{

struct Lora {
    QString name;
    QString weight; ///< empty when unknown
};

struct Param {
    QString name;
    QString value;
};

/// Another sampling step of the same image (upscale, face fix…).
struct Pass {
    QString title;
    QString prompt; ///< only when it differs from the main prompt
    QList<Param> params;
};

struct GenerationInfo {
    QString tool;
    QString model;
    QString prompt;
    QString negativePrompt;
    QList<Lora> loras;
    QList<Param> params;
    QList<Pass> otherPasses;
    QStringList notes; ///< what could not be determined, and why

    /// True when there is something to show besides the notes.
    bool hasGeneration() const;

    void setParam(const QString &name, const QString &value); ///< ignores empty values, keeps the first one
    void addLora(const QString &name, const QString &weight); ///< completes an existing entry of the same name
    void fillFrom(const GenerationInfo &other); ///< takes only what is missing here
    QString param(const QString &name) const;
    QString toPlainText() const;
};

/// @param fileName used to pick the right branch of a ComfyUI workflow that saves several images
GenerationInfo interpret(const RawMetadata &raw, const QString &fileName);

// Exposed for the tests
GenerationInfo parseA1111(const QString &text);
GenerationInfo parseFlatJson(const QJsonObject &json);

}
