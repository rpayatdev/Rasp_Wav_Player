#include "diagnostics.h"
#include "gpio.h"
#include "mpvengine.h"
#include "playercontroller.h"
#include "wavcache.h"
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QScreen>
#include <QStandardPaths>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <cstdio>
#include <sys/file.h>

int main(int argc, char **argv) {
    bool nonInteractive = false;
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "--diagnostics" || QByteArray(argv[i]) == "--self-test") nonInteractive = true;
    if (nonInteractive && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QLocale::setDefault(QLocale(QStringLiteral("de_DE")));
    QGuiApplication app(argc, argv);
    QTranslator qtTranslations;
    if (qtTranslations.load(QLocale(QStringLiteral("de_DE")), QStringLiteral("qt"), QStringLiteral("_"),
                            QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(&qtTranslations);
    }
    app.setApplicationName(QStringLiteral("aos-player")); app.setOrganizationName(QStringLiteral("AOS"));
    app.setApplicationVersion(QStringLiteral(AOS_VERSION));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QCommandLineParser parser; parser.setApplicationDescription(QStringLiteral("Nativer WAV-Touchplayer für 800 × 480"));
    parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"windowed", "800 × 480 Vorschaufenster statt Vollbild"});
    parser.addOption({"simulate-gpio", "GPIO nur simulieren; Leertaste als Testtaster"});
    parser.addOption({"root", "Verzeichnis für einen Entwicklungstest öffnen", "directory"});
    parser.addOption({"self-test", "Audio- und QML-Initialisierung ohne Hardwarezugriff prüfen"});
    parser.addOption({"diagnostics", "Diagnosebericht schreiben und beenden", "file"});
    parser.addOption({"screenshot", "Bild der Oberfläche schreiben und beenden", "file"});
    parser.process(app);
    const QString data = qEnvironmentVariable("AOS_DATA_DIR", QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    QDir().mkpath(data);
    DiagnosticsLog log(data + QStringLiteral("/logs"));
    QSettings settings(data + QStringLiteral("/settings.ini"), QSettings::IniFormat);
    if (qEnvironmentVariableIsEmpty("AOS_AUDIO_DEVICE") && settings.contains("audio/device"))
        qputenv("AOS_AUDIO_DEVICE", settings.value("audio/device").toString().toUtf8());
    MpvEngine audio;
    if (parser.isSet("diagnostics")) {
        audio.initialize();
        const bool ok = DiagnosticsLog::writeReport(parser.value("diagnostics"), {{"audio", audio.diagnostics()}});
        std::fprintf(ok ? stdout : stderr, "%s\n", ok ? "Diagnosebericht geschrieben." : "Diagnosebericht konnte nicht geschrieben werden.");
        return ok ? 0 : 1;
    }
    QLockFile lock(data + QStringLiteral("/player.lock"));
    QFile updateLock(data + QStringLiteral("/update.lock"));
    if (!parser.isSet("self-test") && (!updateLock.open(QIODevice::ReadWrite | QIODevice::Append)
        || flock(updateLock.handle(), LOCK_SH | LOCK_NB) < 0)) {
        std::fprintf(stderr, "Ein Update läuft. Bitte nach dessen Ende starten.\n"); return 1;
    }
    lock.setStaleLockTime(0);
    if (!parser.isSet("self-test") && !lock.tryLock(0)) {
        std::fprintf(stderr, "Der WAV-Player läuft bereits.\n"); return 1;
    }
    WavCache cache;
#ifdef Q_OS_LINUX
    PlayerController player(&audio, nullptr, &cache);
#else
    PlayerController player(&audio);
#endif
    const bool audioOk = player.initialize();
    const bool simulation = parser.isSet("simulate-gpio") || parser.isSet("self-test");
    GpioButton button(simulation);
    QObject::connect(&button, &GpioButton::pressed, &player, &PlayerController::toggleFromGpio);
    QObject::connect(&button, &GpioButton::statusChanged, &player, &PlayerController::setGpioStatus);
    QObject::connect(&player, &PlayerController::closeRequested, &app, &QCoreApplication::quit);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &button, &GpioButton::shutdown);
    button.start();
    bool qmlFailure = false;
    QQmlApplicationEngine qml;
    QObject::connect(&qml, &QQmlEngine::warnings, &qml, [&qmlFailure](const QList<QQmlError> &errors) {
        if (!errors.isEmpty()) qmlFailure = true;
    });
    qml.rootContext()->setContextProperty(QStringLiteral("player"), &player);
    qml.rootContext()->setContextProperty(QStringLiteral("gpio"), &button);
    const bool windowed = parser.isSet("windowed") || parser.isSet("self-test");
    qml.rootContext()->setContextProperty(QStringLiteral("windowed"), windowed);
    qml.rootContext()->setContextProperty(QStringLiteral("fontPointScale"), 72.0 / app.primaryScreen()->logicalDotsPerInch());
    qml.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (qml.rootObjects().isEmpty()) return 2;
    auto *window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
    if (window) qInfo() << "Display" << window->size() << window->visibility() << "DPR" << window->devicePixelRatio();
    if (parser.isSet("root")) player.loadRoot(QUrl::fromLocalFile(parser.value("root")));
    if (parser.isSet("self-test")) QTimer::singleShot(1000, &app, [&app, audioOk, &qmlFailure] { app.exit(audioOk && !qmlFailure ? 0 : 3); });
    if (parser.isSet("screenshot")) QTimer::singleShot(1800, &app, [&app, window, &parser] {
        const QImage image = window ? window->grabWindow() : QImage();
        app.exit(!image.isNull() && image.save(parser.value("screenshot")) ? 0 : 4);
    });
    return app.exec();
}
