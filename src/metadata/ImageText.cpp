// SPDX-License-Identifier: GPL-3.0-or-later
#include "ImageText.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QXmlStreamReader>
#include <QtEndian>

#include <zlib.h>

namespace aimeta
{

namespace
{

constexpr qint64 maxBlock = 64 * 1024 * 1024; // refuse anything larger, compressed or not
constexpr qint64 maxScan = 16 * 1024 * 1024; // how far to look for EXIF in ISO-BMFF files

QString decodeUtf8OrLatin1(const QByteArray &data)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8(data);
    return utf8.hasError() ? QString::fromLatin1(data) : text;
}

QByteArray inflateBlock(const QByteArray &data)
{
    z_stream z = {};
    if (inflateInit(&z) != Z_OK)
        return {};

    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    z.avail_in = static_cast<uInt>(data.size());

    QByteArray out;
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    int status = Z_OK;
    while (status == Z_OK && out.size() < maxBlock) {
        z.next_out = reinterpret_cast<Bytef *>(buffer.data());
        z.avail_out = static_cast<uInt>(buffer.size());
        status = inflate(&z, Z_NO_FLUSH);
        out.append(buffer.constData(), buffer.size() - z.avail_out);
    }
    inflateEnd(&z);
    return status == Z_STREAM_END ? out : QByteArray();
}

void add(RawMetadata &raw, const QString &key, QString value)
{
    while (value.endsWith(QChar(0)))
        value.chop(1);
    if (!value.trimmed().isEmpty())
        raw.entries.append({key, value});
}

// EXIF ------------------------------------------------------------------------

QString decodeUtf16(const QByteArray &data, bool bigEndianHint)
{
    if (data.startsWith("\xFE\xFF") || data.startsWith("\xFF\xFE"))
        return QStringDecoder(QStringDecoder::Utf16)(data);

    // Writers disagree on the byte order, whatever the EXIF header says: for mostly
    // western text the zero bytes give it away.
    int zeroEven = 0;
    int zeroOdd = 0;
    for (qsizetype i = 0; i + 1 < data.size(); i += 2) {
        zeroEven += data[i] == 0;
        zeroOdd += data[i + 1] == 0;
    }
    if (zeroEven == 0 && zeroOdd == 0) {
        // no zero at all: some tools announce UNICODE but store UTF-8
        QStringDecoder utf8(QStringDecoder::Utf8);
        const QString text = utf8(data);
        if (!utf8.hasError())
            return text;
    }
    const bool bigEndian = zeroEven == zeroOdd ? bigEndianHint : zeroEven > zeroOdd;
    return QStringDecoder(bigEndian ? QStringDecoder::Utf16BE : QStringDecoder::Utf16LE)(data);
}

class ExifReader
{
public:
    ExifReader(const QByteArray &tiff, RawMetadata &raw)
        : mData(tiff)
        , mRaw(raw)
    {
    }

    bool read()
    {
        if (mData.startsWith(QByteArrayView("II*\0", 4)))
            mBigEndian = false;
        else if (mData.startsWith(QByteArrayView("MM\0*", 4)))
            mBigEndian = true;
        else
            return false;
        return readIfd(u32(4), 0);
    }

private:
    quint16 u16(qint64 pos) const
    {
        if (pos < 0 || pos + 2 > mData.size())
            return 0;
        const char *p = mData.constData() + pos;
        return mBigEndian ? qFromBigEndian<quint16>(p) : qFromLittleEndian<quint16>(p);
    }

    quint32 u32(qint64 pos) const
    {
        if (pos < 0 || pos + 4 > mData.size())
            return 0;
        const char *p = mData.constData() + pos;
        return mBigEndian ? qFromBigEndian<quint32>(p) : qFromLittleEndian<quint32>(p);
    }

    bool readIfd(qint64 pos, int depth)
    {
        const int count = u16(pos);
        if (pos < 8 || count == 0 || pos + 2 + count * 12 > mData.size() || depth > 2)
            return false;

        for (int i = 0; i < count; i++) {
            const qint64 entry = pos + 2 + i * 12;
            const quint16 tag = u16(entry);
            const quint16 type = u16(entry + 2);
            const qint64 size = u32(entry + 4); // only byte-sized types are read below

            if (tag == 0x8769) {
                readIfd(u32(entry + 8), depth + 1);
                continue;
            }
            const char *name = nullptr;
            switch (tag) {
            case 0x010E: name = "ImageDescription"; break;
            case 0x010F: name = "Make"; break;
            case 0x0110: name = "Model"; break;
            case 0x0131: name = "Software"; break;
            case 0x013B: name = "Artist"; break;
            case 0x9286: name = "UserComment"; break;
            case 0x9C9C: name = "XPComment"; break;
            }
            if (!name || (type != 1 && type != 2 && type != 7 && type != 129))
                continue;

            const qint64 at = size <= 4 ? entry + 8 : u32(entry + 8);
            if (at + size > mData.size())
                continue;
            addText(name, tag, mData.mid(at, size));
        }
        return true;
    }

