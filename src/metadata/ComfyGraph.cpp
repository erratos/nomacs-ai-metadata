// SPDX-License-Identifier: GPL-3.0-or-later
#include "ComfyGraph.h"

#include "Json.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>

namespace aimeta
{

namespace
{

constexpr int maxDepth = 60; // graphs have no cycle, damaged files might

const QStringList loaderKeys = {QStringLiteral("unet_name"),
                                QStringLiteral("ckpt_name"),
                                QStringLiteral("gguf_name"),
                                QStringLiteral("base_ckpt_name"),
                                QStringLiteral("model_name"),
                                QStringLiteral("model_path"),
                                QStringLiteral("diffusion_model"),
                                QStringLiteral("model")};

bool containsAny(const QString &text, std::initializer_list<const char *> needles)
{
    return std::any_of(needles.begin(), needles.end(), [&text](const char *n) {
        return text.contains(QLatin1String(n), Qt::CaseInsensitive);
    });
}

QString modelLabel(const QString &value)
{
    // Civitai: urn:air:sdxl:checkpoint:civitai:443821@1177183
    if (value.startsWith(QLatin1String("urn:air:")))
        return value.section(QLatin1Char(':'), 4);
    return modelBaseName(value);
}

bool toBool(const QJsonValue &v, bool fallback)
{
    if (v.isBool())
        return v.toBool();
    if (v.isDouble())
        return v.toDouble() != 0;
    if (v.isString())
        return v.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    return fallback;
}

QString delimiterText(const QString &value)
{
    if (value == QLatin1String("comma"))
        return QStringLiteral(", ");
    if (value == QLatin1String("newline"))
        return QStringLiteral("\n");
    if (value == QLatin1String("space"))
        return QStringLiteral(" ");
    return QString(value).replace(QLatin1String("\\n"), QLatin1String("\n"));
}

}

ComfyGraph::ComfyGraph(const QJsonObject &graph)
{
    for (auto it = graph.begin(); it != graph.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const QString type = o.value(QLatin1String("class_type")).toString();
        if (type.isEmpty())
            continue;
        mNodes.insert(it.key(),
                      {it.key(),
                       type,
                       o.value(QLatin1String("_meta")).toObject().value(QLatin1String("title")).toString(),
                       o.value(QLatin1String("inputs")).toObject()});
        mOrder += it.key();
    }
}

bool ComfyGraph::looksLikeGraph(const QJsonObject &json)
{
    return std::any_of(json.begin(), json.end(), [](const QJsonValue &v) {
        return v.isObject() && v.toObject().contains(QLatin1String("class_type"));
    });
}

const ComfyGraph::Node *ComfyGraph::linked(const QJsonValue &value) const
{
    const QJsonArray a = value.toArray();
    if (a.size() != 2 || !a[1].isDouble())
        return nullptr;
    const auto it = mNodes.constFind(scalarText(a[0]));
    return it == mNodes.constEnd() ? nullptr : &it.value();
}

int ComfyGraph::slotOf(const QJsonValue &value)
{
    return value.toArray().at(1).toInt();
}

// Values --------------------------------------------------------------------------

/// For a node that forwards one of its inputs (switch, reroute): that input.
std::optional<QJsonValue> ComfyGraph::selectedInput(const Node &node) const
{
    const QJsonObject &in = node.inputs;

    // "Model Input Switch", "Latent Input Switch"…: model_a / model_b
    QString pair;
    for (const char *kind : {"model", "conditioning", "latent", "image", "text", "clip", "vae", "number"}) {
        if (in.contains(QLatin1String("boolean")) && in.contains(QLatin1String(kind) + QLatin1String("_a")))
            pair = QLatin1String(kind);
    }
    if (in.contains(QLatin1String("on_true")) || in.contains(QLatin1String("on_false")) || !pair.isEmpty()) {
        QJsonValue condition;
        for (const char *key : {"switch", "boolean", "condition"}) {
            if (condition.isUndefined() || condition.isNull())
                condition = in.value(QLatin1String(key));
        }
        const bool on = toBool(scalar(condition), true);
        if (!pair.isEmpty())
            return in.value(pair + (on ? QLatin1String("_a") : QLatin1String("_b")));
        return in.value(on ? QLatin1String("on_true") : QLatin1String("on_false"));
    }

    if (node.type.startsWith(QLatin1String("Any Switch"))) { // the first one connected (keys are sorted)
        for (auto it = in.begin(); it != in.end(); ++it) {
            if (it.key().startsWith(QLatin1String("any_")) && linked(it.value()))
                return it.value();
        }
        return std::nullopt;
    }

    for (const char *key : {"select", "index", "Input", "switch"}) {
        if (!in.contains(QLatin1String(key)))
            continue;
        const QString n = scalarText(scalar(in.value(QLatin1String(key)), {QLatin1String(key)}));
        for (const char *prefix : {"input", "value", "text", "model", "image", "conditioning"}) {
            const QJsonValue v = in.value(QLatin1String(prefix) + n);
            if (!n.isEmpty() && linked(v))
                return v;
        }
    }

    if (containsAny(node.type, {"Reroute", "cleanGpuUsed", "clearCache", "convertAnything", "Any to String", "to String [RvTools]"})) {
        for (const QJsonValue &v : in) {
            if (linked(v))
                return v;
        }
    }
    return std::nullopt;
}

/// The literal value at the end of a link, or null if it was computed at run time.
/// @param wanted names to prefer on nodes that provide several values
QJsonValue ComfyGraph::scalar(const QJsonValue &value, const QStringList &wanted, int depth) const
{
    if (!value.isArray())
        return value.isObject() ? QJsonValue() : value;
    const Node *node = linked(value);
    if (!node || depth > maxDepth)
        return {};
    if (const auto next = selectedInput(*node))
        return scalar(*next, wanted, depth + 1);
    if (containsAny(node->type, {"Math", "Expression"}))
        return {};

    static const QStringList generic = {QStringLiteral("value"),
                                        QStringLiteral("seed"),
                                        QStringLiteral("noise_seed"),
                                        QStringLiteral("int"),
                                        QStringLiteral("int_"),
                                        QStringLiteral("float"),
                                        QStringLiteral("number"),
                                        QStringLiteral("choice"),
                                        QStringLiteral("string"),
                                        QStringLiteral("text")};
    // CustomCombo gives the text on output 0 and the position on output 1
    if (node->type == QLatin1String("CustomCombo") && slotOf(value) == 1)
        return node->inputs.value(QLatin1String("index"));
    for (const QString &key : wanted + generic) {
        if (node->inputs.contains(key))
            return scalar(node->inputs.value(key), wanted, depth + 1);
    }
    return {};
}

QString ComfyGraph::number(const Node &node, const QStringList &keys) const
{
    for (const QString &key : keys) {
        if (!node.inputs.contains(key))
            continue;
        const QString text = scalarText(scalar(node.inputs.value(key), keys));
        bool ok = false;
        text.toDouble(&ok);
        if (ok)
            return text;
        if (linked(node.inputs.value(key)))
            return loc("(computed)", "(calculé)");
    }
    return {};
}

// Text ----------------------------------------------------------------------------

ComfyGraph::Text ComfyGraph::text(const QJsonValue &value, int depth) const
{
    if (!value.isArray())
        return {scalarText(value), {}};
    const Node *node = linked(value);
    if (!node || depth > maxDepth)
        return {};
    if (const auto next = selectedInput(*node))
        return text(*next, depth + 1);

    const QJsonObject &in = node->inputs;
    const auto input = [&](const char *key) {
        return text(in.value(QLatin1String(key)), depth + 1);
    };
    const QString label = node->title.isEmpty() ? node->type : node->title;

    // Text processing: apply the ones whose effect is known
    if (node->type == QLatin1String("StringReplace")) {
        Text t = input("string");
        const Text find = input("find");
        const Text replace = input("replace");
        if (!find.text.isEmpty())
            t.text.replace(find.text, replace.text);
        t.notes += replace.notes;
        return t;
    }
    if (node->type == QLatin1String("RegexReplace") || node->type == QLatin1String("RegexExtract")) {
        Text t = input("string");
        if (!t.notes.isEmpty()) // the real text is unknown, a pattern would not match
            return t;
        QRegularExpression::PatternOptions options;
        options.setFlag(QRegularExpression::CaseInsensitiveOption,
                        toBool(scalar(in.value(QLatin1String("case_insensitive"))), true));
        options.setFlag(QRegularExpression::MultilineOption, toBool(scalar(in.value(QLatin1String("multiline"))), false));
        options.setFlag(QRegularExpression::DotMatchesEverythingOption,
                        toBool(scalar(in.value(QLatin1String("dotall"))), false));
        const QRegularExpression pattern(input("regex_pattern").text, options);
        if (!pattern.isValid())
            return t;
        if (node->type == QLatin1String("RegexReplace")) {
            t.text.replace(pattern, input("replace").text);
            return t;
        }
        const QString mode = input("mode").text;
        const int group = mode.endsWith(QLatin1String("Group")) || mode.endsWith(QLatin1String("Groups"))
            ? in.value(QLatin1String("group_index")).toInt(1)
            : 0;
        QStringList found;
        auto it = pattern.globalMatch(t.text);
        while (it.hasNext()) {
            const auto m = it.next();
            if (group <= m.lastCapturedIndex())
                found += m.captured(group);
            if (mode.startsWith(QLatin1String("First")))
                break;
        }
        t.text = found.join(QLatin1Char('\n'));
        return t;
    }
    if (node->type == QLatin1String("JsonExtractString")) {
        Text t = input("json_string");
        if (t.notes.isEmpty()) {
            const qsizetype brace = t.text.indexOf(QLatin1Char('{'));
            t.text = scalarText(parseJsonObject(t.text.mid(qMax<qsizetype>(brace, 0))).value(input("key").text));
        }
        return t;
    }

    // Text written while the workflow ran: only the instruction is known
    if (in.contains(QLatin1String("max_length")) || in.contains(QLatin1String("max_tokens"))
        || in.contains(QLatin1String("max_new_tokens"))
        || containsAny(node->type, {"TextGenerate", "Ollama", "QwenVL", "Florence", "JoyCaption"})) {
        Text t;
        for (const char *key : {"prompt", "text", "user_prompt", "custom_prompt", "string"}) {
            if (t.text.isEmpty() && in.contains(QLatin1String(key)))
                t = input(key);
        }
        t.notes += loc("The prompt was written at run time by the node “%1” and is not stored in the image. "
                       "The text shown is the instruction this node received.",
                       "Le prompt a été écrit à l'exécution par le nœud « %1 » et n'est pas enregistré dans l'image. "
                       "Le texte affiché est la consigne reçue par ce nœud.")
                       .arg(label);
        return t;
    }

    // Lists: one image per line, nothing tells which
    for (const char *key : {"multiline_text", "prompt"}) {
        if (!in.contains(QLatin1String("max_rows")) || !in.contains(QLatin1String(key)))
            continue;
        Text t = input(key);
        const int lines = t.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts).size();
        if (lines > 1)
            t.notes += loc("The node “%1” holds a list of %2 prompts, one per image; the file does not tell which one "
                           "was used for this image.",
                           "Le nœud « %1 » contient une liste de %2 prompts, un par image ; le fichier ne dit pas lequel "
                           "a servi pour celle-ci.")
                           .arg(label)
                           .arg(lines);
        return t;
    }

