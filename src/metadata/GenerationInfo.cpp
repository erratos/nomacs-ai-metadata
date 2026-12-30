// SPDX-License-Identifier: GPL-3.0-or-later
#include "GenerationInfo.h"

#include "ComfyGraph.h"
#include "Json.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace aimeta
{

// GenerationInfo ------------------------------------------------------------------

bool GenerationInfo::hasGeneration() const
{
    return !model.isEmpty() || !prompt.isEmpty() || !negativePrompt.isEmpty() || !loras.isEmpty() || !params.isEmpty();
}

QString GenerationInfo::param(const QString &name) const
{
    for (const Param &p : params) {
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return p.value;
    }
    return {};
}

void GenerationInfo::setParam(const QString &name, const QString &value)
{
    if (!value.trimmed().isEmpty() && param(name).isEmpty())
        params.append({name, value.trimmed()});
}

void GenerationInfo::addLora(const QString &path, const QString &weight)
{
    const QString name = modelBaseName(path);
    if (name.isEmpty() || name.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0)
        return;
    for (Lora &l : loras) {
        if (l.name.compare(name, Qt::CaseInsensitive) == 0) {
            if (l.weight.isEmpty())
                l.weight = weight;
            return;
        }
    }
    loras.append({name, weight});
}

void GenerationInfo::fillFrom(const GenerationInfo &other)
{
    if (tool.isEmpty())
        tool = other.tool;
    if (model.isEmpty())
        model = other.model;
    if (prompt.trimmed().isEmpty()) {
        prompt = other.prompt;
        notes += other.notes; // they explain how the prompt was found
    }
    if (negativePrompt.trimmed().isEmpty())
        negativePrompt = other.negativePrompt;
    if (loras.isEmpty())
        loras = other.loras;
    for (const Param &p : other.params)
        setParam(p.name, p.value);
    if (otherPasses.isEmpty())
        otherPasses = other.otherPasses;
}

QString GenerationInfo::toPlainText() const
{
    QStringList out;
    const auto line = [&out](const QString &name, const QString &value) {
        if (!value.isEmpty())
            out += name + QStringLiteral(": ") + value;
    };
    line(loc("Source", "Origine"), tool);
    line(loc("Model", "Modèle"), model);
    for (const Lora &l : loras)
        line(QStringLiteral("LoRA"), l.weight.isEmpty() ? l.name : l.name + QStringLiteral(" (") + l.weight + QLatin1Char(')'));
    line(QStringLiteral("Prompt"), prompt);
    line(loc("Negative prompt", "Prompt négatif"), negativePrompt);
    for (const Param &p : params)
        line(p.name, p.value);
    for (const Pass &pass : otherPasses) {
        out += QStringLiteral("— ") + pass.title;
        line(QStringLiteral("Prompt"), pass.prompt);
        for (const Param &p : pass.params)
            line(p.name, p.value);
    }
    for (const QString &note : notes)
        out += QStringLiteral("* ") + note;
    return out.join(QLatin1Char('\n'));
}

// A1111, Forge, Civitai… ------------------------------------------------------------

namespace
{

/// Reads the resources Civitai lists: [{"type":"lora","modelName":…,"modelVersionName":…,"weight":…}]
void addResources(GenerationInfo &info, const QJsonArray &resources)
{
    for (const QJsonValue &v : resources) {
        const QJsonObject r = v.toObject();
        const QString type = r.value(QLatin1String("type")).toString().toLower();
        QString name = r.value(QLatin1String("modelName")).toString();
        if (name.isEmpty())
            name = r.value(QLatin1String("modelFileName")).toString();
        const QString version = r.value(QLatin1String("modelVersionName")).toString();
        if (!name.isEmpty() && !version.isEmpty())
            name += QStringLiteral(" – ") + version;
        if (name.isEmpty())
            continue;
        if (type == QLatin1String("checkpoint") || type == QLatin1String("model")) {
            if (info.model.isEmpty())
                info.model = name;
        } else if (type.contains(QLatin1String("lora")) || type == QLatin1String("lycoris")
                   || type == QLatin1String("dora") || type == QLatin1String("locon")) {
            QJsonValue weight = r.value(QLatin1String("weight"));
            if (weight.isUndefined())
                weight = r.value(QLatin1String("strength"));
            info.loras.append({name, scalarText(weight)}); // a title, not a path
        }
    }
}

/// Splits "Steps: 20, Sampler: Euler a, Template: \"a, b\", Civitai resources: [{…}, {…}]"
QList<Param> splitSettings(const QString &text)
{
    static const QRegularExpression keyPattern(QStringLiteral("\\G[\\s,]*([\\w][\\w \\-/.()+]*?):\\s*"));
    QList<Param> out;
    qsizetype pos = 0;
    while (pos < text.size()) {
        const auto m = keyPattern.match(text, pos);
        if (!m.hasMatch()) {
            const qsizetype comma = text.indexOf(QLatin1Char(','), pos + 1); // not a setting: skip it
            if (comma < 0)
                break;
            pos = comma;
            continue;
        }
        const qsizetype start = m.capturedEnd();
        qsizetype i = start;
        int depth = 0;
        bool quoted = false;
        const QChar first = i < text.size() ? text[i] : QChar();
        const bool structured = first == QLatin1Char('"') || first == QLatin1Char('{') || first == QLatin1Char('[');
        for (; i < text.size(); i++) {
            const QChar c = text[i];
            if (structured && quoted && c == QLatin1Char('\\'))
                i++;
            else if (structured && c == QLatin1Char('"'))
                quoted = !quoted;
            else if (structured && !quoted && (c == QLatin1Char('{') || c == QLatin1Char('[')))
                depth++;
            else if (structured && !quoted && (c == QLatin1Char('}') || c == QLatin1Char(']')))
                depth--;
            else if (!quoted && depth <= 0 && (c == QLatin1Char(',') || c == QLatin1Char('\n')))
                break;
        }
        QString value = text.mid(start, i - start).trimmed();
        if (first == QLatin1Char('"')) {
            // the quotes hold a JSON string
            const QJsonArray unquoted = parseJson(QLatin1Char('[') + value + QLatin1Char(']')).toArray();
            if (unquoted.size() == 1 && unquoted[0].isString())
                value = unquoted[0].toString();
        }
        out.append({m.captured(1).trimmed(), value});
        pos = i;
    }
    return out;
}

void addPromptLoras(GenerationInfo &info)
{
    static const QRegularExpression tag(QStringLiteral("<(?:lora|lyco):([^:>]+)(?::([^:>]*))?[^>]*>"),
                                        QRegularExpression::CaseInsensitiveOption);
    auto it = tag.globalMatch(info.prompt);
    while (it.hasNext()) {
        const auto m = it.next();
        info.addLora(m.captured(1), m.captured(2));
    }
}

}

GenerationInfo parseA1111(const QString &text)
{
    GenerationInfo info;

    // The settings start at the last line beginning with "Steps:"
    static const QRegularExpression settingsStart(QStringLiteral("(?:^|\\n)\\s*(?=Steps: ?\\d)"));
    qsizetype settingsAt = -1;
    qsizetype promptEnd = text.size();
    auto it = settingsStart.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        settingsAt = m.capturedEnd();
        promptEnd = m.capturedStart();
    }
    if (settingsAt < 0) {
        // Some tools change the order, or glue the settings to the prompt
        settingsAt = text.lastIndexOf(QLatin1String("Steps: "));
        if (settingsAt >= 0) {
            const qsizetype lineStart = text.lastIndexOf(QLatin1Char('\n'), settingsAt) + 1;
            static const QRegularExpression setting(QStringLiteral("^(Seed|Sampler|CFG scale|Size|Model|Version)\\b[^:\\n]*:"));
            if (setting.match(text.mid(lineStart, 40)).hasMatch())
                settingsAt = lineStart;
            promptEnd = settingsAt;
        }
    }

    if (settingsAt < 0) {
        // No step count: like A1111, accept a last line made of several settings
        const qsizetype lineStart = text.trimmed().lastIndexOf(QLatin1Char('\n')) + 1;
        static const QRegularExpression known(QStringLiteral("(?:^|, )(?:Seed|Sampler|CFG scale|Size|Model|Model hash|Clip skip): "));
        if (text.mid(lineStart).count(known) >= 3) {
            settingsAt = lineStart;
            promptEnd = lineStart;
        }
    }

    QString prompts = text.left(promptEnd);
    static const QRegularExpression negative(QStringLiteral("(?:^|\\n)\\s*Negative prompt:"));
    const auto n = negative.match(prompts);
    if (n.hasMatch()) {
        info.negativePrompt = prompts.mid(n.capturedEnd()).trimmed();
        prompts.truncate(n.capturedStart());
    }
    info.prompt = prompts.trimmed();
    if (info.prompt == QLatin1String("None")) // written by Python tools for “no text”
        info.prompt.clear();
    addPromptLoras(info);
    if (settingsAt < 0)
        return info;

    QString version;
    bool fromCivitai = false;
    const QList<Param> settings = splitSettings(text.mid(settingsAt));
    for (const Param &s : settings) {
        const QString key = s.name.toLower();
        if (key == QLatin1String("model")) {
            info.model = modelBaseName(s.value);
        } else if (key == QLatin1String("version")) {
            version = s.value;
        } else if (key == QLatin1String("lora hashes")) {
            // name: hash, name: hash
            const auto pairs = s.value.split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &pair : pairs)
                info.addLora(pair.section(QLatin1Char(':'), 0, -2).trimmed(), {});
        } else if (key == QLatin1String("civitai resources")) {
            fromCivitai = true;
            if (info.loras.isEmpty())
                addResources(info, parseJson(s.value).toArray());
        } else if (key == QLatin1String("hashes")) {
            const QJsonObject hashes = parseJsonObject(s.value);
            for (auto h = hashes.begin(); h != hashes.end(); ++h) {
                if (h.key().startsWith(QLatin1String("lora:"), Qt::CaseInsensitive))
                    info.addLora(h.key().mid(5), {});
            }
        } else if (!key.endsWith(QLatin1String("hashes")) && key != QLatin1String("civitai metadata")
                   && key != QLatin1String("vae hash")) {
            info.setParam(s.name, s.value);
        }
    }

    if (version.contains(QLatin1String("ComfyUI"), Qt::CaseInsensitive))
        info.tool = QStringLiteral("ComfyUI");
    else if (version.startsWith(QLatin1Char('f')) || version.contains(QLatin1String("neo")))
        info.tool = QStringLiteral("Forge");
    else if (version.startsWith(QLatin1Char('v')) || version.startsWith(QLatin1Char('1')))
        info.tool = QStringLiteral("AUTOMATIC1111");
    else if (version.isEmpty() && fromCivitai)
        info.tool = QStringLiteral("Civitai");
    else
        info.tool = loc("A1111-style parameters", "Paramètres au format A1111");
    info.setParam(QStringLiteral("Version"), version);
    return info;
}

