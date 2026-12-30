// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataDock.h"

#include "Json.h"

#include "DkCentralWidget.h"
#include "DkImageContainer.h"

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTextBrowser>
#include <QToolTip>
#include <QVBoxLayout>

using aimeta::loc;

namespace
{

QSettings settings()
{
    return QSettings(QStringLiteral("nomacs"), QStringLiteral("AI Metadata"));
}

QString html(const QString &text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>"));
}

QString heading(const QString &title)
{
    return QStringLiteral("<p style='margin:12px 0 2px 0'><b>") + html(title) + QStringLiteral("</b></p>");
}

QString paragraph(const QString &text)
{
    return QStringLiteral("<p style='margin:0'>") + html(text) + QStringLiteral("</p>");
}

QString table(const QList<aimeta::Param> &params)
{
    QString out = QStringLiteral("<table cellspacing='0' cellpadding='2'>");
    for (const aimeta::Param &p : params)
        out += QStringLiteral("<tr><td style='padding-right:10px'><i>") + html(p.name) + QStringLiteral("</i></td><td>")
            + html(p.value) + QStringLiteral("</td></tr>");
    return out + QStringLiteral("</table>");
}

}

AiMetadataDock::AiMetadataDock(QMainWindow *window)
    : QDockWidget(loc("AI Metadata", "Métadonnées IA"), window)
    , mWindow(window)
{
    setObjectName(QStringLiteral("AiMetadataDock"));

    auto *content = new QWidget(this);
    mView = new QTextBrowser(content);
    mView->setOpenLinks(false);
    mView->setFrameShape(QFrame::NoFrame);

    mCopyPrompt = new QPushButton(loc("Copy prompt", "Copier le prompt"), content);
    mCopyAll = new QPushButton(loc("Copy all", "Tout copier"), content);
    mShowRaw = new QPushButton(loc("Raw", "Brut"), content);
    mShowRaw->setToolTip(loc("Show the metadata as stored in the file", "Afficher les métadonnées telles qu'elles sont dans le fichier"));
    mShowRaw->setCheckable(true);
    // nomacs is driven by the keyboard: arrows must keep changing the image after a click here
    for (QPushButton *button : {mCopyPrompt, mCopyAll, mShowRaw})
        button->setFocusPolicy(Qt::NoFocus);
    mView->setFocusPolicy(Qt::ClickFocus);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(mCopyPrompt);
    buttons->addWidget(mCopyAll);
    buttons->addWidget(mShowRaw);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->addWidget(mView);
    layout->addLayout(buttons);
    setWidget(content);

    connect(mCopyPrompt, &QPushButton::clicked, this, [this] {
        copy(mInfo.prompt, loc("Prompt copied", "Prompt copié"));
    });
    connect(mCopyAll, &QPushButton::clicked, this, [this] {
        copy(mInfo.toPlainText(), loc("Copied", "Copié"));
    });
    connect(mShowRaw, &QPushButton::toggled, this, &AiMetadataDock::render);
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible && mStale)
            refresh();
    });
}

AiMetadataDock::~AiMetadataDock()
{
    QSettings s = settings();
    s.setValue(QStringLiteral("width"), width());
}

void AiMetadataDock::attach()
{
    QSettings s = settings();
    const auto area = static_cast<Qt::DockWidgetArea>(s.value(QStringLiteral("area"), int(Qt::RightDockWidgetArea)).toInt());
    mWindow->addDockWidget(area == Qt::LeftDockWidgetArea || area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea
                               ? area
                               : Qt::RightDockWidgetArea,
                           this);
    mWindow->resizeDocks({this}, {qBound(200, s.value(QStringLiteral("width"), 360).toInt(), 1200)}, Qt::Horizontal);
    connect(this, &QDockWidget::dockLocationChanged, this, [](Qt::DockWidgetArea newArea) {
        if (newArea != Qt::NoDockWidgetArea)
            settings().setValue(QStringLiteral("area"), int(newArea));
    });

    // The same signals feed the metadata panel of nomacs
    if (auto *central = mWindow->findChild<nmc::DkCentralWidget *>()) {
        connect(central, &nmc::DkCentralWidget::imageUpdatedSignal, this, &AiMetadataDock::setImage);
        connect(central, &nmc::DkCentralWidget::thumbViewLoadedSignal, this, [this] {
            setImage({});
        });
        setImage(central->getCurrentImage());
    }
    show();
}