    // Concatenation: string_a + string_b, text1 + text2…
    static const QRegularExpression part(QStringLiteral("^(?:string|text)_?(?:[a-h]|\\d{1,2})$"));
    QStringList partKeys;
    for (auto it = in.begin(); it != in.end(); ++it) {
        if (part.match(it.key()).hasMatch())
            partKeys += it.key();
    }
    for (const char *key : {"front_text", "mid_text", "end_text"}) {
        if (in.contains(QLatin1String(key)))
            partKeys += QLatin1String(key);
    }
    if (partKeys.size() > 1) {
        Text t;
        QStringList parts;
        for (const QString &key : std::as_const(partKeys)) {
            const Text p = text(in.value(key), depth + 1);
            if (!p.text.isEmpty())
                parts += p.text;
            t.notes += p.notes;
        }
        QString delimiter;
        for (const char *key : {"delimiter", "separator"}) {
            if (in.contains(QLatin1String(key)))
                delimiter = delimiterText(scalar(in.value(QLatin1String(key))).toString());
        }
        t.text = parts.join(delimiter);
        return t;
    }

    if (in.contains(QLatin1String("file_path"))) {
        return {{},
                {loc("The prompt was read from the file “%1” by the node “%2”.",
                     "Le prompt a été lu dans le fichier « %1 » par le nœud « %2 ».")
                     .arg(input("file_path").text.section(QRegularExpression(QStringLiteral("[/\\\\]")), -1), label)}};
    }

