// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "GenerationInfo.h"

#include <QWidget>

class QLabel;
class QTextBrowser;
class QToolButton;
class QUrl;

/// Shows the generation data of one image, over the image or in a side panel.
/// Long prompts are cut to a few lines until the user asks for the rest.
class AiMetadataView : public QWidget
{
    Q_OBJECT

public:
    explicit AiMetadataView(QWidget *parent = nullptr);

    void setData(const aimeta::RawMetadata &raw, const aimeta::GenerationInfo &info);

    /// Over the image: own background and colours, size that follows the content.
    /// @param room the area of the image, the panel takes a part of it
    void setOverlay(bool overlay, const QSize &room = {});
    void setHudColors(const QColor &background, const QColor &text);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void closeRequested();
    void dockToggleRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    // what happens over the panel must not reach the image below
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct Style {
        QString text, dim;
    };

    void applyColors();
    void render();
    int textWidth() const;
    void updateScrollBar();
    QString generationHtml();
    QString rawHtml() const;
    QString heading(const QString &title, const QString &links = {}) const;
    QString longText(const QString &title, const QString &text, int lines, const QString &links = {});
    QString shorten(const QString &text, int lines) const; ///< null when the text already fits
    QString flow(const QList<aimeta::Param> &params) const;
    void follow(const QUrl &link);
    void copy(const QString &text, const QString &what);

    QLabel *mTool;
    QToolButton *mCopy;
    QToolButton *mRaw;
    QToolButton *mDock;
    QToolButton *mClose;
    QTextBrowser *mText;

    bool mOverlay = false;
    bool mExpanded = false;
    bool mRendering = false;
    QSize mRoom;
    int mContentHeight = 0;
    int mRenderedWidth = -1;
    QColor mHudBackground;
    QColor mHudText;
    Style mStyle;
    aimeta::RawMetadata mData;
    aimeta::GenerationInfo mInfo;
};
