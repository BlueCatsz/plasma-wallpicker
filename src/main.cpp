#include "ThemeSync.h"
#include "WallpaperController.h"

#include <LayerShellQt/Window>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QStandardPaths>

#include <QByteArrayView>
#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <sys/file.h>
#include <unistd.h>

namespace {

bool isHeadlessCli(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView arg(argv[i]);
        if (arg == "-h" || arg == "--help" || arg == "--help-all"
            || arg == "-v" || arg == "--version"
            || arg == "--benchmark"
            || arg == "--apply-image" || arg.startsWith("--apply-image=")) {
            return true;
        }
    }
    return false;
}

} // namespace

int main(int argc, char *argv[]) {
    std::unique_ptr<QCoreApplication> app = isHeadlessCli(argc, argv)
        ? std::make_unique<QCoreApplication>(argc, argv)
        : std::make_unique<QGuiApplication>(argc, argv);
    app->setApplicationName(QStringLiteral("plasma-wallpicker"));
    app->setApplicationVersion(QStringLiteral("1.0.0"));
    if (auto *guiApp = qobject_cast<QGuiApplication *>(app.get())) {
        guiApp->setDesktopFileName(QStringLiteral("plasma-wallpicker"));
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Floating horizontal accordion wallpaper carousel for KDE Plasma 6"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption benchmarkOpt(QStringLiteral("benchmark"), QStringLiteral("Measure cached wallpaper index load time and exit."));
    QCommandLineOption applyImageOpt(QStringLiteral("apply-image"), QStringLiteral("Run the C++ K-Means colorway sync on <image> and exit."), QStringLiteral("image"));
    parser.addOption(benchmarkOpt);
    parser.addOption(applyImageOpt);
    parser.process(*app);

    if (parser.isSet(applyImageOpt)) {
        const QString imgPath = parser.value(applyImageOpt);
        QElapsedTimer timer;
        timer.start();
        if (!ThemeSync::applyFromImage(imgPath, true)) {
            std::fprintf(stderr, "Failed to load image for ThemeSync: %s\n", imgPath.toUtf8().constData());
            return 1;
        }
        std::printf("Native K-Means ThemeSync completed in %.2f ms\n", timer.nsecsElapsed() / 1e6);
        return 0;
    }

    if (parser.isSet(benchmarkOpt)) {
        QElapsedTimer timer;
        timer.start();
        WallpaperController controller;
        std::printf("Indexed %d wallpapers (cached) in %.2f ms\n",
                    controller.wallpaperCount(),
                    timer.nsecsElapsed() / 1e6);
        return 0;
    }

    QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtimeDir.isEmpty())
        runtimeDir = QDir::tempPath();
    const QByteArray lockPath = (runtimeDir + QStringLiteral("/plasma-wallpicker.lock")).toUtf8();

    const int lockFd = ::open(lockPath.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lockFd < 0 || ::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (lockFd >= 0)
            ::close(lockFd);
        return 0;
    }

    WallpaperController controller;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    engine.loadFromModule(QStringLiteral("PlasmaWallpicker"), QStringLiteral("Main"));

    if (engine.rootObjects().isEmpty()) {
        ::close(lockFd);
        return 1;
    }

    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first())) {
        if (auto *layerWin = LayerShellQt::Window::get(window)) {
            layerWin->setWantsToBeOnActiveScreen(true);
            layerWin->setLayer(LayerShellQt::Window::LayerOverlay);
            layerWin->setAnchors(LayerShellQt::Window::Anchors(
                LayerShellQt::Window::AnchorTop |
                LayerShellQt::Window::AnchorBottom |
                LayerShellQt::Window::AnchorLeft |
                LayerShellQt::Window::AnchorRight));
            layerWin->setExclusiveZone(-1);
            layerWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
            layerWin->setScope(QStringLiteral("plasma-wallpicker"));
        }
        window->show();
    }

    controller.triggerInitialPreview();
    const int rc = app->exec();
    ::close(lockFd);
    return rc;
}