    void addText(const char *name, quint16 tag, const QByteArray &value)
    {
        QString text;
        if (tag == 0x9C9C) {
            text = decodeUtf16(value, false);
        } else if (tag == 0x9286 && value.startsWith(QByteArrayView("UNICODE\0", 8))) {
            text = decodeUtf16(value.mid(8), mBigEndian);
        } else if (tag == 0x9286
                   && (value.startsWith(QByteArrayView("ASCII\0\0\0", 8))
                       || value.startsWith(QByteArrayView("\0\0\0\0\0\0\0\0", 8)))) {
            text = decodeUtf8OrLatin1(value.mid(8));
        } else {
            text = decodeUtf8OrLatin1(value);
        }

        // ComfyUI (WebP, AVIF) stores "prompt:{…}" and "workflow:{…}" in unrelated tags
        static const QRegularExpression named(QStringLiteral("^\\s*(\\w+)\\s*:\\s*(\\{.*)$"),
                                              QRegularExpression::DotMatchesEverythingOption);
        const auto m = named.match(text);
        if (m.hasMatch())
            add(mRaw, m.captured(1).toLower(), m.captured(2));
        else
            add(mRaw, QStringLiteral("Exif.") + QLatin1String(name), text);
    }

    const QByteArray mData;
    RawMetadata &mRaw;
    bool mBigEndian = false;
};

bool readExif(QByteArray data, RawMetadata &raw)
{
    if (data.startsWith(QByteArrayView("Exif\0", 5)))
        data.remove(0, 6);
    return ExifReader(data, raw).read();
}

// XMP -------------------------------------------------------------------------

void readXmp(const QByteArray &data, RawMetadata &raw)
{
    static const QSet<QString> wanted = {QStringLiteral("UserComment"),
                                         QStringLiteral("description"),
                                         QStringLiteral("CreatorTool"),
                                         QStringLiteral("DigitalSourceType"),
                                         QStringLiteral("parameters"),
                                         QStringLiteral("Credit")};
    QXmlStreamReader xml(data);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        const auto attributes = xml.attributes();
        for (const auto &a : attributes) {
            if (wanted.contains(a.name().toString()))
                add(raw, QStringLiteral("Xmp.") + a.name().toString(), a.value().toString());
        }
        const QString name = xml.name().toString();
        if (wanted.contains(name))
            add(raw,
                QStringLiteral("Xmp.") + name,
                xml.readElementText(QXmlStreamReader::IncludeChildElements).trimmed());
    }
}

// C2PA ------------------------------------------------------------------------

void readC2pa(const QByteArray &data, RawMetadata &raw)
{
    raw.hasC2pa = true;
    if (!raw.c2paIssuer.isEmpty())
        return;
    // The manifest is signed CBOR; only look for the names of the main services.
    static const struct {
        const char *needle;
        const char *name;
    } issuers[] = {{"OpenAI", "OpenAI"},
                   {"ChatGPT", "OpenAI"},
                   {"Adobe Firefly", "Adobe Firefly"},
                   {"Adobe_Firefly", "Adobe Firefly"},
                   {"Google", "Google"},
                   {"Microsoft", "Microsoft"},
                   {"Black Forest Labs", "Black Forest Labs"},
                   {"Stability AI", "Stability AI"}};
    for (const auto &issuer : issuers) {
        if (data.contains(issuer.needle)) {
            raw.c2paIssuer = QString::fromLatin1(issuer.name);
            return;
        }
    }
}

// Containers --------------------------------------------------------------------

void addPngText(RawMetadata &raw, const QString &key, const QString &value)
{
    if (key == QLatin1String("XML:com.adobe.xmp")) {
        readXmp(value.toUtf8(), raw);
        return;
    }
    if (key.startsWith(QLatin1String("Raw profile type "))) {
        // ImageMagick: "\n<name>\n<length>\n<hexadecimal data>"
        const QByteArray text = value.trimmed().toLatin1();
        const qsizetype hex = text.indexOf('\n', text.indexOf('\n') + 1);
        const QByteArray data = QByteArray::fromHex(text.mid(hex + 1));
        if (key.endsWith(QLatin1String("exif")) || key.endsWith(QLatin1String("APP1")))
            readExif(data, raw);
        else if (key.endsWith(QLatin1String("xmp")))
            readXmp(data, raw);
        return;
    }
    add(raw, key, value);
}

