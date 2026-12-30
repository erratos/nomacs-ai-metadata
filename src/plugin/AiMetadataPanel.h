// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QRegion>
#include <QSharedPointer>
#include <QTimer>

class AiMetadataView;
class QAction;
class QBoxLayout;
class QDockWidget;
class QMainWindow;

namespace nmc
{
class DkImageContainerT;
}

/// Follows the image shown by nomacs, and places the view either over it, above
/// the "File Info" panel, or in a side panel.
class AiMetadataPanel : public QObject
{
    Q_OBJECT

public:
    explicit AiMetadataPanel(QMainWindow *window);
    ~AiMetadataPanel() override;

    void toggle(); ///< remembered for the next start

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void addToMenus();
    void updateClickableArea();
    bool findOverlayPlace();
    void place(bool docked);
    void updateVisibility();
    void setImage(const QSharedPointer<nmc::DkImageContainerT> &image);
    void refresh();
    void saveWidth() const;

    QMainWindow *mWindow;
    QPointer<AiMetadataView> mView;
    QPointer<QDockWidget> mDock;
    QPointer<QWidget> mFileInfo; ///< the native panel, model for the colours
    QPointer<QWidget> mHud; ///< area of the panels over the image
    QBoxLayout *mColumn = nullptr; ///< right column of that area
    int mRow = 0; ///< place of the view in the column

    QAction *mAction; ///< entry of the Panels menus
    QTimer mMaskTimer;
    bool mMaskAgain = false;
    QRegion mNativeMask; ///< as nomacs set it
    QRegion mOurMask; ///< with the view added

    bool mWanted = false;
    bool mPanelsHidden = false; ///< "Hide all panels" of nomacs
    bool mDocked = false;
    bool mStale = true; ///< the image changed while the view was hidden
    QSharedPointer<nmc::DkImageContainerT> mImage;
};
