// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataPlugin.h"

#include "AiMetadataDock.h"

#include <QThread>

QImage AiMetadataPlugin::image() const
{
    return {};
}

QSharedPointer<nmc::DkImageContainer> AiMetadataPlugin::runPlugin(const QString &,
                                                                  QSharedPointer<nmc::DkImageContainer> imgC) const
{
    if (QThread::currentThread() != qApp->thread())
        return imgC; // batch processing: leave the image as it is

    if (mDock) {
        mDock->setVisible(!mDock->isVisible());
    } else if (QMainWindow *window = getMainWindow()) {
        mDock = new AiMetadataDock(window);
        mDock->attach();
    }
    return {}; // null: the image was not edited
}