    for (const char *key : {"populated_text", "value", "text", "string", "prompt", "positive", "text_positive", "base_prompt", "manual_prompt", "source", "any_input", "choice"}) {
        if (!in.contains(QLatin1String(key)))
            continue;
        const Text t = input(key);
        if (!t.text.isEmpty() || !t.notes.isEmpty())
            return t;
    }
    if (in.isEmpty() || containsAny(node->type, {"Primitive", "Text", "String"}))
        return {}; // a text left empty
    return {{},
            {loc("The prompt was computed at run time by the node “%1”.",
                 "Le prompt a été calculé à l'exécution par le nœud « %1 ».")
                 .arg(label)}};
}

ComfyGraph::Text
ComfyGraph::conditioning(const QJsonValue &value, bool negative, Trace &trace, Visited visited) const
{
    const Node *node = linked(value);
    if (!node || visited.contains(node->id) || visited.size() > maxDepth)
        return {};
    visited.insert(node->id);
    if (const auto next = selectedInput(*node))
        return conditioning(*next, negative, trace, visited);
    if (node->type == QLatin1String("ConditioningZeroOut"))
        return {}; // an empty prompt, whatever text is behind

    const QJsonObject &in = node->inputs;
    const int slot = slotOf(value);
    if (!negative && in.contains(QLatin1String("guidance")))
        trace.params.append({QStringLiteral("Guidance"), number(*node, {QStringLiteral("guidance")})});

    // Nodes that transform both prompts (ControlNet, InstantID, inpainting…): output 0 or 1
    if (linked(in.value(QLatin1String("positive"))) || linked(in.value(QLatin1String("negative")))) {
        const bool useNegative = slot == 1 || (slot != 0 && negative);
        return conditioning(in.value(useNegative ? QLatin1String("negative") : QLatin1String("positive")),
                            negative,
                            trace,
                            visited);
    }

    QStringList keys;
    if (in.contains(QLatin1String("negative_prompt")) && slot == 1)
        keys = {QStringLiteral("negative_prompt")};
    else if (in.contains(QLatin1String("text_negative")) && slot == 1)
        keys = {QStringLiteral("text_negative")};
    else if (in.contains(QLatin1String("front_text")))
        keys = {}; // read as a concatenation below
    else
        keys = {QStringLiteral("text"),
                QStringLiteral("prompt"),
                QStringLiteral("text_g"),
                QStringLiteral("text_l"),
                QStringLiteral("clip_l"),
                QStringLiteral("t5xxl"),
                QStringLiteral("llama"),
                QStringLiteral("positive_prompt"),
                QStringLiteral("text_positive"),
                QStringLiteral("caption")};

    Text result;
    QStringList parts;
    const auto append = [&](const Text &t) {
        if (!t.text.isEmpty() && !parts.contains(t.text))
            parts += t.text;
        for (const QString &note : t.notes) {
            if (!result.notes.contains(note))
                result.notes += note;
        }
    };

    if (in.contains(QLatin1String("front_text")))
        append(text(value));
    for (const QString &key : std::as_const(keys)) {
        if (in.contains(key))
            append(text(in.value(key)));
    }
    if (parts.isEmpty() && result.notes.isEmpty()) {
        for (auto it = in.begin(); it != in.end(); ++it) {
            if (it.key().startsWith(QLatin1String("cond"), Qt::CaseInsensitive))
                append(conditioning(it.value(), negative, trace, visited));
        }
    }
    result.text = parts.join(QStringLiteral("\n\n"));
    return result;
}

