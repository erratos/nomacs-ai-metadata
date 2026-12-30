// SPDX-License-Identifier: GPL-3.0-or-later
#include "GenerationInfo.h"
#include "Json.h"

#include <QBuffer>
#include <QtEndian>
#include <QtTest>

using namespace aimeta;

namespace
{

QByteArray be32(quint32 v)
{
    v = qToBigEndian(v);
    return QByteArray(reinterpret_cast<const char *>(&v), 4);
}

QByteArray chunk(const QByteArray &type, const QByteArray &data)
{
    return be32(quint32(data.size())) + type + data + QByteArray(4, '\0'); // the CRC is not checked
}

QByteArray png(const QByteArray &chunks)
{
    return QByteArray("\x89PNG\r\n\x1a\n", 8) + chunks + chunk("IEND", {});
}

QByteArray text(const QByteArray &key, const QByteArray &value)
{
    return chunk("tEXt", key + '\0' + value);
}

/// EXIF block, little-endian header, holding one UserComment
QByteArray exifComment(const QByteArray &comment)
{
    QByteArray t("II*\0\x08\0\0\0", 8);
    const auto u16 = [&t](quint16 v) { t += char(v & 255); t += char(v >> 8); };
    const auto u32 = [&](quint32 v) { u16(v & 0xFFFF); u16(v >> 16); };
    u16(1); u16(0x8769); u16(4); u32(1); u32(26); u32(0);
    u16(1); u16(0x9286); u16(7); u32(quint32(comment.size())); u32(44); u32(0);
    return t + comment;
}

QByteArray jpeg(const QByteArray &exif)
{
    const QByteArray data = QByteArray("Exif\0\0", 6) + exif;
    const quint16 size = quint16(data.size() + 2);
    return QByteArray("\xFF\xD8\xFF\xE1") + char(size >> 8) + char(size & 255) + data + QByteArray("\xFF\xD9");
}

QByteArray utf16(const QString &s, bool bigEndian)
{
    QByteArray out;
    for (const QChar c : s) {
        const char hi = char(c.unicode() >> 8);
        const char lo = char(c.unicode() & 255);
        out += bigEndian ? hi : lo;
        out += bigEndian ? lo : hi;
    }
    return out;
}

GenerationInfo read(QByteArray file, const QString &name = QStringLiteral("image.png"))
{
    QBuffer buffer(&file);
    buffer.open(QIODevice::ReadOnly);
    return interpret(readImageText(buffer), name);
}

const char *a1111 = "a cat, <lora:fluffy:0.8>\nsecond line\nNegative prompt: dog\nSteps: 20, Sampler: DPM++ 2M, "
                    "Schedule type: Karras, CFG scale: 7, Seed: 42, Size: 512x768, Model hash: abc, Model: dream_v8, "
                    "Template: \"x, y: z\", Lora hashes: \"fluffy: 123, other: 456\", Version: v1.10.1";

// Two saved images; the main one goes through a hires pass.
const char *comfy = R"J({
"1":{"class_type":"UNETLoader","inputs":{"unet_name":"Flux\\base.safetensors"}},
"2":{"class_type":"LoraLoaderModelOnly","inputs":{"lora_name":"a/style.safetensors","strength_model":0.30000000000000004,"model":["1",0]}},
"3":{"class_type":"Power Lora Loader (rgthree)","inputs":{"lora_1":{"on":true,"lora":"face.safetensors","strength":1},"lora_2":{"on":false,"lora":"off.safetensors","strength":1},"model":["2",0]}},
"4":{"class_type":"StringConcatenate","inputs":{"string_a":"a cat","string_b":["5",0],"delimiter":", "}},
"5":{"class_type":"PrimitiveStringMultiline","inputs":{"value":"on a roof"}},
"6":{"class_type":"CLIPTextEncode","inputs":{"text":["4",0],"clip":["20",0]}},
"7":{"class_type":"ConditioningZeroOut","inputs":{"conditioning":["6",0]}},
"8":{"class_type":"PrimitiveInt","inputs":{"value":18446744073709551615}},
"9":{"class_type":"EmptyLatentImage","inputs":{"width":832,"height":1216,"batch_size":1}},
"10":{"class_type":"KSampler","inputs":{"seed":["8",0],"steps":8,"cfg":1.0,"sampler_name":"euler","scheduler":"simple","denoise":1.0,"model":["3",0],"positive":["6",0],"negative":["7",0],"latent_image":["9",0]}},
"11":{"class_type":"KSampler","inputs":{"seed":7,"steps":4,"cfg":1.0,"sampler_name":"euler","scheduler":"simple","denoise":0.4,"model":["3",0],"positive":["6",0],"negative":["7",0],"latent_image":["10",0]},"is_changed":[NaN]},
"12":{"class_type":"VAEDecode","inputs":{"samples":["11",0],"vae":["21",0]}},
"13":{"class_type":"SaveImage","inputs":{"filename_prefix":"out/final","images":["12",0]}},
"14":{"class_type":"LoadImage","inputs":{"image":"mask.png"}},
"15":{"class_type":"SaveImage","inputs":{"filename_prefix":"out/final_mask","images":["14",0]}},
"20":{"class_type":"CLIPLoader","inputs":{"clip_name":"t5.safetensors"}},
"21":{"class_type":"VAELoader","inputs":{"vae_name":"ae.safetensors"}}
})J";

}

