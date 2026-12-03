#include "playercontroller.h"
#include "fakeaudio.h"
#include "fixtures.h"
#include "wavcache.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class PlayerTest : public QObject {
    Q_OBJECT
private slots:
    void F02_F07_F08_F11_F12_F13_F14_F15_F18_playbackContract() {
        QTemporaryDir directory;
        QVERIFY(fixtureFile(directory.path() + "/01 Intro.wav"));
        QVERIFY(fixtureFile(directory.path() + "/02 Song.wav"));
        FakeAudio audio; PlayerController player(&audio); QVERIFY(player.initialize());
        QCOMPARE(player.volumeLinear(), 0.75); QCOMPARE(audio.lastVolume, 0.75);
        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        QTRY_COMPARE(player.tracks().size(), 2);
        QCOMPARE(player.currentIndex(), 0); QCOMPARE(player.state(), QString("loading"));
        const int prepares = audio.prepares;
        player.loadRoot(QUrl()); // cancelled picker must be a no-op
        QCOMPARE(audio.prepares, prepares);
        player.toggle(); QVERIFY(!player.isPlaying()); // no queued early start
        audio.makeReady(); QVERIFY(player.ready()); QVERIFY(audio.isPaused);
        player.toggle(); QVERIFY(player.isPlaying()); QVERIFY(!audio.isPaused);
        emit audio.position(audio.generation, 45.25); QCOMPARE(player.positionSeconds(), 45.25);
        player.toggle(); QVERIFY(!player.isPlaying()); QCOMPARE(player.positionSeconds(), 45.25);
        player.toggle(); QVERIFY(player.isPlaying()); QCOMPARE(player.positionSeconds(), 45.25);
        player.seekToFraction(0.5); QCOMPARE(audio.lastSeek, 60.25); QVERIFY(player.isPlaying());
        player.toggle(); player.seekToFraction(0.25); QCOMPARE(audio.lastSeek, 30.125); QVERIFY(!player.isPlaying());
        player.setVolume(0); QCOMPARE(audio.lastVolume, 0.0);
        player.setVolume(1.5); QCOMPARE(audio.lastVolume, 1.0);
        player.selectTrack(0); QVERIFY(!player.isPlaying()); QCOMPARE(player.positionSeconds(), 0.0);
        audio.makeReady();
        player.previous(); QCOMPARE(player.currentIndex(), 1); QVERIFY(!player.isPlaying());
        audio.makeReady(); player.next(); QCOMPARE(player.currentIndex(), 0); QVERIFY(!player.isPlaying());
        audio.makeReady(); player.toggle();
        const auto ended = audio.generation;
        emit audio.finished(ended); QCOMPARE(player.currentIndex(), 1); QVERIFY(!player.isPlaying());
        emit audio.finished(ended); QCOMPARE(player.currentIndex(), 1); // duplicate EOF ignored
        audio.makeReady(); player.toggle(); emit audio.finished(audio.generation);
        QCOMPARE(player.currentIndex(), 0); QVERIFY(!player.isPlaying());
    }
    void prefetchOnlyAfterTrackSelection() {
        class TestCache : public WavCache {
        public:
            mutable int memoryChecks = 0;
            qint64 availableKiB() const override {
                ++memoryChecks;
                return 0;
            }
        } cache;
        QTemporaryDir directory;
        QVERIFY(fixtureFile(directory.filePath("1.wav")));
        QVERIFY(fixtureFile(directory.filePath("2.wav")));
        QVERIFY(fixtureFile(directory.filePath("3.wav")));
        FakeAudio audio;
        PlayerController player(&audio, nullptr, &cache);
        QVERIFY(player.initialize());

        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        QTRY_COMPARE(audio.prepares, 1);
        QCOMPARE(cache.memoryChecks, 1);
        audio.makeReady();
        QTRY_VERIFY(cache.memoryChecks > 1);
        QVERIFY(player.ready());
        QVERIFY(audio.isPaused);

        player.toggleFromGpio();
        QVERIFY(player.isPlaying());
        emit audio.position(audio.generation, 45.25);
        const int checksBeforePause = cache.memoryChecks;
        player.toggle();
        QCoreApplication::sendPostedEvents(&cache, QEvent::MetaCall);
        QVERIFY(audio.isPaused);
        QCOMPARE(player.positionSeconds(), 45.25);
        QCOMPARE(audio.prepares, 1);
        QCOMPARE(cache.memoryChecks, checksBeforePause);

        player.next();
        QTRY_COMPARE(audio.prepares, 2);
        const int checksBeforeNextReady = cache.memoryChecks;
        audio.makeReady();
        QTRY_VERIFY(cache.memoryChecks > checksBeforeNextReady);
        QCOMPARE(player.currentIndex(), 1);
        QVERIFY(audio.isPaused);

        player.toggle();
        emit audio.finished(audio.generation);
        QTRY_COMPARE(audio.prepares, 3);
        const int checksBeforeEndReady = cache.memoryChecks;
        audio.makeReady();
        QTRY_VERIFY(cache.memoryChecks > checksBeforeEndReady);
        QCOMPARE(player.currentIndex(), 2);
        QCOMPARE(player.positionSeconds(), 0.0);
        QVERIFY(player.ready());
        QVERIFY(audio.isPaused);
        QVERIFY(!player.isPlaying());
        player.toggleFromGpio();
        QVERIFY(player.isPlaying());
        QVERIFY(!audio.isPaused);
        QCOMPARE(audio.prepares, 3);
    }
    void F07_F19_staleEventsAndErrors() {
        QTemporaryDir directory;
        fixtureFile(directory.path() + "/1.wav"); fixtureFile(directory.path() + "/2.wav");
        FakeAudio audio; PlayerController player(&audio); player.initialize();
        player.loadRoot(QUrl::fromLocalFile(directory.path())); QTRY_COMPARE(player.tracks().size(), 2);
        const auto old = audio.generation;
        player.selectTrack(1); const auto current = audio.generation;
        audio.makeReady(old); emit audio.failed(old, "stale"); emit audio.finished(old);
        QCOMPARE(player.currentIndex(), 1); QVERIFY(!player.ready()); QVERIFY(player.errors().isEmpty());
        audio.makeReady(current); QVERIFY(player.ready());
        player.toggle(); emit audio.buffering(current, true); QCOMPARE(player.state(), QString("buffering"));
        player.toggle(); QVERIFY(!player.isPlaying());
        emit audio.buffering(current, false); QVERIFY(!player.isPlaying());
        emit audio.failed(current, "Datenträger entfernt <b> & ä");
        QCOMPARE(player.state(), QString("error")); QVERIFY(!player.isPlaying());
        const int attempts = audio.prepares;
        audio.makeReady(current); emit audio.finished(current);
        QCOMPARE(audio.prepares, attempts); QVERIFY(!player.ready());
        QCOMPARE(player.errors().size(), 1);
        player.reportError("Anderer Fehler", "Zweite Meldung"); QCOMPARE(player.errors().size(), 2);
        player.dismissError(); QCOMPARE(player.errors().first().toMap().value("message").toString(), QString("Zweite Meldung"));
        player.dismissError(); QVERIFY(player.errors().isEmpty());
        player.selectTrack(1); audio.makeReady(); QVERIFY(player.ready());
    }
    void F20_shutdown() {
        FakeAudio audio; PlayerController player(&audio); player.initialize();
        QSignalSpy closed(&player, &PlayerController::closeRequested);
        player.close(); player.close(); QCOMPARE(closed.size(), 1); QVERIFY(audio.closed);
        player.toggle(); QVERIFY(!player.isPlaying());
    }
    void F20_closeDuringScan() {
        QTemporaryDir directory; fixtureFile(directory.path() + "/song.wav");
        FakeAudio audio; PlayerController player(&audio); player.initialize();
        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        QVERIFY(player.isScanning());
        player.close();
        QTest::qWait(100);
        QVERIFY(audio.closed); QCOMPARE(audio.prepares, 0); QVERIFY(!player.isPlaying());
    }
    void F03_scanReplacement() {
        QTemporaryDir first, second;
        fixtureFile(first.path() + "/first.wav"); fixtureFile(second.path() + "/second.wav");
        FakeAudio audio; PlayerController player(&audio); player.initialize();
        player.loadRoot(QUrl::fromLocalFile(first.path()));
        player.loadRoot(QUrl::fromLocalFile(second.path()));
        QTRY_COMPARE(player.currentName(), QString("second.wav"));
    }
    void F03_folderNavigationStopsPlayback() {
        QTemporaryDir directory;
        QVERIFY(fixtureFile(directory.filePath("Intro.wav")));
        QVERIFY(fixtureFile(directory.filePath("Set 2/Song.wav")));
        QVERIFY(fixtureFile(directory.filePath("Set 2/Zugabe/Finale.wav")));
        QVERIFY(fixtureFile(directory.filePath("Set 10/Song.wav")));
        FakeAudio audio;
        PlayerController player(&audio);
        QVERIFY(player.initialize());
        QSignalSpy folderScroll(&player, &PlayerController::folderScrollRequested);
        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        QTRY_COMPARE(player.currentName(), QString("Intro.wav"));
        QVERIFY(!player.canGoUp());
        audio.makeReady();
        player.setVolume(0.62);
        player.toggleFromGpio();
        QVERIFY(player.isPlaying());
        emit audio.position(audio.generation, 45.25);

        player.selectDirectory("Set 2/Zugabe");
        QVERIFY(player.isPlaying());
        player.selectDirectory("Set 2");
        QVERIFY(player.isScanning());
        QVERIFY(!player.isPlaying());
        QVERIFY(audio.isPaused);
        QCOMPARE(player.positionSeconds(), 0.0);
        player.toggleFromGpio();
        QVERIFY(!player.isPlaying());
        QTRY_COMPARE(player.currentName(), QString("Song.wav"));
        QCOMPARE(player.selectedDirectory(), QString("Set 2"));
        QCOMPARE(player.directoryDisplayPath(), player.rootName() + "/Set 2");
        QCOMPARE(player.tracks().size(), 1);
        QCOMPARE(player.folders().size(), 1);
        QCOMPARE(audio.lastVolume, 0.62);
        audio.makeReady();
        QVERIFY(player.ready());
        QVERIFY(!player.isPlaying());

        player.selectDirectory("Set 2/Zugabe");
        QTRY_COMPARE(player.currentName(), QString("Finale.wav"));
        player.goUp();
        QTRY_COMPARE(player.currentName(), QString("Song.wav"));
        QCOMPARE(folderScroll.takeLast().at(0).toInt(), 0);
        player.goUp();
        QTRY_COMPARE(player.currentName(), QString("Intro.wav"));
        QCOMPARE(folderScroll.takeLast().at(0).toInt(), 0);
        QVERIFY(!player.canGoUp());
        player.goUp();
        QVERIFY(!player.isScanning());
    }
    void F03_removedFolderKeepsLastDirectory() {
        QTemporaryDir directory;
        QVERIFY(fixtureFile(directory.filePath("Intro.wav")));
        QVERIFY(QDir(directory.path()).mkdir("Entfernt"));
        FakeAudio audio;
        PlayerController player(&audio);
        QVERIFY(player.initialize());
        player.loadRoot(QUrl::fromLocalFile(directory.path()));
        QTRY_COMPARE(player.currentName(), QString("Intro.wav"));
        audio.makeReady();
        player.toggle();
        QVERIFY(player.isPlaying());

        QVERIFY(QDir(directory.path()).rmdir("Entfernt"));
        player.selectDirectory("Entfernt");
        QTRY_VERIFY(!player.isScanning());
        QVERIFY(!player.isPlaying());
        QVERIFY(!player.ready());
        QCOMPARE(player.directoryDisplayPath(), player.rootName());
        QCOMPARE(player.tracks().size(), 1);
        QCOMPARE(player.currentIndex(), -1);
        QCOMPARE(player.errors().size(), 1);
        QVERIFY(player.errors().first().toMap().value("message").toString().contains("Entfernt"));
        player.dismissError();
        player.selectTrack(0);
        audio.makeReady();
        QVERIFY(player.ready());
        QVERIFY(!player.isPlaying());
    }
};
QTEST_GUILESS_MAIN(PlayerTest)
#include "test_player.moc"
