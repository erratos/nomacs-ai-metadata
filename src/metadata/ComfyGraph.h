// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "GenerationInfo.h"

#include <QHash>
#include <QJsonObject>
#include <QSet>

#include <optional>

namespace aimeta
{

/// Reads a ComfyUI "prompt": the graph of nodes that was executed. There is no "prompt" or "model" field in it;
/// they are found by walking back from the node that saved the image.
class ComfyGraph
{
public:
    explicit ComfyGraph(const QJsonObject &graph);

    static bool looksLikeGraph(const QJsonObject &json);
    GenerationInfo analyze(const QString &fileName);

private:
    struct Node {
        QString id;
        QString type;
        QString title;
        QJsonObject inputs;
    };
    struct Text {
        QString text;
        QStringList notes;
    };
    struct Trace { // what is met on the way from a sampler to its model and prompts
        QStringList models;
        QList<Lora> loras;
        QList<Param> params;
    };
    using Visited = QSet<QString>;

    const Node *linked(const QJsonValue &value) const;
    static int slotOf(const QJsonValue &value);
    static bool isSampler(const Node &node);

    std::optional<QJsonValue> selectedInput(const Node &node) const;
    QJsonValue scalar(const QJsonValue &value, const QStringList &wanted = {}, int depth = 0) const;
    QString number(const Node &node, const QStringList &keys) const;

    Text text(const QJsonValue &value, int depth = 0) const;
    Text conditioning(const QJsonValue &value, bool negative, Trace &trace, Visited visited) const;
    void traceModel(const QJsonValue &value, Trace &trace, Visited &visited) const;
    void collectLoras(const Node &node, QList<Lora> &loras, Visited &visited) const;

    QList<const Node *> upstream(const QJsonValue &start) const;
    QList<const Node *> upstream(const Node &start) const;
    const Node *findOutput(const QString &fileName, bool &matchedByName) const;
    const Node *mainSampler(const QList<const Node *> &samplers) const;
    GenerationInfo describe(const Node &sampler) const;

    QHash<QString, Node> mNodes;
    QStringList mOrder;
};

}
