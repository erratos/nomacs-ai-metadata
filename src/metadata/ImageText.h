// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIODevice>
#include <QList>
#include <QString>

namespace aimeta
{

struct TextEntry {
    QString key;
    QString value;
};

/// Every piece of text embedded in an image file, before any interpretation.
struct RawMetadata {
    QList<TextEntry> entries;
    bool hasC2pa = false; ///< a C2PA manifest ("Content Credentials") is present
    QString c2paIssuer; ///< well-known generator named in that manifest, if any (not verified)

    QString value(const QString &key) const; ///< case-insensitive; empty if missing
    bool contains(const QString &key) const;
};

/// Reads the text of PNG, JPEG, WebP, and (EXIF only) AVIF/HEIF/JXL/TIFF files.
/// The type is recognised from the content: previews named .jpeg are often PNG files.
RawMetadata readImageText(QIODevice &device);

}