// Model and LoRAs -------------------------------------------------------------------

void ComfyGraph::collectLoras(const Node &node, QList<Lora> &loras, Visited &visited) const
{
    const QJsonObject &in = node.inputs;
    const auto append = [&loras](const QString &path, const QJsonValue &weight) {
        const QString name = modelLabel(path);
        if (!name.isEmpty() && name.compare(QLatin1String("none"), Qt::CaseInsensitive) != 0)
            loras.append({name, scalarText(weight)});
    };
    const auto appendRow = [&append](const QJsonObject &row) {
        for (const char *key : {"on", "enabled", "active"}) {
            if (!toBool(row.value(QLatin1String(key)), true))
                return;
        }
        QString name;
        for (const char *key : {"lora", "name", "lora_name"}) {
            if (name.isEmpty())
                name = row.value(QLatin1String(key)).toString();
        }
        append(name, row.contains(QLatin1String("strength")) ? row.value(QLatin1String("strength")) : row.value(QLatin1String("weight")));
    };

    static const QRegularExpression loraKey(QStringLiteral("^lora(?:_name)?_?(\\d*)(?:_name)?$"));
    const int count = in.contains(QLatin1String("num_loras")) ? scalar(in.value(QLatin1String("num_loras"))).toInt(99)
                                                              : in.value(QLatin1String("lora_count")).toInt(99);
    for (auto it = in.begin(); it != in.end(); ++it) {
        const QString &key = it.key();
        const QJsonValue v = it.value();
        if (v.isObject() && v.toObject().contains(QLatin1String("lora"))) {
            appendRow(v.toObject()); // Power Lora Loader (rgthree)
        } else if (key == QLatin1String("loras") || key == QLatin1String("selection_data")) {
            QJsonValue rows = v.isString() ? parseJson(v.toString()) : v;
            if (rows.isObject())
                rows = rows.toObject().value(QLatin1String("__value__"));
            const QJsonArray list = rows.toArray();
            for (const QJsonValue &row : list)
                appendRow(row.toObject());
        } else if (key.endsWith(QLatin1String("lora_stack")) && linked(v)) {
            const Node *stack = linked(v);
            if (!visited.contains(stack->id)) {
                visited.insert(stack->id);
                collectLoras(*stack, loras, visited);
            }
        } else if (const auto m = loraKey.match(key); m.hasMatch()) {
            const QString n = m.captured(1);
            const QString name = scalar(v).toString();
            if (name.isEmpty() || n.toInt() > count
                || in.value(QStringLiteral("switch_") + n).toString() == QLatin1String("Off"))
                continue;
            QJsonValue weight;
            const QStringList weightKeys = n.isEmpty()
                ? QStringList{QStringLiteral("strength_model"), QStringLiteral("strength"), QStringLiteral("weight")}
                : QStringList{QStringLiteral("strength_") + n,
                              QStringLiteral("model_weight_") + n,
                              QStringLiteral("lora_%1_model_strength").arg(n),
                              QStringLiteral("lora_%1_strength").arg(n),
                              QStringLiteral("lora_wt_") + n,
                              QStringLiteral("strength_model_") + n,
                              QStringLiteral("strength_model")};
            for (const QString &w : weightKeys) {
                if (in.contains(w)) {
                    weight = scalar(in.value(w), {w});
                    break;
                }
            }
            append(name, weight);
        }
    }
}

