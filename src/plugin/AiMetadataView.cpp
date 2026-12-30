// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataView.h"

#include "Json.h"

#include <QClipboard>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextLayout>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>
#include <memory>

using aimeta::loc;

namespace
{

constexpr int margin = 10;
constexpr int promptLines = 4;
constexpr int secondaryLines = 2; // negative prompt, prompts of the other passes

QString html(const QString &text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>"));
}

QString paragraph(const QString &text)
{
    return QStringLiteral("<p style='margin:0'>") + html(text) + QStringLiteral("</p>");
}

QColor mix(const QColor &a, const QColor &b, double part)
{
    return QColor::fromRgbF(float(a.redF() * (1 - part) + b.redF() * part),
                            float(a.greenF() * (1 - part) + b.greenF() * part),
                            float(a.blueF() * (1 - part) + b.blueF() * part));
}

/// Icons drawn in the text colour, so that they suit every theme.
QIcon icon(const char *name, const QColor &color)
{
    QPixmap pixmap(48, 48);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QByteArrayView n(name);
    if (n == "copy") {
        p.drawRoundedRect(QRectF(16, 16, 24, 26), 3, 3);
        p.drawPolyline(QPolygonF({{10, 32}, {8, 32}, {8, 7}, {31, 7}, {31, 9}}));
    } else if (n == "raw") {
        p.drawPolyline(QPolygonF({{16, 12}, {5, 24}, {16, 36}}));
        p.drawPolyline(QPolygonF({{32, 12}, {43, 24}, {32, 36}}));
        p.drawLine(QPointF(27, 9), QPointF(21, 39));
    } else if (n == "dock" || n == "float") {
        p.drawRoundedRect(QRectF(5, 8, 38, 32), 3, 3);
        p.setBrush(color);
        p.drawRect(n == "dock" ? QRectF(30, 10, 11, 28) : QRectF(25, 24, 13, 11));
    } else {
        p.drawLine(QPointF(12, 12), QPointF(36, 36));
        p.drawLine(QPointF(36, 12), QPointF(12, 36));
    }
    return QIcon(pixmap);
}

}

AiMetadataView::AiMetadataView(QWidget *parent)
    : QWidget(parent)
    , mTool(new QLabel(this))
    , mText(new QTextBrowser(this))
{
    setObjectName(QStringLiteral("AiMetadataView"));
    setCursor(Qt::ArrowCursor);
    mTool->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    auto *header = new QHBoxLayout;
    header->setSpacing(2);
    header->addWidget(mTool, 1);
    const auto button = [&](const QString &tip) {
        auto *b = new QToolButton(this);
        b->setAutoRaise(true);
        b->setIconSize({16, 16});
        b->setFixedSize(24, 24);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus); // the arrow keys must keep changing the image
        header->addWidget(b);
        return b;
    };
    mCopy = button(loc("Copy all", "Tout copier"));
    mRaw = button(loc("Metadata as stored in the file", "Métadonnées telles qu'elles sont dans le fichier"));
    mRaw->setCheckable(true);
    mDock = button({});
    mClose = button(loc("Close", "Fermer"));

    mText->setOpenLinks(false);
    mText->setFrameShape(QFrame::NoFrame);
    mText->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    mText->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    mText->document()->setDocumentMargin(0);
    mText->setMinimumSize(0, 0);
    mText->setFocusPolicy(Qt::NoFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(margin, 6, margin, margin);
    layout->setSpacing(4);
    layout->addLayout(header);
    layout->addWidget(mText, 1);

    connect(mCopy, &QToolButton::clicked, this, [this] {
        copy(mInfo.toPlainText(), loc("Copied", "Copié"));
    });
    connect(mRaw, &QToolButton::toggled, this, [this] {
        render();
        mText->verticalScrollBar()->setValue(0);
    });
    connect(mDock, &QToolButton::clicked, this, &AiMetadataView::dockToggleRequested);
    connect(mClose, &QToolButton::clicked, this, &AiMetadataView::closeRequested);
    connect(mText, &QTextBrowser::anchorClicked, this, &AiMetadataView::follow);
}

void AiMetadataView::setData(const aimeta::RawMetadata &raw, const aimeta::GenerationInfo &info)
{
    mData = raw;
    mInfo = info;
    render();
    mText->verticalScrollBar()->setValue(0);
}

void AiMetadataView::setOverlay(bool overlay, const QSize &room)
{
    mOverlay = overlay;
    mRoom = room;
    setSizePolicy(overlay ? QSizePolicy::Maximum : QSizePolicy::Preferred,
                  overlay ? QSizePolicy::Maximum : QSizePolicy::Preferred);
    mClose->setVisible(overlay); // the side panel has its own
    mDock->setToolTip(overlay ? loc("Move to a side panel", "Placer dans un volet latéral")
                              : loc("Show over the image", "Afficher sur l'image"));
    applyColors();
    render();
}