class TestMetadata : public QObject
{
    Q_OBJECT

private slots:
    void a1111Png()
    {
        const auto i = read(png(text("parameters", a1111)));
        QCOMPARE(i.tool, "AUTOMATIC1111");
        QCOMPARE(i.model, "dream_v8");
        QCOMPARE(i.prompt, "a cat, <lora:fluffy:0.8>\nsecond line");
        QCOMPARE(i.negativePrompt, "dog");
        QCOMPARE(i.param("Seed"), "42");
        QCOMPARE(i.param("Template"), "x, y: z");
        QCOMPARE(i.loras.size(), 2);
        QCOMPARE(i.loras[0].weight, "0.8");
        QCOMPARE(i.loras[1].name, "other");
    }

    void a1111JpegBothByteOrders()
    {
        for (const bool bigEndian : {true, false}) {
            const QByteArray comment = QByteArray("UNICODE\0", 8) + utf16(QString::fromLatin1(a1111), bigEndian);
            QCOMPARE(read(jpeg(exifComment(comment))).param("Seed"), "42");
        }
    }

    void civitaiResources()
    {
        const auto i = parseA1111(R"(p
Steps: 25, Seed: 1, Civitai resources: [{"type":"checkpoint","modelName":"Big, Model","modelVersionName":"v2"},{"type":"lora","weight":0.7,"modelName":"L"}], Civitai metadata: {})");
        QCOMPARE(i.model, "Big, Model – v2");
        QCOMPARE(i.loras.size(), 1);
        QCOMPARE(i.loras[0].weight, "0.7");
        QCOMPARE(i.tool, "Civitai");
    }

    void comfyMainImage()
    {
        const auto i = read(png(text("prompt", comfy)), "final_00001_.png");
        QCOMPARE(i.tool, "ComfyUI");
        QCOMPARE(i.model, "base");
        QCOMPARE(i.prompt, "a cat, on a roof");
        QCOMPARE(i.negativePrompt, "");
        QCOMPARE(i.loras.size(), 2);
        QCOMPARE(i.loras[0].name, "style");
        QCOMPARE(i.loras[0].weight, "0.3");
        QCOMPARE(i.loras[1].name, "face");
        QCOMPARE(i.param("Seed"), "18446744073709551615"); // must not be rounded
        QCOMPARE(i.param("Steps"), "8"); // the first pass, not the hires one
        QCOMPARE(i.param("Size"), "832x1216");
        QCOMPARE(i.param("VAE"), "ae");
        QCOMPARE(i.otherPasses.size(), 1);
    }

    void comfyOtherOutputIsNotGenerated()
    {
        const auto i = read(png(text("prompt", comfy)), "final_mask_00001_.png");
        QVERIFY(!i.hasGeneration());
        QCOMPARE(i.notes.size(), 1);
    }

    void comfyGraphBeatsDefaultParameters()
    {
        const auto i = read(png(text("parameters", "unknown\nSteps: 20, Seed: 0, Model: unknown") + text("prompt", comfy)), "final_1.png");
        QCOMPARE(i.model, "base");
        QCOMPARE(i.param("Steps"), "8");
        QCOMPARE(i.prompt, "a cat, on a roof");
    }

