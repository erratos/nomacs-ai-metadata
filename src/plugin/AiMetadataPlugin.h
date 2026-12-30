// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DkPluginInterface.h"

#include <QPointer>

class AiMetadataPanel;

/// Menu entry "Plugins > AI Metadata": shows or hides the panel.
class AiMetadataPlugin : public QObject, nmc::DkPluginInterface
{
    Q_OBJECT
    Q_INTERFACES(nmc::DkPluginInterface)
    Q_PLUGIN_METADATA(IID "com.nomacs.ImageLounge.AiMetadataPlugin/1.0" FILE "AiMetadataPlugin.json")

public:
    AiMetadataPlugin();
    QImage image() const override;
    QSharedPointer<nmc::DkImageContainer> runPlugin(const QString &runID,
                                                    QSharedPointer<nmc::DkImageContainer> imgC) const override;

private:
    mutable QPointer<AiMetadataPanel> mPanel; // runPlugin() is const; the main window owns the panel
};
