// SPDX-License-Identifier: GPL-3.0-or-later
// nomacs loads its plugins when its Plugins menu first opens. This small Qt plugin, requested by
// QT_QPA_GENERIC_PLUGINS (see scripts/nomacs.in), makes it do so at startup, so that the panel is in
// the Panels menu from the beginning.
#include <QAction>
#include <QApplication>
#include <QFileInfo>
#include <QGenericPlugin>
#include <QMainWindow>
#include <QMenu>
#include <QThread>
#include <QTimer>

namespace
{

QMenu *pluginsMenu(const QMainWindow *window)
{
    const QString title = QCoreApplication::translate("nmc::DkNoMacs", "Pl&ugins");
    const QList<QMenu *> menus = window->findChildren<QMenu *>();
    for (QMenu *menu : menus) {
        if (menu->title() == title)
            return menu;
        const QList<QAction *> actions = menu->actions();
        for (const QAction *action : actions)
            if (action->objectName().startsWith(QLatin1String("plugin_")))
                return menu;
    }
    return nullptr;
}

class Starter : public QObject
{
public:
    Starter()
    {
        connect(&mTimer, &QTimer::timeout, this, &Starter::check);
        mTimer.start(20);
    }

private:
    void check()
    {
        if (++mTries > 1500) // 30 s: no window, as with --batch
            mTimer.stop();
        if (QThread::currentThread()->loopLevel() < 1)
            return; // nomacs handles events before it is ready
        const QWidgetList windows = QApplication::topLevelWidgets();
        for (const QWidget *widget : windows) {
            const auto *window = qobject_cast<const QMainWindow *>(widget);
            if (!window || !window->isVisible())
                continue;
            mTimer.stop();
            qApp->setProperty("aiMetadataAtStartup", true);
            if (QMenu *menu = pluginsMenu(window))
                QMetaObject::invokeMethod(menu, "aboutToShow");
            return;
        }
    }

    QTimer mTimer;
    int mTries = 0;
};

}

class StarterPlugin : public QGenericPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "Starter.json")

public:
    QObject *create(const QString &, const QString &) override
    {
        // programs started from nomacs inherit the variable
        const QString program = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
        const bool nomacs = program.compare(QLatin1String("nomacs"), Qt::CaseInsensitive) == 0;
        return nomacs ? new Starter : nullptr;
    }
};

#include "Starter.moc"
