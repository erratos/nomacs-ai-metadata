// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataPanel.h"

#include "AiMetadataView.h"
#include "Json.h"

#include "DkCentralWidget.h"
#include "DkImageContainer.h"

#include <QAction>
#include <QApplication>
#include <QBackingStore>
#include <QBoxLayout>
#include <QBuffer>
#include <QDockWidget>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>
#include <QWindow>

using aimeta::loc;

namespace
{

QSettings settings()
{
    return QSettings(QStringLiteral("nomacs"), QStringLiteral("AI Metadata"));
}

/// Finds an action of nomacs by its name or, before 3.23.4, which gave them none, by its text.
bool isAction(const QAction *action, const char *name, const char *sourceText)
{
    return action->objectName() == QLatin1String(name) || action->text() == QCoreApplication::translate("QObject", sourceText);
}

}

AiMetadataPanel::AiMetadataPanel(QMainWindow *window)
    : QObject(window)
    , mWindow(window)
    , mView(new AiMetadataView(window))
    , mAction(new QAction(loc("AI Metadata", "Métadonnées IA"), this))
{
    mView->hide();
    mAction->setCheckable(true);
    connect(mAction, &QAction::triggered, this, &AiMetadataPanel::toggle);
    addToMenus();
    // like the native panels, shown again if it was there last time; not when the
    // plugins are loaded later, which would open it unasked
    if (qApp->property("aiMetadataAtStartup").toBool())
        mWanted = settings().value(QStringLiteral("visible"), false).toBool();
    mMaskTimer.setSingleShot(true);
    mMaskTimer.setInterval(150);
    connect(&mMaskTimer, &QTimer::timeout, this, &AiMetadataPanel::updateClickableArea);
    if (window->objectName() == QLatin1String("DkNoMacsFrameless"))
        window->installEventFilter(this);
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
            if (!isAction(action, "panel_toggle_all", "&Hide All Panels"))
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
    settings().setValue(QStringLiteral("visible"), mWanted);
    updateVisibility();
}

/// Next to "File Info" in the menu bar and in the context menu.
void AiMetadataPanel::addToMenus()
{
    const QList<QMenu *> menus = mWindow->findChildren<QMenu *>();
    for (QMenu *menu : menus) {
        const QList<QAction *> actions = menu->actions();
        for (qsizetype i = 0; i < actions.size(); ++i) {
            if (isAction(actions[i], "panel_info", "File &Info")) {
                menu->insertAction(actions.value(i + 1), mAction);
                break;
            }
        }
    }
}

/// The frameless window lets clicks through, except on the panels nomacs knows. It sets this
/// mask 100 ms after it was last painted: ours follows.
void AiMetadataPanel::updateClickableArea()
{
    if (mMaskAgain) {
        mMaskAgain = false;
        mMaskTimer.start();
    }
    QWindow *window = mWindow->windowHandle();
    if (!window || !mView || window->mask().isEmpty())
        return;
    if (window->mask() != mOurMask)
        mNativeMask = window->mask();
    QRegion mask = mNativeMask;
    if (!mDocked && mView->isVisible())
        mask += QRect(mView->mapTo(mWindow, QPoint()), mView->size());
    if (mask == window->mask())
        return;
    mOurMask = mask;
    window->setMask(mask);
    if (mWindow->backingStore())
        mWindow->backingStore()->flush(mWindow->rect()); // same workaround as nomacs for Wayland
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
    mAction->setChecked(mWanted);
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
        if (mWanted && mWindow->isVisible())
            QMetaObject::invokeMethod(this, &AiMetadataPanel::toggle, Qt::QueuedConnection);
    } else if (watched == mWindow && event->type() == QEvent::UpdateRequest) {
        if (mMaskTimer.isActive())
            mMaskAgain = true;
        else
            mMaskTimer.start();
    }
    return QObject::eventFilter(watched, event);
}