    void comfyGuiderWithoutCfg()
    {
        const QByteArray graph = R"J({
"1":{"class_type":"UNETLoader","inputs":{"unet_name":"m.safetensors"}},
"2":{"class_type":"BasicGuider","inputs":{"model":["1",0],"conditioning":["3",0]}},
"3":{"class_type":"CLIPTextEncode","inputs":{"text":"a cat","clip":["9",0]}},
"4":{"class_type":"BasicScheduler","inputs":{"scheduler":"beta","steps":18,"denoise":1.0,"model":["1",0]}},
"5":{"class_type":"SamplerCustomAdvanced","inputs":{"guider":["2",0],"sigmas":["4",0]}},
"6":{"class_type":"SaveImage","inputs":{"filename_prefix":"a","images":["5",0]}}
})J";
        const auto i = read(png(text("prompt", graph)), "a_00001_.png");
        QCOMPARE(i.prompt, "a cat");
        QCOMPARE(i.param("Steps"), "18");
        QVERIFY(!i.param("CFG scale").isEmpty()); // says there is none
    }

    void comfyCycleEnds()
    {
        read(png(text("prompt", R"({"1":{"class_type":"KSampler","inputs":{"steps":1,"denoise":0.5,"model":["1",0],"positive":["1",0],"latent_image":["1",0]}},"2":{"class_type":"SaveImage","inputs":{"images":["1",0],"filename_prefix":["2",0]}}})")));
    }

    void invokeAi()
    {
        const auto i = read(png(text("invokeai_metadata", R"({"positive_prompt":"cat","negative_prompt":"dog","width":880,"height":1184,"seed":5,"steps":4,"cfg_scale":3.5,"scheduler":"euler","model":{"name":"flux.gguf"},"loras":[{"model":{"name":"L1"},"weight":0.75}],"app_version":"6.1"})")));
        QCOMPARE(i.tool, "InvokeAI");
        QCOMPARE(i.model, "flux");
        QCOMPARE(i.prompt, "cat");
        QCOMPARE(i.loras[0].name, "L1");
        QCOMPARE(i.loras[0].weight, "0.75");
        QCOMPARE(i.param("Size"), "880x1184");
        // older versions
        const auto old = read(png(text("invokeai_metadata", R"({"positive_prompt":"cat","model":{"model_name":"sd15"},"loras":[{"lora":{"model_name":"L2"},"weight":1}]})")));
        QCOMPARE(old.model, "sd15");
        QCOMPARE(old.loras[0].name, "L2");
    }

    void otherJsonFormats()
    {
        const auto swarm = read(png(text("parameters", R"({"sui_image_params":{"prompt":"cat","model":"m/x.safetensors","seed":9,"cfgscale":7,"loras":["a","b"],"loraweights":["1","0.5"]}})")));
        QCOMPARE(swarm.tool, "SwarmUI");
        QCOMPARE(swarm.model, "x");
        QCOMPARE(swarm.loras[1].weight, "0.5");

        const auto nai = read(png(text("Software", "NovelAI") + text("Source", "NAI Diffusion V4") + text("Comment", R"({"prompt":"cat","uc":"dog","steps":28,"scale":5,"seed":3,"sampler":"k_euler"})")));
        QCOMPARE(nai.tool, "NovelAI");
        QCOMPARE(nai.model, "NAI Diffusion V4");
        QCOMPARE(nai.negativePrompt, "dog");

        const auto fooocus = read(png(text("parameters", R"({"prompt":"cat","base_model":"jug.safetensors","seed":"4","loras":[["offset.safetensors",0.1,"h"]]})")));
        QCOMPARE(fooocus.tool, "Fooocus");
        QCOMPARE(fooocus.loras[0].name, "offset");
    }

    void midjourney()
    {
        const auto i = read(png(text("Description", "a cat on a roof --ar 3:2 --v 6.1 Job ID: 01234567-89ab-cdef-0123-456789abcdef")));
        QCOMPARE(i.tool, "Midjourney");
        QCOMPARE(i.prompt, "a cat on a roof");
        QCOMPARE(i.model, "Midjourney v6.1");
        QCOMPARE(i.param("ar"), "3:2");
    }

    void ordinaryAndDamagedFiles()
    {
        QVERIFY(!read(png(text("Comment", "Created with GIMP"))).hasGeneration());
        QVERIFY(!read(jpeg(exifComment(QByteArray("ASCII\0\0\0hello", 13)))).hasGeneration());
        QVERIFY(!read({}).hasGeneration());
        const QByteArray whole = png(text("parameters", a1111) + text("prompt", comfy));
        for (qsizetype n = 0; n < whole.size(); n += 7)
            read(whole.left(n));
        const QByteArray photo = jpeg(exifComment(QByteArray("UNICODE\0", 8) + utf16(QString::fromLatin1(a1111), true)));
        for (qsizetype n = 0; n < photo.size(); n++) {
            QByteArray damaged = photo;
            damaged[n] = char(0xFF);
            read(damaged);
        }
    }
};

QTEST_GUILESS_MAIN(TestMetadata)
#include "test_metadata.moc"