// Flat JSON: InvokeAI, SwarmUI, Fooocus, NovelAI, Draw Things, Tensor.Art… -------------------

namespace
{

QString normalized(const QString &key)
{
    QString out;
    for (const QChar c : key) {
        if (c.isLetterOrNumber())
            out += c.toLower();
    }
    return out;
}

/// The name of a model given as text or as an object.
QString modelName(const QJsonValue &value)
{
    if (value.isString())
        return modelBaseName(value.toString());
    const QJsonObject o = value.toObject();
    for (const char *key : {"name", "model_name", "modelFileName", "modelName", "lora_name", "filename", "label"}) {
        const QString name = o.value(QLatin1String(key)).toString();
        if (!name.isEmpty())
            return modelBaseName(name);
    }
    return {};
}

void addFlatLoras(GenerationInfo &info, QJsonValue value, const QJsonValue &weights)
{
    if (value.isString())
        value = parseJson(value.toString());
    const QJsonArray list = value.toArray();
    for (qsizetype i = 0; i < list.size(); i++) {
        const QJsonValue v = list[i];
        if (v.isString()) { // SwarmUI: two parallel lists
            info.addLora(v.toString(), scalarText(weights.toArray().at(i)));
        } else if (v.isArray()) { // Fooocus: [name, weight, hash]
            info.addLora(v.toArray().at(0).toString(), scalarText(v.toArray().at(1)));
        } else {
            const QJsonObject o = v.toObject();
            QString name = modelName(o);
            for (const char *key : {"model", "lora"}) { // InvokeAI, by version
                if (name.isEmpty())
                    name = modelName(o.value(QLatin1String(key)));
            }
            QString weight;
            for (const char *key : {"weight", "strength", "model_weight", "strength_model"}) {
                if (weight.isEmpty())
                    weight = scalarText(o.value(QLatin1String(key)));
            }
            info.addLora(name, weight);
        }
    }
}

}

