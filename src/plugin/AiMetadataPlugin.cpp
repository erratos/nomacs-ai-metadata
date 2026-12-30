// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataPlugin.h"

#include "AiMetadataPanel.h"

#include <QThread>
#include <QTimer>

AiMetadataPlugin::AiMetadataPlugin()
{
    // Once nomacs has finished loading: adds the entry to the Panels menus
    QTimer::singleShot(0, this, [this] {
        if (QMainWindow *window = getMainWindow(); window && !mPanel)
            mPanel = new AiMetadataPanel(window);
    });
}

QImage AiMetadataPlugin::image() const
{
    return {};
}

QSharedPointer<nmc::DkImageContainer> AiMetadataPlugin::runPlugin(const QString &,
                                                                  QSharedPointer<nmc::DkImageContainer> imgC) const
{
    if (QThread::currentThread() != qApp->thread())
        return imgC; // batch processing: leave the image as it is

    if (mPanel)
        mPanel->toggle();
    return {}; // null: the image was not edited
}