void ComfyGraph::traceModel(const QJsonValue &value, Trace &trace, Visited &visited) const
{
    const Node *node = linked(value);
    if (!node || visited.contains(node->id))
        return;
    visited.insert(node->id);
    if (const auto next = selectedInput(*node)) {
        traceModel(*next, trace, visited);
        return;
    }

    collectLoras(*node, trace.loras, visited);
    const QJsonObject &in = node->inputs;
    if (node->type.startsWith(QLatin1String("ModelSampling")) && in.contains(QLatin1String("shift")))
        trace.params.append({QStringLiteral("Shift"), number(*node, {QStringLiteral("shift")})});
    if (in.contains(QLatin1String("shift_video")))
        trace.params.append({QStringLiteral("Shift"), number(*node, {QStringLiteral("shift_video")})});

    bool followed = false;
    for (const char *key : {"model", "model1", "model2", "unet", "pipe", "basic_pipe", "base_ctx", "context"}) {
        const QJsonValue next = in.value(QLatin1String(key));
        if (linked(next)) {
            followed = true;
            // a loader may take its file name from another node through "model"
            traceModel(next, trace, visited);
        }
    }
    if (followed)
        return;
    for (const QString &key : loaderKeys) {
        const QString name = scalar(in.value(key), {key}).toString();
        if (!name.isEmpty()) {
            if (!trace.models.contains(modelLabel(name)))
                trace.models += modelLabel(name);
            return;
        }
    }
}