GenerationInfo parseFlatJson(const QJsonObject &json)
{
    QHash<QString, QJsonValue> fields;
    for (auto it = json.begin(); it != json.end(); ++it)
        fields.insert(normalized(it.key()), it.value());

    const auto first = [&fields](std::initializer_list<const char *> keys) {
        for (const char *key : keys) {
            const QString text = scalarText(fields.value(QLatin1String(key)));
            if (!text.isEmpty())
                return text;
        }
        return QString();
    };

    GenerationInfo info;
    info.prompt = first({"positiveprompt", "prompt", "positive", "c"});
    info.negativePrompt = first({"negativeprompt", "negative", "uc"});
    for (const char *key : {"checkpointfilename", "model", "basemodel", "modelname", "usestablediffusionmodel", "stablediffusionmodel", "modelweights"}) {
        if (info.model.isEmpty())
            info.model = modelName(fields.value(QLatin1String(key)));
    }

    addFlatLoras(info, fields.value(QStringLiteral("loras")), fields.value(QStringLiteral("loraweights")));
    for (int i = 1; i <= 10; i++) { // Fooocus: "name : weight"
        const QString combined = fields.value(QStringLiteral("loracombined%1").arg(i)).toString();
        info.addLora(combined.section(QLatin1String(" : "), 0, 0), combined.section(QLatin1String(" : "), 1, 1));
    }
    for (const char *key : {"resources", "models"}) {
        if (info.loras.isEmpty())
            addResources(info, fields.value(QLatin1String(key)).toArray());
    }
    addPromptLoras(info);

    info.setParam(QStringLiteral("Steps"), first({"steps", "numinferencesteps", "numsteps"}));
    info.setParam(QStringLiteral("Sampler"), first({"sampler", "samplername", "comfyuisampler", "autowebuisampler"}));
    info.setParam(QStringLiteral("Scheduler"), first({"scheduler", "schedulername", "comfyuischeduler", "noiseschedule"}));
    info.setParam(QStringLiteral("CFG scale"), first({"cfgscale", "cfg", "guidancescale", "scale"}));
    info.setParam(QStringLiteral("Guidance"), first({"guidance", "fluxguidancescale"}));
    info.setParam(QStringLiteral("Seed"), first({"seed", "noiseseed"}));
    const QString width = first({"width"});
    const QString height = first({"height"});
    if (!width.isEmpty() && !height.isEmpty())
        info.setParam(QStringLiteral("Size"), width + QLatin1Char('x') + height);
    info.setParam(QStringLiteral("Size"), first({"size", "resolution"}));
    info.setParam(QStringLiteral("Denoising strength"), first({"denoise", "denoisingstrength", "strength", "promptstrength"}));
    info.setParam(QStringLiteral("Clip skip"), first({"clipskip"}));
    info.setParam(QStringLiteral("Shift"), first({"shift", "sigmashift"}));
    info.setParam(QStringLiteral("Performance"), first({"performance"}));
    info.setParam(QStringLiteral("Styles"), first({"styles"}));
    for (const char *key : {"vae", "vaemodel", "usevaemodel"})
        info.setParam(QStringLiteral("VAE"), modelName(fields.value(QLatin1String(key))));
    info.setParam(QStringLiteral("Mode"), first({"generationmode"}));
    return info;
}

