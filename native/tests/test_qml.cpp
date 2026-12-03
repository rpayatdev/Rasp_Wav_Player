#include "playercontroller.h"
#include "gpio.h"
#include "fakeaudio.h"
#include "fixtures.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QScreen>
#include <QTemporaryDir>
#include <QtTest>

class QmlTest : public QObject {
    Q_OBJECT
private slots:
    void F01_F16_geometryAndRendering() {
        FakeAudio audio; PlayerController player(&audio); player.initialize(); GpioButton gpio(true);
        QQmlApplicationEngine qml;
        QSignalSpy qmlWarnings(&qml, &QQmlEngine::warnings);
        qml.rootContext()->setContextProperty("player", &player);
        qml.rootContext()->setContextProperty("gpio", &gpio);
        qml.rootContext()->setContextProperty("windowed", true);
        qml.rootContext()->setContextProperty("fontPointScale", 72.0 / QGuiApplication::primaryScreen()->logicalDotsPerInch());
        qml.load(QUrl("qrc:/qml/Main.qml")); QCOMPARE(qml.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(qml.rootObjects()[0]); QVERIFY(window);
        QCOMPARE(window->width(), 800); QCOMPARE(window->height(), 480);
        QCOMPARE(window->visibility(), QWindow::Windowed);
        const auto item = [window](const char *name) { return window->findChild<QQuickItem *>(QString::fromLatin1(name)); };
        QVERIFY(item("playerCard")); QCOMPARE(item("playerCard")->size(), QSizeF(270, 420));
        QCOMPARE(item("folderCard")->size(), QSizeF(230, 420));
        QCOMPARE(item("playlistCard")->position(), QPointF(554, 43));
        QCOMPARE(item("closeButton")->size(), QSizeF(32, 32));
        auto *closeBackground = item("closeButton")->property("background").value<QObject *>();
        QVERIFY(closeBackground);
        QCOMPARE(QQmlProperty(closeBackground, "border.color").read().value<QColor>(), QColor(255, 255, 255, 102));
        QCOMPARE(item("seekSlider")->height(), 28.0);
        QTest::qWait(150);
        const QImage image = window->grabWindow(); QVERIFY(!image.isNull());
        const QString artifacts = QCoreApplication::applicationDirPath() + "/artifacts";
        QDir().mkpath(artifacts); QVERIFY(image.save(artifacts + "/empty.png"));
        QTemporaryDir directory;
        for (int i = 0; i < 30; ++i) fixtureFile(directory.path() + QString("/%1 Ein sehr langer Titel Äöß & <b>kein HTML.wav").arg(i));
        audio.autoReady = true;
        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        auto *status = item("preloadStatus"); QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QStringLiteral("Verzeichnis wird gelesen …"));
        QTRY_VERIFY(player.ready()); QTest::qWait(100);
        QVERIFY(window->grabWindow().save(artifacts + "/playlist.png"));
        auto *title = item("currentTitleText"); QVERIFY(title);
        QVERIFY(title->property("text").toString().contains("<b>"));
        auto *list = item("playlistList"); QVERIFY(list);
        player.selectTrack(29); QTRY_VERIFY(player.ready());
        QTRY_VERIFY(list->property("contentY").toDouble() > 0);
        player.next(); QTRY_VERIFY(player.ready());
        QTRY_VERIFY(std::abs(list->property("contentY").toDouble()) < 1);
        player.previous(); QTRY_VERIFY(player.ready());
        QTRY_VERIFY(list->property("contentY").toDouble() > 0);
        const int beforeSwipe = player.currentIndex();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, QPoint(650, 200));
        QTest::mouseMove(window, QPoint(650, 280), 50);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(650, 280));
        QCOMPARE(player.currentIndex(), beforeSwipe);
        player.reportError("Wiedergabe-Fehler", QString("<b>Äöß</b> & \"") + QString(4000, QChar('X')));
        player.reportError("Zweite Meldung", "Nächster Fehler");
        QTest::qWait(100); QVERIFY(window->grabWindow().save(artifacts + "/error.png"));
        QVERIFY(window->findChild<QObject *>("dismissErrorButton"));
        window->requestActivate();
        QTest::qWait(50);
        QTest::keyClick(window, Qt::Key_Escape); QTRY_COMPARE(player.errors().size(), 1);
        QTest::qWait(50);
        QTest::keyClick(window, Qt::Key_Escape); QTRY_VERIFY(player.errors().isEmpty());
        QCOMPARE(qmlWarnings.size(), 0);
    }
    void F01_kioskFullscreen() {
        FakeAudio audio;
        PlayerController player(&audio);
        GpioButton gpio(true);
        QQmlApplicationEngine qml;
        QSignalSpy qmlWarnings(&qml, &QQmlEngine::warnings);
        qml.rootContext()->setContextProperty("player", &player);
        qml.rootContext()->setContextProperty("gpio", &gpio);
        qml.rootContext()->setContextProperty("windowed", false);
        qml.rootContext()->setContextProperty("fontPointScale", 72.0 / QGuiApplication::primaryScreen()->logicalDotsPerInch());
        qml.load(QUrl("qrc:/qml/Main.qml"));
        QCOMPARE(qml.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(qml.rootObjects().first());
        QVERIFY(window);
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QVERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
        QTRY_COMPARE(window->size(), window->screen()->size());

        auto *canvas = window->findChild<QQuickItem *>("designCanvas");
        QVERIFY(canvas);
        QCOMPARE(canvas->size(), QSizeF(800, 480));
        const QRectF screenArea(QPointF(0, 0), QSizeF(window->size()));
        const QRectF canvasArea = canvas->mapRectToScene(QRectF(QPointF(0, 0), canvas->size()));
        QCOMPARE(canvasArea.topLeft(), screenArea.topLeft());
        QVERIFY(screenArea.adjusted(-1, -1, 1, 1).contains(canvasArea));
        if (window->width() >= 800 && window->height() >= 480)
            QCOMPARE(canvasArea.size(), QSizeF(800, 480));

        auto *close = canvas->findChild<QQuickItem *>("closeButton");
        QVERIFY(close);
        QSignalSpy closed(&player, &PlayerController::closeRequested);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QCOMPARE(closed.size(), 1);
        QCOMPARE(qmlWarnings.size(), 0);
    }
    void F08_F09_F13_F14_pointerActions() {
        FakeAudio audio; audio.autoReady = true;
        PlayerController player(&audio); player.initialize(); GpioButton gpio(true);
        connect(&gpio, &GpioButton::pressed, &player, &PlayerController::toggle);
        QQmlApplicationEngine qml;
        QSignalSpy qmlWarnings(&qml, &QQmlEngine::warnings);
        qml.rootContext()->setContextProperty("player", &player); qml.rootContext()->setContextProperty("gpio", &gpio);
        qml.rootContext()->setContextProperty("windowed", true);
        qml.rootContext()->setContextProperty("fontPointScale", 72.0 / QGuiApplication::primaryScreen()->logicalDotsPerInch());
        qml.load(QUrl("qrc:/qml/Main.qml")); QCOMPARE(qml.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(qml.rootObjects()[0]);
        QTemporaryDir directory; fixtureFile(directory.path() + "/1.wav"); fixtureFile(directory.path() + "/2.wav");
        player.loadRoot(QUrl::fromLocalFile(directory.path())); QTRY_VERIFY(player.ready()); QTest::qWait(100);
        const QPoint playButton(153, 167);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, playButton); QTRY_VERIFY(player.isPlaying());
        gpio.simulatePress(); QVERIFY(!player.isPlaying());
        audio.autoReady = false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(231, 167));
        QCOMPARE(player.currentIndex(), 1);
        QVERIFY(player.isLoading());
        auto *status = window->findChild<QQuickItem *>("preloadStatus"); QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QStringLiteral("Titel wird vorbereitet …"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, playButton);
        QVERIFY(!player.isPlaying());
        gpio.simulatePress();
        QVERIFY(!player.isPlaying());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(75, 167));
        QCOMPARE(player.currentIndex(), 0);
        QVERIFY(player.isLoading());
        audio.makeReady();
        QVERIFY(player.ready());
        QVERIFY(!player.isPlaying());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, playButton);
        QVERIFY(player.isPlaying());
        QCOMPARE(qmlWarnings.size(), 0);
    }
};
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv); QQuickStyle::setStyle("Basic");
    QmlTest test; return QTest::qExec(&test, argc, argv);
}
#include "test_qml.moc"
