// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataPanel.h"

#include "AiMetadataView.h"
#include "Json.h"

#include "DkCentralWidget.h"
#include "DkImageContainer.h"

#include <QAction>
#include <QBoxLayout>
#include <QBuffer>
#include <QDockWidget>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>

using aimeta::loc;

namespace
{

QSettings settings()
{
    return QSettings(QStringLiteral("nomacs"), QStringLiteral("AI Metadata"));
}

}

AiMetadataPanel::AiMetadataPanel(QMainWindow *window)
    : QObject(window)
    , mWindow(window)
    , mView(new AiMetadataView(window))
{
    mView->hide();
    connect(mView, &AiMetadataView::closeRequested, this, &AiMetadataPanel::toggle);
    connect(mView, &AiMetadataView::dockToggleRequested, this, [this] {
        place(!mDocked);
        settings().setValue(QStringLiteral("docked"), mDocked);
    });

    // "Hide all panels" only knows the panels of nomacs
    const QList<QMenu *> menus = window->findChildren<QMenu *>();
    for (const QMenu *menu : menus) {
        const QList<QAction *> actions = menu->actions();
        for (const QAction *action : actions) {
            if (action->objectName() != QLatin1String("panel_toggle_all"))
                continue;
            mPanelsHidden = action->isChecked();
            connect(action, &QAction::toggled, this, [this](bool hidden) {
                mPanelsHidden = hidden;
                updateVisibility();
            });
            break;
        }
    }

    // The same signals feed the metadata panel of nomacs
    if (auto *central = window->findChild<nmc::DkCentralWidget *>()) {
        connect(central, &nmc::DkCentralWidget::imageUpdatedSignal, this, &AiMetadataPanel::setImage);
        connect(central, &nmc::DkCentralWidget::thumbViewLoadedSignal, this, [this] {
            setImage({});
        });
        mImage = central->getCurrentImage();
    }
    place(settings().value(QStringLiteral("docked"), false).toBool());
}

AiMetadataPanel::~AiMetadataPanel()
{
    saveWidth();
}

void AiMetadataPanel::toggle()
{
    mWanted = !mWanted;
    updateVisibility();
}

/// The right column of the panels over the image, found from "File Info" at its bottom.
bool AiMetadataPanel::findOverlayPlace()
{
    if (mColumn && mHud && mFileInfo)
        return true;
    mFileInfo = mWindow->findChild<QWidget *>(QStringLiteral("DkFileInfoLabel"));
    QWidget *cell = mFileInfo ? mFileInfo->parentWidget() : nullptr;
    QWidget *column = cell ? cell->parentWidget() : nullptr;
    mHud = column ? column->parentWidget() : nullptr;
    mColumn = column ? qobject_cast<QBoxLayout *>(column->layout()) : nullptr;
    mRow = mColumn ? mColumn->indexOf(cell) : -1;
    if (!mHud || mRow < 0) {
        mColumn = nullptr;
        return false;
    }
    // a long prompt takes the free height, not that of the thumbnails
    column->setSizePolicy(column->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
    mHud->installEventFilter(this);
    return true;
}

void AiMetadataPanel::place(bool docked)
{
    docked = docked || !findOverlayPlace();
    mDocked = docked;
    if (docked) {
        if (!mDock) {
            mDock = new QDockWidget(loc("AI Metadata", "Métadonnées IA"), mWindow);
            mDock->setObjectName(QStringLiteral("AiMetadataDock"));
            mDock->installEventFilter(this);
            const auto area = static_cast<Qt::DockWidgetArea>(
                settings().value(QStringLiteral("area"), int(Qt::RightDockWidgetArea)).toInt());
            const bool known = area == Qt::LeftDockWidgetArea || area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea;
            mWindow->addDockWidget(known ? area : Qt::RightDockWidgetArea, mDock);
            connect(mDock, &QDockWidget::dockLocationChanged, this, [](Qt::DockWidgetArea newArea) {
                if (newArea != Qt::NoDockWidgetArea)
                    settings().setValue(QStringLiteral("area"), int(newArea));
            });
        }
        if (mColumn)
            mColumn->removeWidget(mView);
        mView->setOverlay(false);
        mDock->setWidget(mView);
        mView->show();
        mDock->show();
        mWindow->resizeDocks({mDock}, {qBound(200, settings().value(QStringLiteral("width"), 360).toInt(), 1200)}, Qt::Horizontal);
    } else {
        if (mDock) {
            saveWidth();
            mDock->setWidget(nullptr);
            mDock->hide();
        }
        mColumn->insertWidget(mRow, mView, 0, Qt::AlignRight);
        mView->setOverlay(true, mHud->size());
    }
    updateVisibility();
}

void AiMetadataPanel::updateVisibility()
{
    const bool visible = mWanted && !mPanelsHidden;
    if (mDocked) {
        mDock->setVisible(visible);
    } else {
        // nomacs applies its theme as a style sheet: the native panel gives the resulting colours
        mFileInfo->ensurePolished();
        const QColor background = mFileInfo->palette().color(QPalette::Window);
        mView->setHudColors(background.alpha() < 255 ? background : QColor(0, 0, 0, 170),
                            mFileInfo->palette().color(QPalette::WindowText));
        mView->setVisible(visible && mImage);
    }
    if (visible && mStale)
        refresh();
}

void AiMetadataPanel::setImage(const QSharedPointer<nmc::DkImageContainerT> &image)
{
    mImage = image;
    mStale = true;
    updateVisibility();
}

void AiMetadataPanel::refresh()
{
    mStale = false;
    aimeta::RawMetadata raw;
    aimeta::GenerationInfo info;
    if (mImage) {
        const QString path = mImage->filePath();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            raw = aimeta::readImageText(file);
        } else if (const auto bytes = mImage->nmc::DkImageContainer::getFileBuffer(); bytes && !bytes->isEmpty()) {
            QBuffer buffer(bytes.data()); // image inside an archive
            buffer.open(QIODevice::ReadOnly);
            raw = aimeta::readImageText(buffer);
        }
        info = aimeta::interpret(raw, QFileInfo(path).fileName());
    }
    mView->setData(raw, info);
}

void AiMetadataPanel::saveWidth() const
{
    if (mDocked && mDock && mDock->isVisible() && !mDock->isFloating())
        settings().setValue(QStringLiteral("width"), mDock->width());
}

bool AiMetadataPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == mHud && event->type() == QEvent::Resize) {
        // later: a size hint that changes while the layout is being applied is ignored
        QMetaObject::invokeMethod(this, [this] {
            if (!mDocked && mView && mHud)
                mView->setOverlay(true, mHud->size());
        }, Qt::QueuedConnection);
    } else if (watched == mDock && event->type() == QEvent::Close) {
        saveWidth();
        mWanted = false;
    }
    return QObject::eventFilter(watched, event);
}
