// SPDX-License-Identifier: GPL-3.0-or-later
#include "AiMetadataPlugin.h"

#include "AiMetadataPanel.h"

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

    if (mPanel)
        mPanel->toggle();
    else if (QMainWindow *window = getMainWindow())
        mPanel = new AiMetadataPanel(window);
    return {}; // null: the image was not edited
}