void readPng(QIODevice &device, RawMetadata &raw)
{
    qint64 pos = 8;
    while (pos < device.size() && device.seek(pos)) {
        const QByteArray header = device.read(8);
        if (header.size() < 8)
            break;
        const qint64 size = qFromBigEndian<quint32>(header.constData());
        const QByteArray type = header.mid(4);
        pos += size + 12;

        if (type == "IEND")
            break;
        const bool isText = type == "tEXt" || type == "zTXt" || type == "iTXt";
        if (size > maxBlock || (!isText && type != "eXIf" && type != "caBX"))
            continue;

        const QByteArray data = device.read(size);
        if (type == "eXIf") {
            readExif(data, raw);
        } else if (type == "caBX") {
            readC2pa(data, raw);
        } else {
            const qsizetype end = data.indexOf('\0');
            if (end < 0)
                continue;
            const QString key = QString::fromLatin1(data.left(end));
            QByteArray value = data.mid(end + 1);
            if (type == "zTXt") {
                value = inflateBlock(value.mid(1));
            } else if (type == "iTXt") {
                // compression flag, compression method, language\0, translated keyword\0, text
                const bool compressed = value.size() > 0 && value[0] == 1;
                const qsizetype language = value.indexOf('\0', 2);
                const qsizetype keyword = language < 0 ? -1 : value.indexOf('\0', language + 1);
                if (keyword < 0)
                    continue;
                value = value.mid(keyword + 1);
                if (compressed)
                    value = inflateBlock(value);
            }
            addPngText(raw, key, decodeUtf8OrLatin1(value));
        }
    }
}

void readJpeg(QIODevice &device, RawMetadata &raw)
{
    QByteArray jumbf;
    qint64 pos = 2;
    while (pos < device.size() && device.seek(pos)) {
        const QByteArray header = device.read(4);
        if (header.size() < 4 || quint8(header[0]) != 0xFF)
            break;
        const quint8 marker = quint8(header[1]);
        if (marker == 0xFF) { // padding
            pos++;
            continue;
        }
        if (marker == 0xDA || marker == 0xD9) // image data starts
            break;
        const int size = qFromBigEndian<quint16>(header.constData() + 2);
        pos += 2 + size;
        if (size < 2 || (marker != 0xE1 && marker != 0xEB && marker != 0xFE))
            continue;

        const QByteArray data = device.read(size - 2);
        static const QByteArray xmpId("http://ns.adobe.com/xap/1.0/\0", 29);
        if (marker == 0xFE)
            add(raw, QStringLiteral("Comment"), decodeUtf8OrLatin1(data));
        else if (marker == 0xEB)
            jumbf += data;
        else if (data.startsWith(xmpId))
            readXmp(data.mid(xmpId.size()), raw);
        else
            readExif(data, raw);
    }
    if (jumbf.contains("c2pa"))
        readC2pa(jumbf, raw);
}

void readWebp(QIODevice &device, RawMetadata &raw)
{
    qint64 pos = 12;
    while (pos < device.size() && device.seek(pos)) {
        const QByteArray header = device.read(8);
        if (header.size() < 8)
            break;
        const qint64 size = qFromLittleEndian<quint32>(header.constData() + 4);
        const QByteArray type = header.left(4);
        pos += 8 + size + (size & 1);
        if (size > maxBlock)
            continue;
        if (type == "EXIF")
            readExif(device.read(size), raw);
        else if (type == "XMP ")
            readXmp(device.read(size), raw);
        else if (type == "C2PA")
            readC2pa(device.read(size), raw);
    }
}

void scanForExif(QIODevice &device, RawMetadata &raw)
{
    // AVIF, HEIF, JPEG XL: rather than walking the box structure, look for a TIFF header
    // followed by a readable directory.
    device.seek(0);
    const QByteArray data = device.read(maxScan);
    for (const QByteArray &header : {QByteArray("II*\0\x08\0\0\0", 8), QByteArray("MM\0*\0\0\0\x08", 8)}) {
        for (qsizetype at = data.indexOf(header); at >= 0; at = data.indexOf(header, at + 1)) {
            const qsizetype before = raw.entries.size();
            if (ExifReader(data.mid(at), raw).read() && raw.entries.size() > before)
                return;
        }
    }
}

}

QString RawMetadata::value(const QString &key) const
{
    for (const TextEntry &e : entries) {
        if (e.key.compare(key, Qt::CaseInsensitive) == 0)
            return e.value;
    }
    return {};
}

bool RawMetadata::contains(const QString &key) const
{
    return !value(key).isEmpty();
}

RawMetadata readImageText(QIODevice &device)
{
    RawMetadata raw;
    device.seek(0);
    const QByteArray magic = device.read(12);

    if (magic.startsWith("\x89PNG\r\n\x1a\n"))
        readPng(device, raw);
    else if (magic.startsWith("\xFF\xD8"))
        readJpeg(device, raw);
    else if (magic.startsWith("RIFF") && magic.endsWith("WEBP"))
        readWebp(device, raw);
    else if (magic.mid(4, 4) == "ftyp" || magic.mid(4, 4) == "JXL " || magic.startsWith(QByteArrayView("II*\0", 4))
             || magic.startsWith(QByteArrayView("MM\0*", 4)))
        scanForExif(device, raw);
    return raw;
}

}