// Recognising the source ---------------------------------------------------------------

namespace
{

bool parseMidjourney(const QString &text, GenerationInfo &info)
{
    static const QRegularExpression job(QStringLiteral("\\s*Job ID:\\s*([0-9a-fA-F-]{36})"));
    const auto m = job.match(text);
    if (!m.hasMatch())
        return false;
    info.tool = QStringLiteral("Midjourney");
    QString prompt = text.left(m.capturedStart()).trimmed();
    static const QRegularExpression option(QStringLiteral("\\s--(\\w+)(?:\\s+((?!--)[^\\s]+))?"));
    auto it = option.globalMatch(prompt);
    qsizetype end = -1;
    while (it.hasNext()) {
        const auto o = it.next();
        if (end < 0)
            end = o.capturedStart();
        const QString name = o.captured(1);
        const QString value = o.captured(2).isEmpty() ? QStringLiteral("true") : o.captured(2);
        if (name == QLatin1String("v") || name == QLatin1String("niji"))
            info.model = (name == QLatin1String("v") ? QStringLiteral("Midjourney v") : QStringLiteral("Niji ")) + value;
        else
            info.setParam(name == QLatin1String("seed") ? QStringLiteral("Seed") : name, value);
    }
    info.prompt = end < 0 ? prompt : prompt.left(end).trimmed();
    info.setParam(QStringLiteral("Job ID"), m.captured(1));
    return true;
}

GenerationInfo parseJsonText(const QJsonObject &json, const QString &fileName)
{
    GenerationInfo info;
    if (ComfyGraph::looksLikeGraph(json)) {
        // Civitai stores the readable values next to the graph
        const QJsonValue extra = json.value(QLatin1String("extraMetadata"));
        const QJsonObject readable = extra.isString() ? parseJsonObject(extra.toString()) : extra.toObject();
        info = parseFlatJson(readable);
        info.fillFrom(ComfyGraph(json).analyze(fileName));
        info.tool = readable.isEmpty() ? QStringLiteral("ComfyUI") : QStringLiteral("Civitai (ComfyUI)");
    } else if (json.value(QLatin1String("prompt")).isObject()
               && ComfyGraph::looksLikeGraph(json.value(QLatin1String("prompt")).toObject())) {
        info = ComfyGraph(json.value(QLatin1String("prompt")).toObject()).analyze(fileName);
    } else if (json.contains(QLatin1String("sui_image_params"))) {
        info = parseFlatJson(json.value(QLatin1String("sui_image_params")).toObject());
        info.tool = QStringLiteral("SwarmUI");
    } else if (json.contains(QLatin1String("uc")) && json.contains(QLatin1String("c"))) {
        info = parseFlatJson(json);
        info.tool = QStringLiteral("Draw Things");
    } else if (json.contains(QLatin1String("uc")) || json.contains(QLatin1String("v4_prompt"))) {
        info = parseFlatJson(json);
        info.tool = QStringLiteral("NovelAI");
        const QJsonArray characters = json.value(QLatin1String("v4_prompt"))
                                          .toObject()
                                          .value(QLatin1String("caption"))
                                          .toObject()
                                          .value(QLatin1String("char_captions"))
                                          .toArray();
        for (const QJsonValue &c : characters)
            info.prompt += QStringLiteral("\n| ") + c.toObject().value(QLatin1String("char_caption")).toString();
    } else if (json.contains(QLatin1String("base_model")) || json.contains(QLatin1String("performance"))) {
        info = parseFlatJson(json);
        info.tool = QStringLiteral("Fooocus");
    } else if (json.contains(QLatin1String("prompt")) || json.contains(QLatin1String("positive_prompt"))) {
        info = parseFlatJson(json);
    }
    return info;
}

}