void AiMetadataDock::setImage(const QSharedPointer<nmc::DkImageContainerT> &image)
{
    mImage = image;
    if (isVisible())
        refresh();
    else
        mStale = true;
}

void AiMetadataDock::refresh()
{
    mStale = false;
    mRaw = {};
    mInfo = {};
    if (mImage) {
        const QString path = mImage->filePath();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            mRaw = aimeta::readImageText(file);
        } else if (const auto bytes = mImage->nmc::DkImageContainer::getFileBuffer(); bytes && !bytes->isEmpty()) {
            QBuffer buffer(bytes.data()); // image inside an archive
            buffer.open(QIODevice::ReadOnly);
            mRaw = aimeta::readImageText(buffer);
        }
        mInfo = aimeta::interpret(mRaw, QFileInfo(path).fileName());
    }
    render();
}

void AiMetadataDock::render()
{
    mCopyPrompt->setEnabled(!mInfo.prompt.isEmpty());
    mCopyAll->setEnabled(mInfo.hasGeneration());
    mShowRaw->setEnabled(!mRaw.entries.isEmpty());
    mView->setHtml(mShowRaw->isChecked() && !mRaw.entries.isEmpty() ? rawHtml() : generationHtml());
    mView->verticalScrollBar()->setValue(0);
}

QString AiMetadataDock::generationHtml() const
{
    if (!mImage)
        return paragraph(loc("No image.", "Aucune image."));

    QString out;
    if (!mInfo.tool.isEmpty())
        out += QStringLiteral("<p style='margin:0'><i>") + html(mInfo.tool) + QStringLiteral("</i></p>");
    if (!mInfo.hasGeneration() && mInfo.notes.isEmpty())
        return out + paragraph(loc("No generation data in this image.", "Aucune donnée de génération dans cette image."));

    if (!mInfo.model.isEmpty())
        out += heading(loc("Model", "Modèle")) + paragraph(mInfo.model);
    if (!mInfo.loras.isEmpty()) {
        out += heading(QStringLiteral("LoRA"));
        for (const aimeta::Lora &l : mInfo.loras)
            out += paragraph(l.weight.isEmpty() ? l.name : l.name + QStringLiteral("  ×") + l.weight);
    }
    if (!mInfo.prompt.isEmpty())
        out += heading(QStringLiteral("Prompt")) + paragraph(mInfo.prompt);
    for (const QString &note : mInfo.notes)
        out += QStringLiteral("<p style='margin:6px 0 0 0'><i>ⓘ ") + html(note) + QStringLiteral("</i></p>");
    if (!mInfo.negativePrompt.isEmpty())
        out += heading(loc("Negative prompt", "Prompt négatif")) + paragraph(mInfo.negativePrompt);
    if (!mInfo.params.isEmpty())
        out += heading(loc("Settings", "Réglages")) + table(mInfo.params);
    for (const aimeta::Pass &pass : mInfo.otherPasses) {
        out += heading(loc("Other pass: ", "Autre passe : ") + pass.title);
        if (!pass.prompt.isEmpty())
            out += paragraph(pass.prompt);
        out += table(pass.params);
    }
    return out;
}

QString AiMetadataDock::rawHtml() const
{
    constexpr qsizetype limit = 200000; // some workflows weigh several megabytes
    QString out;
    for (const aimeta::TextEntry &e : mRaw.entries) {
        out += heading(e.key) + paragraph(e.value.left(limit));
        if (e.value.size() > limit)
            out += paragraph(QStringLiteral("…"));
    }
    return out;
}

void AiMetadataDock::copy(const QString &text, const QString &what)
{
    QGuiApplication::clipboard()->setText(text);
    QToolTip::showText(QCursor::pos(), what, this);
}