// Structure -------------------------------------------------------------------------

/// Every node that contributed to a value, nearest first.
QList<const ComfyGraph::Node *> ComfyGraph::upstream(const QJsonValue &start) const
{
    QList<const Node *> queue;
    Visited seen;
    const auto push = [&](const QJsonValue &v) {
        const Node *n = linked(v);
        if (n && !seen.contains(n->id)) {
            seen.insert(n->id);
            queue += n;
        }
    };
    push(start);
    for (qsizetype i = 0; i < queue.size(); i++) {
        if (const auto next = selectedInput(*queue[i])) {
            push(*next);
            continue;
        }
        for (const QJsonValue &v : queue[i]->inputs)
            push(v);
    }
    return queue;
}

QList<const ComfyGraph::Node *> ComfyGraph::upstream(const Node &start) const
{
    for (const char *key : {"images", "image", "video"}) {
        const QJsonValue v = start.inputs.value(QLatin1String(key));
        if (linked(v))
            return upstream(v);
    }
    QList<const Node *> all;
    for (const QJsonValue &v : start.inputs) {
        for (const Node *n : upstream(v)) {
            if (!all.contains(n))
                all += n;
        }
    }
    return all;
}

bool ComfyGraph::isSampler(const Node &node)
{
    const QJsonObject &in = node.inputs;
    const auto has = [&in](const char *key) {
        return in.contains(QLatin1String(key));
    };
    const bool samples = has("steps") || has("num_steps") || has("seed") || has("noise_seed") || has("sigmas");
    if (!samples)
        return false;
    return has("guider") || (has("positive") && (has("model") || has("latent_image") || has("pipe")))
        || (has("prompt") && has("num_steps"));
}

const ComfyGraph::Node *ComfyGraph::findOutput(const QString &fileName, bool &matchedByName) const
{
    const QString base = QFileInfo(fileName).completeBaseName();
    const Node *best = nullptr;
    qsizetype bestLength = 0;
    const Node *firstSave = nullptr;
    const Node *firstPreview = nullptr;

    for (const QString &id : mOrder) {
        const Node &node = *mNodes.constFind(id); // operator[] const would return a copy
        const bool hasImage = linked(node.inputs.value(QLatin1String("images")))
            || linked(node.inputs.value(QLatin1String("image"))) || linked(node.inputs.value(QLatin1String("video")));
        if (!hasImage)
            continue;
        QString prefix;
        bool saves = node.type.startsWith(QLatin1String("Save"));
        for (const char *key : {"filename_prefix", "save_prefix", "filename"}) {
            if (prefix.isEmpty() && node.inputs.contains(QLatin1String(key))) {
                prefix = text(node.inputs.value(QLatin1String(key))).text;
                saves = true;
            }
        }
        if (saves) {
            if (!firstSave)
                firstSave = &node;
            // ComfyUI accepts folders and %date% style variables in the prefix
            prefix = prefix.section(QRegularExpression(QStringLiteral("[/\\\\]")), -1).section(QLatin1Char('%'), 0, 0);
            if (prefix.size() > bestLength && base.startsWith(prefix)) {
                best = &node;
                bestLength = prefix.size();
            }
        } else if (!firstPreview && node.type.startsWith(QLatin1String("Preview"))) {
            firstPreview = &node;
        }
    }
    matchedByName = best != nullptr;
    return best ? best : firstSave ? firstSave : firstPreview;
}

