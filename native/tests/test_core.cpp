#include "library.h"
#include "gpio.h"
#include "fixtures.h"
#include "wavcache.h"
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <limits>

class CoreTest : public QObject {
    Q_OBJECT
private slots:
    void F18_windowPriorityAndWrap() {
        const QVector<aos::Track> tracks{{"a","a"}, {"b","b"}, {"c","c"}, {"d","d"}, {"e","e"}};
        QCOMPARE(WavCache::window(tracks, 0), QStringList({"a","b","e","c"}));
        QCOMPARE(WavCache::window(tracks, 4), QStringList({"e","a","d","b"}));
        QCOMPARE(WavCache::window(tracks.mid(0, 2), 0), QStringList({"a","b"}));
        QVERIFY(WavCache::window(tracks, -1).isEmpty());
    }
#ifdef Q_OS_LINUX
    void F18_prefetchReusesFilesAndRespectsMemory_data() {
        QTest::addColumn<int>("fileMiB");
        QTest::addColumn<int>("cachedTracks");
        QTest::newRow("four-4-MiB-tracks") << 4 << 4;
        QTest::newRow("three-6-MiB-tracks") << 6 << 3;
    }
    void F18_prefetchReusesFilesAndRespectsMemory() {
        QFETCH(int, fileMiB);
        QFETCH(int, cachedTracks);
        const qint64 fileBytes = qint64(fileMiB) * 1024 * 1024;
        class TestCache : public WavCache {
        public:
            qint64 memory = 256 * 1024;
            qint64 availableKiB() const override { return memory; }
        } cache;
        QTemporaryDir directory;
        QStringList files;
        for (const auto name : {"a", "b", "c", "d", "e"}) {
            files.append(directory.filePath(QString::fromLatin1(name) + ".wav"));
            QVERIFY(fixtureFile(files.last(), QByteArray(fileBytes, 'x')));
        }
        WavCache::Snapshot current;
        quint64 selectedGeneration = 0;
        connect(&cache, &WavCache::selected, this, [&](quint64 generation, const QString &, const auto &snapshot) {
            current = snapshot;
            selectedGeneration = generation;
        });
        cache.select(files.mid(0, 4), 1);
        QTRY_COMPARE(selectedGeneration, quint64(1));
        QVERIFY(current);
        QCOMPARE(cache.liveBytes(), fileBytes);
        cache.allowPrefetch(true);
        QTRY_COMPARE(cache.liveBytes(), cachedTracks * fileBytes);
        cache.allowPrefetch(false);
        cache.select({files[1], files[2], files[0], files[4]}, 2);
        QTRY_COMPARE(selectedGeneration, quint64(2));
        QVERIFY(current);
        QCOMPARE(cache.liveBytes(), 3 * fileBytes);
        const auto old = current;
        QVERIFY(fixtureFile(files[1], "replaced"));
        cache.select({files[1]}, 3);
        QTRY_COMPARE(selectedGeneration, quint64(3));
        QVERIFY(current && current != old);
        cache.memory = 32 * 1024;
        cache.select({files[4], files[0]}, 4);
        QTRY_COMPARE(selectedGeneration, quint64(4));
        QVERIFY(!current);
        cache.allowPrefetch(true);
        QTRY_COMPARE(cache.liveBytes(), fileBytes); // leased old snapshot
    }
#endif
    void F03_F04_libraryIsolationAndUnicode() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        QVERIFY(fixtureFile(directory.path() + "/01 Grüße ' & < >.WAV"));
        QVERIFY(fixtureFile(directory.path() + "/ignore.mp3"));
        QVERIFY(fixtureFile(directory.path() + "/Set 10/Song.wav"));
        QVERIFY(fixtureFile(directory.path() + "/Set 2/Song.wav"));
        QVERIFY(fixtureFile(directory.path() + "/Set 2/Zugabe/Finale.wav"));
        QVERIFY(QDir().mkpath(directory.path() + "/Leer"));
        QVERIFY(QFile::link(directory.path(), directory.path() + "/cycle"));
        const auto cancel = std::make_shared<std::atomic_bool>(false);
        const auto root = aos::scanDirectory(directory.path(), {}, cancel);
        QVERIFY(root.error.isEmpty());
        QCOMPARE(root.folders.size(), 3);
        QCOMPARE(root.folders[0].name, QString("Leer"));
        QCOMPARE(root.folders[1].name, QString("Set 2"));
        QCOMPARE(root.folders[2].name, QString("Set 10"));
        QCOMPARE(root.tracks.size(), 1);
        QCOMPARE(root.tracks[0].name, QString("01 Grüße ' & < >.WAV"));
        QVERIFY(QFileInfo::exists(root.tracks[0].path));

        const auto empty = aos::scanDirectory(root.folders[0].path, root.path, cancel);
        QVERIFY(empty.error.isEmpty());
        QVERIFY(empty.tracks.isEmpty());
        QVERIFY(empty.folders.isEmpty());