void AiMetadataView::setHudColors(const QColor &background, const QColor &text)
{
    mHudBackground = background;
    mHudText = text;
    if (mOverlay)
        applyColors();
}

void AiMetadataView::applyColors()
{
    const QColor text = mOverlay ? mHudText : palette().color(QPalette::WindowText);
    const QColor base = mOverlay ? QColor(Qt::black) : palette().color(QPalette::Window);
    mStyle.text = text.name();
    mStyle.dim = mix(text, base, 0.25).name();

    const QString css = QStringLiteral("background:transparent;border:none;padding:0;color:");
    mText->setStyleSheet(QStringLiteral("QTextBrowser{") + css + mStyle.text + QStringLiteral("}"));
    mText->viewport()->setAutoFillBackground(false);
    mTool->setStyleSheet(QStringLiteral("QLabel{") + css + mStyle.dim + QStringLiteral("}"));

    mCopy->setIcon(icon("copy", text));
    mRaw->setIcon(icon("raw", text));
    mDock->setIcon(icon(mOverlay ? "dock" : "float", text));
    mClose->setIcon(icon("close", text));
}

int AiMetadataView::textWidth() const
{
    return (mOverlay ? sizeHint().width() : width()) - 2 * margin;
}

QSize AiMetadataView::sizeHint() const
{
    if (!mOverlay)
        return {360, 400};
    const int width = qMin(qBound(300, mRoom.width() * 26 / 100, 440), qMax(180, mRoom.width() - 40));
    const QMargins m = layout()->contentsMargins();
    return {width, m.top() + mCopy->height() + layout()->spacing() + mContentHeight + m.bottom()};
}

QSize AiMetadataView::minimumSizeHint() const
{
    return {180, 60};
}

void AiMetadataView::render()
{
    if (mRendering)
        return;
    mRendering = true;
    const bool hasRaw = !mData.entries.isEmpty();
    mCopy->setEnabled(mInfo.hasGeneration());
    mRaw->setEnabled(hasRaw);
    mTool->setText(mInfo.tool.isEmpty() ? loc("AI metadata", "Métadonnées IA") : mInfo.tool);

    mRenderedWidth = textWidth();
    const int scroll = mText->verticalScrollBar()->value();
    const bool raw = mRaw->isChecked() && hasRaw;
    mText->setHtml(raw ? rawHtml() : generationHtml());
    if (raw) {
        mContentHeight = mRoom.height(); // long, and slow to measure: takes the free height
    } else if (mOverlay) {
        // measured on a copy: the browser manages the width of its own document
        const std::unique_ptr<QTextDocument> copy(mText->document()->clone());
        copy->setDefaultFont(mText->font());
        copy->setTextWidth(mRenderedWidth);
        mContentHeight = int(std::ceil(copy->size().height())) + 1;
    }
    updateScrollBar();
    mText->verticalScrollBar()->setValue(scroll);
    updateGeometry();
    update();
    mRendering = false;
}

/// A scroll bar takes width, which makes the text taller: none unless it is needed.
void AiMetadataView::updateScrollBar()
{
    const bool fits = mOverlay && height() >= sizeHint().height();
    mText->setVerticalScrollBarPolicy(fits ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
}

QString AiMetadataView::heading(const QString &title, const QString &links) const
{
    return QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0' style='margin-top:8px'><tr><td style='color:")
        + mStyle.dim + QStringLiteral("'>") + html(title) + QStringLiteral("</td><td align='right'>") + links
        + QStringLiteral("</td></tr></table>");
}

QString AiMetadataView::shorten(const QString &text, int lines) const
{
    // Joined lines: a structured prompt would otherwise waste the few lines there are
    const QString joined = text.simplified();
    mText->ensurePolished();
    QTextLayout layout(joined, mText->font());
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int end = 0;
    bool more = false;
    for (int i = 0;; ++i) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        if (i == lines) {
            more = true;
            break;
        }
        line.setLineWidth(mRenderedWidth);
        end = line.textStart() + line.textLength();
    }
    layout.endLayout();
    if (!more && text.count(QLatin1Char('\n')) < lines)
        return {}; // fits as it is
    if (!more)
        return joined;
    // whole words, with room for the ellipsis
    const qsizetype space = joined.lastIndexOf(QLatin1Char(' '), qMax(1, end - 3));
    return joined.left(space > end / 2 ? space : qMax(1, end - 3)) + QStringLiteral("…");
}