/// Among the samplers of an image (nearest first), the one that created the picture, as opposed to
/// the ones that refined it.
const ComfyGraph::Node *ComfyGraph::mainSampler(const QList<const Node *> &samplers) const
{
    const Node *current = nullptr;
    for (const Node *s : samplers) {
        if (!containsAny(s->type, {"Detailer", "UltimateSDUpscale"})) {
            current = s;
            break;
        }
    }
    if (!current)
        return samplers.first();

    Visited seen;
    while (!seen.contains(current->id)) {
        seen.insert(current->id);
        const QString denoise = number(*current, {QStringLiteral("denoise")});
        const QString start = number(*current, {QStringLiteral("start_at_step")});
        bool isDenoise = false;
        const bool refines = (denoise.toDouble(&isDenoise) < 1 && isDenoise) || start.toDouble() > 0;
        if (!refines)
            break;
        const Node *earlier = nullptr;
        for (const Node *n : upstream(current->inputs.value(QLatin1String("latent_image")))) {
            if (samplers.contains(n) && !containsAny(n->type, {"Detailer", "UltimateSDUpscale"})) {
                earlier = n;
                break;
            }
        }
        if (!earlier)
            break;
        current = earlier;
    }
    return current;
}

GenerationInfo ComfyGraph::describe(const Node &sampler) const
{
    GenerationInfo info;
    const QJsonObject &in = sampler.inputs;
    const Node *guider = linked(in.value(QLatin1String("guider")));
    const Node &guide = guider ? *guider : sampler;
    const auto str = [](const char *s) {
        return QString::fromLatin1(s);
    };

    // Steps and schedule may be on the sampler or behind "sigmas"
    QString steps = number(sampler, {str("steps"), str("num_steps"), str("steps_total")});
    QString scheduler = scalar(in.value(QLatin1String("scheduler")), {str("scheduler")}).toString();
    QString denoise = number(sampler, {str("denoise")});
    for (const Node *n : upstream(in.value(QLatin1String("sigmas")))) {
        if (steps.isEmpty() && n->inputs.contains(QLatin1String("steps"))) {
            steps = number(*n, {str("steps")});
            denoise = number(*n, {str("denoise")});
            scheduler = scalar(n->inputs.value(QLatin1String("scheduler")), {str("scheduler")}).toString();
            if (scheduler.isEmpty())
                scheduler = n->type;
        } else if (steps.isEmpty() && n->inputs.value(QLatin1String("sigmas")).isString()) {
            const QString list = n->inputs.value(QLatin1String("sigmas")).toString();
            steps = QString::number(list.split(QLatin1Char(','), Qt::SkipEmptyParts).size() - 1);
            scheduler = n->type;
        }
        if (isSampler(*n))
            break;
    }

    QString samplerName = scalar(in.value(QLatin1String("sampler_name")), {str("sampler_name")}).toString();
    if (samplerName.isEmpty())
        samplerName = scalar(in.value(QLatin1String("sampler")), {str("sampler_name")}).toString();
    if (const Node *n = linked(in.value(QLatin1String("sampler"))); n && samplerName.isEmpty())
        samplerName = n->type;

    QString seed = number(sampler, {str("seed"), str("noise_seed")});
    if (const Node *noise = linked(in.value(QLatin1String("noise"))); noise && seed.isEmpty())
        seed = number(*noise, {str("noise_seed"), str("seed")});

    // Prompts
    Trace trace;
    Text positive;
    Text negative;
    if (in.contains(QLatin1String("prompt")) && !in.contains(QLatin1String("positive")) && !guider) {
        positive = text(in.value(QLatin1String("prompt")));
    } else {
        for (const char *key : {"positive", "conditioning", "cond1"}) {
            if (positive.text.isEmpty() && positive.notes.isEmpty())
                positive = conditioning(guide.inputs.value(QLatin1String(key)), false, trace, {});
        }
        Trace ignored;
        negative = conditioning(guide.inputs.value(QLatin1String("negative")), true, ignored, {});
    }
    info.prompt = positive.text;
    info.negativePrompt = negative.text;
    info.notes = positive.notes;

    // Model
    Visited visited;
    for (const char *key : {"model", "pipe", "basic_pipe"})
        traceModel(guide.inputs.value(QLatin1String(key)), trace, visited);
    if (trace.models.isEmpty()) {
        for (const Node *n : upstream(sampler)) {
            for (const char *key : {"unet_name", "ckpt_name"}) {
                const QString name = scalar(n->inputs.value(QLatin1String(key)), {QLatin1String(key)}).toString();
                if (trace.models.isEmpty() && !name.isEmpty())
                    trace.models += modelLabel(name);
            }
        }
    }
    info.model = trace.models.join(QStringLiteral(" + "));
    // the walk goes from the sampler to the loader: show the LoRAs in the order they were applied
    for (auto it = trace.loras.crbegin(); it != trace.loras.crend(); ++it)
        info.loras.append(*it);

    info.setParam(str("Steps"), steps);
    info.setParam(str("Sampler"), samplerName);
    info.setParam(str("Scheduler"), scheduler);
    info.setParam(str("CFG scale"), number(guide, {str("cfg")}));
    if (guide.type == QLatin1String("BasicGuider"))
        info.setParam(str("CFG scale"), loc("none", "sans")); // this node has no such setting
    info.setParam(str("Seed"), seed);
    info.setParam(str("Denoising strength"), denoise);
    for (const Param &p : std::as_const(trace.params))
        info.setParam(p.name, p.value);

    for (const Node *n : upstream(in.value(QLatin1String("latent_image")))) {
        if (n->inputs.contains(QLatin1String("width")) && n->type.contains(QLatin1String("Latent"))) {
            const QString w = number(*n, {str("width")});
            const QString h = number(*n, {str("height")});
            bool okW = false;
            bool okH = false;
            w.toInt(&okW);
            h.toInt(&okH);
            if (okW && okH)
                info.setParam(str("Size"), w + QLatin1Char('x') + h);
            break;
        }
    }
    return info;
}