GenerationInfo interpret(const RawMetadata &raw, const QString &fileName)
{
    GenerationInfo info;
    const auto merge = [&info](GenerationInfo other, const QString &tool = {}) {
        if (!other.hasGeneration())
            return;
        if (!tool.isEmpty())
            other.tool = tool;
        info.fillFrom(other);
    };
    const auto jsonOf = [&raw](const char *key) {
        return parseJsonObject(raw.value(QLatin1String(key)));
    };

    // 1. Formats with a name of their own
    const QJsonObject invoke = jsonOf("invokeai_metadata");
    if (!invoke.isEmpty()) {
        GenerationInfo i = parseFlatJson(invoke);
        i.setParam(QStringLiteral("Version"), invoke.value(QLatin1String("app_version")).toString());
        merge(i, QStringLiteral("InvokeAI"));
    }
    const QJsonObject oldInvoke = jsonOf("sd-metadata");
    if (!oldInvoke.isEmpty()) {
        QJsonObject image = oldInvoke.value(QLatin1String("image")).toObject();
        const QJsonValue prompt = image.value(QLatin1String("prompt"));
        if (prompt.isArray())
            image.insert(QLatin1String("prompt"), prompt.toArray().at(0).toObject().value(QLatin1String("prompt")));
        image.insert(QLatin1String("model_weights"), oldInvoke.value(QLatin1String("model_weights")));
        merge(parseFlatJson(image), QStringLiteral("InvokeAI"));
    }
    merge(parseFlatJson(jsonOf("generation_data")), QStringLiteral("Tensor.Art"));

    // 2. Text written for people or for Civitai: as shown in the interface, before any graph
    for (const char *key : {"parameters", "Exif.UserComment", "Comment", "Xmp.UserComment", "Xmp.parameters", "Exif.ImageDescription", "Exif.Model", "Exif.XPComment"}) {
        const QString text = raw.value(QLatin1String(key));
        if (text.isEmpty())
            continue;
        if (text.trimmed().startsWith(QLatin1Char('{'))) {
            GenerationInfo json = parseJsonText(parseJsonObject(text), fileName);
            if (json.tool == QLatin1String("NovelAI") && json.model.isEmpty())
                json.model = raw.value(QStringLiteral("Source"));
            merge(json);
        } else if (text.contains(QLatin1String("Steps: ")) || qstrcmp(key, "parameters") == 0) {
            merge(parseA1111(text));
        }
    }

    // 3. Values some ComfyUI nodes add next to the graph
    merge(parseFlatJson(jsonOf("extraMetadata")), QStringLiteral("ComfyUI"));
    merge(parseFlatJson(jsonOf("imagemetahub_data")), QStringLiteral("ComfyUI"));

    // 4. The ComfyUI graph, which completes what precedes
    const QJsonObject graph = jsonOf("prompt");
    if (ComfyGraph::looksLikeGraph(graph)) {
        GenerationInfo comfy = ComfyGraph(graph).analyze(fileName);
        if (comfy.hasGeneration()) {
            // Nodes that write "parameters" often leave their default values in it (seed 0, 20 steps,
            // "unknown"…): what the graph says for certain is more reliable. Their prompt is better
            // when the graph only knows how the text was produced.
            if (!comfy.notes.isEmpty() && !info.prompt.isEmpty() && info.prompt != QLatin1String("unknown")) {
                comfy.prompt.clear();
                comfy.notes.clear();
            }
            const QString computed = loc("(computed)", "(calculé)");
            for (Param &p : comfy.params) {
                if (p.value == computed && !info.param(p.name).isEmpty())
                    p.value = info.param(p.name);
            }
            if (info.model == QLatin1String("unknown"))
                info.model.clear();
            comfy.fillFrom(info);
            info = comfy;
        }
        if (!info.hasGeneration())
            info.notes = comfy.notes;
        info.tool = QStringLiteral("ComfyUI");
    } else if (raw.contains(QStringLiteral("negative_prompt")) || raw.contains(QStringLiteral("Negative Prompt"))) {
        // Easy Diffusion: one PNG text per setting
        QJsonObject fields;
        for (const TextEntry &e : raw.entries)
            fields.insert(e.key, e.value);
        merge(parseFlatJson(fields), info.tool.isEmpty() ? QStringLiteral("Easy Diffusion") : QString());
    } else if (raw.contains(QStringLiteral("workflow")) && !info.hasGeneration()) {
        info.tool = QStringLiteral("ComfyUI");
        info.notes += loc("The file only holds the workflow as drawn, not the values that were executed.",
                          "Le fichier ne contient que le workflow dessiné, pas les valeurs exécutées.");
    }

    // 5. Online services
    if (!info.hasGeneration()) {
        for (const char *key : {"Description", "Xmp.description", "Exif.ImageDescription"}) {
            if (parseMidjourney(raw.value(QLatin1String(key)), info))
                break;
        }
    }
    if (!info.hasGeneration() && info.notes.isEmpty()) {
        const bool declaredAi = raw.value(QStringLiteral("Xmp.DigitalSourceType"))
                                    .contains(QLatin1String("trainedAlgorithmicMedia"), Qt::CaseInsensitive);
        if (raw.hasC2pa && !raw.c2paIssuer.isEmpty())
            info.tool = raw.c2paIssuer;
        else if (declaredAi)
            info.tool = raw.value(QStringLiteral("Xmp.Credit"));
        if (raw.hasC2pa)
            info.notes += loc("Content Credentials (C2PA) are present, but they do not include the prompt or settings. "
                              "The signature is not verified.",
                              "Des « Content Credentials » (C2PA) sont présents, mais ils ne contiennent ni prompt ni "
                              "réglages. La signature n'est pas vérifiée.");
        else if (declaredAi)
            info.notes += loc("The file is declared as AI-generated, without the prompt or settings.",
                              "Le fichier est déclaré comme généré par IA, sans prompt ni réglages.");
    }
    return info;
}

}