QString AiMetadataView::longText(const QString &title, const QString &text, int lines, const QString &links)
{
    const QString cut = shorten(text, lines);
    QString all = links;
    if (!cut.isNull()) {
        if (!all.isEmpty())
            all += QStringLiteral("&nbsp;&nbsp;&nbsp;");
        all += QStringLiteral("<a href='#more' style='color:") + mStyle.text + QStringLiteral("'>")
            + (mExpanded ? loc("Show less", "Réduire") : loc("Show all", "Tout afficher")) + QStringLiteral("</a>");
    }
    return heading(title, all) + paragraph(cut.isNull() || mExpanded ? text : cut);
}

QString AiMetadataView::flow(const QList<aimeta::Param> &params) const
{
    QStringList items;
    for (const aimeta::Param &p : params)
        items += QStringLiteral("<span style='color:") + mStyle.dim + QStringLiteral("'>")
            + html(p.name).replace(QLatin1Char(' '), QLatin1String("&nbsp;")) + QStringLiteral("</span>&nbsp;") + html(p.value);
    return QStringLiteral("<p style='margin:0'>")
        + items.join(QStringLiteral("&nbsp;&nbsp; ")) + QStringLiteral("</p>");
}

QString AiMetadataView::generationHtml()
{
    if (!mInfo.hasGeneration() && mInfo.notes.isEmpty())
        return paragraph(loc("No generation data in this image.", "Aucune donnée de génération dans cette image."));

    QString out;
    if (!mInfo.model.isEmpty())
        out += QStringLiteral("<p style='margin:0'><b>") + html(mInfo.model) + QStringLiteral("</b></p>");
    for (const aimeta::Lora &l : mInfo.loras) {
        out += QStringLiteral("<p style='margin:0'><span style='color:") + mStyle.dim + QStringLiteral("'>LoRA</span>&nbsp;") + html(l.name);
        if (!l.weight.isEmpty())
            out += QStringLiteral(" <span style='color:") + mStyle.dim + QStringLiteral("'>×") + html(l.weight) + QStringLiteral("</span>");
        out += QStringLiteral("</p>");
    }
    if (!mInfo.prompt.isEmpty())
        out += longText(QStringLiteral("Prompt"),
                        mInfo.prompt,
                        promptLines,
                        QStringLiteral("<a href='#copy' style='color:") + mStyle.text + QStringLiteral("'>") + loc("Copy", "Copier")
                            + QStringLiteral("</a>"));
    for (const QString &note : mInfo.notes)
        out += QStringLiteral("<p style='margin:4px 0 0 0;color:") + mStyle.dim + QStringLiteral("'><i>ⓘ ") + html(note)
            + QStringLiteral("</i></p>");
    if (!mInfo.negativePrompt.isEmpty())
        out += longText(loc("Negative prompt", "Prompt négatif"), mInfo.negativePrompt, secondaryLines);
    if (!mInfo.params.isEmpty())
        out += heading(loc("Settings", "Réglages")) + flow(mInfo.params);
    for (const aimeta::Pass &pass : mInfo.otherPasses) {
        const QString title = loc("Other pass: ", "Autre passe : ") + pass.title;
        out += pass.prompt.isEmpty() ? heading(title) : longText(title, pass.prompt, secondaryLines);
        out += flow(pass.params);
    }
    return out;
}

QString AiMetadataView::rawHtml() const
{
    constexpr qsizetype limit = 200000; // some workflows weigh several megabytes
    QString out;
    for (const aimeta::TextEntry &e : mData.entries) {
        out += heading(e.key) + paragraph(e.value.left(limit));
        if (e.value.size() > limit)
            out += paragraph(QStringLiteral("…"));
    }
    return out;
}

void AiMetadataView::follow(const QUrl &link)
{
    if (link.fragment() == QLatin1String("copy")) {
        copy(mInfo.prompt, loc("Prompt copied", "Prompt copié"));
    } else {
        mExpanded = !mExpanded;
        // not from the click itself: the document is still handling it
        QMetaObject::invokeMethod(this, &AiMetadataView::render, Qt::QueuedConnection);
    }
}

void AiMetadataView::copy(const QString &text, const QString &what)
{
    QGuiApplication::clipboard()->setText(text);
    QToolTip::showText(QCursor::pos(), what, this);
}

void AiMetadataView::paintEvent(QPaintEvent *)
{
    if (mOverlay)
        QPainter(this).fillRect(rect(), mHudBackground);
}

void AiMetadataView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateScrollBar();
    if (!mOverlay && textWidth() != mRenderedWidth)
        render();
}

void AiMetadataView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && !mOverlay && !mRendering) {
        applyColors();
        render();
    }
}

void AiMetadataView::mousePressEvent(QMouseEvent *event)
{
    event->accept();
}

void AiMetadataView::mouseReleaseEvent(QMouseEvent *event)
{
    event->accept();
}

void AiMetadataView::mouseDoubleClickEvent(QMouseEvent *event)
{
    event->accept();
}

void AiMetadataView::wheelEvent(QWheelEvent *event)
{
    event->accept();
}