GenerationInfo ComfyGraph::analyze(const QString &fileName)
{
    GenerationInfo info;
    info.tool = QStringLiteral("ComfyUI");

    bool matchedByName = false;
    const Node *output = findOutput(fileName, matchedByName);
    QList<const Node *> nodes;
    if (output)
        nodes = upstream(*output);

    const auto samplersOf = [](const QList<const Node *> &list) {
        QList<const Node *> out;
        std::copy_if(list.begin(), list.end(), std::back_inserter(out), [](const Node *n) {
            return isSampler(*n);
        });
        return out;
    };
    QList<const Node *> samplers = samplersOf(nodes);
    if (samplers.isEmpty() && !matchedByName) { // unknown output node: consider the whole graph
        nodes.clear();
        for (const QString &id : std::as_const(mOrder))
            nodes += &*mNodes.constFind(id);
        samplers = samplersOf(nodes);
    }
    if (samplers.isEmpty()) {
        info.notes += loc("No generation step leads to this image in the workflow (upscaling, cropping, compositing…).",
                          "Aucune étape de génération ne mène à cette image dans le workflow (agrandissement, recadrage, "
                          "montage…).");
        return info;
    }

    const Node *main = mainSampler(samplers);
    info = describe(*main);
    info.tool = QStringLiteral("ComfyUI");

    QStringList encoders;
    for (const Node *n : std::as_const(nodes)) {
        info.setParam(QStringLiteral("VAE"),
                      modelLabel(scalar(n->inputs.value(QLatin1String("vae_name"))).toString()));
        for (const char *key : {"clip_name", "clip_name1", "clip_name2", "clip_name3"}) {
            const QString name = modelLabel(scalar(n->inputs.value(QLatin1String(key))).toString());
            if (!name.isEmpty() && !encoders.contains(name))
                encoders += name;
        }
    }
    info.setParam(loc("Text encoder", "Encodeur de texte"), encoders.join(QStringLiteral(", ")));

    for (const Node *s : std::as_const(samplers)) {
        if (s == main)
            continue;
        const GenerationInfo other = describe(*s);
        Pass pass;
        pass.title = s->title.isEmpty() ? s->type : s->title;
        if (other.prompt != info.prompt)
            pass.prompt = other.prompt;
        if (other.model != info.model && !other.model.isEmpty())
            pass.params.append({loc("Model", "Modèle"), other.model});
        pass.params += other.params;
        info.otherPasses += pass;
    }
    return info;
}

}
