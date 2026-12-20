#include "Fonts.h"
#include "cli.h"
#include "penmanager.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml/qqmlextensionplugin.h>

using namespace Qt::StringLiterals;

Q_IMPORT_QML_PLUGIN(IgittStylePlugin)

namespace {

struct WindowOptions
{
    QString pen;
    QString grab; // a screenshot of the window, then quit
    int page = 0;
};

// What the window takes: nothing, or only --pen FOLDER, --page NUMBER and
// --grab PNG. Anything else is for the command line.
std::optional<WindowOptions> windowOptions(int argc, char *argv[])
{
    WindowOptions options;
    for (int i = 1; i < argc; i += 2) {
        const QByteArrayView name(argv[i]);
        if (i + 1 >= argc)
            return std::nullopt;
        const QString value = QString::fromLocal8Bit(argv[i + 1]);
        if (name == "--pen")
            options.pen = value;
        else if (name == "--page")
            options.page = value.toInt();
        else if (name == "--grab")
            options.grab = value;
        else
            return std::nullopt;
    }
    return options;
}

int runWindow(int argc, char *argv[], const WindowOptions &options)
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(u"Bookii"_s);
    QGuiApplication::setApplicationName(u"Bookii"_s);
    QGuiApplication::setApplicationVersion(QStringLiteral(PROJECT_VERSION_STRING));
    QGuiApplication::setDesktopFileName(u"bookii"_s);
    QGuiApplication::setWindowIcon(QIcon(u":/qt/qml/Bookii/logo/bookii.svg"_s));

    // igitt's style and themes; what it leaves out comes from Basic
    QQuickStyle::setStyle(u"IgittStyle"_s);
    QQuickStyle::setFallbackStyle(u"Basic"_s);
    Fonts::registerBundled();
    PenManager::setFixedRoot(options.pen);

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.setInitialProperties({{u"page"_s, options.page}});
    engine.loadFromModule("Bookii", "Main");

    if (!options.grab.isEmpty()) {
        QTimer::singleShot(3000, &app, [&engine, &options] {
            const auto roots = engine.rootObjects();
            auto *window = roots.isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(roots.first());
            QCoreApplication::exit(window && window->grabWindow().save(options.grab) ? 0 : 1);
        });
    }
    return QGuiApplication::exec();
}

} // namespace

int main(int argc, char *argv[])
{
    if (const auto options = windowOptions(argc, argv))
        return runWindow(argc, argv, *options);
    QCoreApplication app(argc, argv);
    QTextStream out(stdout), err(stderr);
    return runCli(QCoreApplication::arguments().mid(1), out, err);
}