        const auto set = aos::scanDirectory(root.folders[1].path, root.path, cancel);
        QVERIFY(set.error.isEmpty());
        QCOMPARE(set.tracks.size(), 1);
        QCOMPARE(set.tracks[0].path, root.path + "/Set 2/Song.wav");
        QCOMPARE(set.folders.size(), 1);
        const auto encore = aos::scanDirectory(set.folders[0].path, root.path, cancel);
        QVERIFY(encore.error.isEmpty());
        QCOMPARE(encore.tracks.size(), 1);
        QCOMPARE(encore.tracks[0].name, QString("Finale.wav"));

        QVERIFY(!aos::scanDirectory(root.path + "/missing", root.path, cancel).error.isEmpty());
        QVERIFY(!aos::scanDirectory(root.path + "/cycle", root.path, cancel).error.isEmpty());
        QTemporaryDir outside;
        QVERIFY(!aos::scanDirectory(QFileInfo(outside.path()).canonicalFilePath(), root.path, cancel).error.isEmpty());
        cancel->store(true);
        QVERIFY(aos::scanDirectory(root.path, root.path, cancel).path.isEmpty());
    }
    void F05_naturalSort() {
        QVector<aos::Track> tracks;
        for (const QString &name : {"10 Finale.wav", "2 Start.wav", "01 Intro.wav", "1 Intro.wav", "A2.wav", "A10.wav", "Ärger.wav", "Zugabe.wav"})
            tracks.append({name, name, 0});
        std::stable_sort(tracks.begin(), tracks.end(), aos::trackLess);
        QStringList actual;
        for (const auto &track : tracks) actual.append(track.name);
        QCOMPARE(actual, QStringList({"01 Intro.wav", "1 Intro.wav", "2 Start.wav", "10 Finale.wav", "A2.wav", "A10.wav", "Ärger.wav", "Zugabe.wav"}));
        QVERIFY(!aos::trackLess({"1 Intro.wav", {}, 0}, {"01 Intro.wav", {}, 0}));
        QVERIFY(!aos::trackLess({"01 Intro.wav", {}, 0}, {"1 Intro.wav", {}, 0}));
    }
    void F06_displayName() { QCOMPARE(aos::displayName({"Ordner/Ä & <song>.wav", "/real/path", 0}), QString("Ä & <song>.wav")); }
    void F10_times() {
        QCOMPARE(aos::formatTime(0), QString("00:00"));
        QCOMPARE(aos::formatTime(61.99), QString("01:01"));
        QCOMPARE(aos::formatTime(5400), QString("90:00"));
        QCOMPARE(aos::formatTime(std::numeric_limits<double>::quiet_NaN()), QString("00:00"));
        QCOMPARE(aos::formatTime(-1), QString("00:00"));
    }
    void F12_volume() {
        for (const double value : {0.0, 0.01, 0.25, 0.75, 1.0}) {
            const double native = aos::mpvVolume(value) / 100;
            QVERIFY(std::abs(native * native * native - value) < 1e-10);
        }
    }
    void F09_debounce() {
        ButtonDebouncer button;
        QVERIFY(!button.sample(false, 0));
        QVERIFY(!button.sample(true, 3));
        QVERIFY(!button.sample(false, 5));
        QVERIFY(!button.sample(false, 16));
        QVERIFY(button.sample(false, 17));
        QVERIFY(!button.sample(false, 1000));
        QVERIFY(!button.sample(true, 1001));
        QVERIFY(!button.sample(true, 1013));
        QVERIFY(!button.sample(false, 1020));
        QVERIFY(button.sample(false, 1032));
        ButtonDebouncer held(false);
        QVERIFY(!held.sample(false, 10000));
        QVERIFY(!held.sample(true, 10001));
        QVERIFY(!held.sample(true, 10013));
        QVERIFY(!held.sample(false, 10020));
        QVERIFY(held.sample(false, 10032));
    }
    void F09_bufferedEdgesRetainValidPresses() {
        ButtonDebouncer button;
        QVERIFY(!button.sample(false, 100));
        QVERIFY(button.sample(true, 140)); // 40ms press, delivered after GUI delay
        QVERIFY(!button.sample(false, 170));
        QVERIFY(button.sample(true, 210)); // second valid press, no loss
        QVERIFY(!button.sample(true, 1000));
        ButtonDebouncer bounce;
        QVERIFY(!bounce.sample(false, 100));
        QVERIFY(!bounce.sample(true, 103));
        QVERIFY(!bounce.sample(false, 107));
        QVERIFY(!bounce.sample(true, 110));
        QVERIFY(!bounce.sample(true, 1000)); // late timer must not invent a press
    }
};
QTEST_GUILESS_MAIN(CoreTest)
#include "test_core.moc"
