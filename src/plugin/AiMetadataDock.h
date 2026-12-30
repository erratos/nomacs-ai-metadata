// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "GenerationInfo.h"

#include <QDockWidget>
#include <QSharedPointer>

class QMainWindow;
class QPushButton;
class QTextBrowser;

namespace nmc
{
class DkImageContainerT;
}

/// Panel that follows the image shown by nomacs.
class AiMetadataDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit AiMetadataDock(QMainWindow *window);
    ~AiMetadataDock() override;

    void attach(); ///< docks the panel where it was last time and shows the current image

private:
    void setImage(const QSharedPointer<nmc::DkImageContainerT> &image);
    void refresh();
    void render();
    QString generationHtml() const;
    QString rawHtml() const;
    void copy(const QString &text, const QString &what);

    QMainWindow *mWindow;
    QTextBrowser *mView;
    QPushButton *mCopyPrompt;
    QPushButton *mCopyAll;
    QPushButton *mShowRaw;

    QSharedPointer<nmc::DkImageContainerT> mImage;
    bool mStale = false; ///< the image changed while the panel was hidden
    aimeta::RawMetadata mRaw;
    aimeta::GenerationInfo mInfo;
};
