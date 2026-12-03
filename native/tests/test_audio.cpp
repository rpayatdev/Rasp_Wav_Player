#include "mpvengine.h"
#include "fixtures.h"
#include "wavcache.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <QtEndian>

class AudioTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qputenv("AOS_AUDIO_DRIVER", "null"); }
    void F18_formats_data() {
        QTest::addColumn<int>("bits"); QTest::addColumn<bool>("floating"); QTest::addColumn<int>("channels"); QTest::addColumn<int>("rate");
        QTest::newRow("pcm16-stereo-44100") << 16 << false << 2 << 44100;
        QTest::newRow("pcm24-stereo-48000") << 24 << false << 2 << 48000;
        QTest::newRow("pcm32-stereo-96000") << 32 << false << 2 << 96000;
        QTest::newRow("float32-mono-96000") << 32 << true << 1 << 96000;
    }
    void F18_formats() {
        QFETCH(int, bits); QFETCH(bool, floating); QFETCH(int, channels); QFETCH(int, rate);
        QTemporaryDir directory; const QString file = directory.path() + "/Übung ' & < >.WAV";
        QVERIFY(fixtureFile(file, wave(bits, floating, channels, rate)));
        MpvEngine audio; QVERIFY(audio.initialize());
        QSignalSpy loaded(&audio, &AudioEngine::metadata), buffered(&audio, &AudioEngine::buffer);
        QSignalSpy finished(&audio, &AudioEngine::finished), failed(&audio, &AudioEngine::failed);
        audio.prepare(file, 42);
        QTRY_VERIFY_WITH_TIMEOUT(!loaded.isEmpty(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!buffered.isEmpty() && buffered.last()[2].toBool(), 5000);
        QVERIFY(failed.isEmpty()); QVERIFY(finished.isEmpty());
        QVERIFY(std::abs(loaded.last()[1].toDouble() - 0.3) < 0.02);
        QTest::qWait(100); QVERIFY(finished.isEmpty()); // prepared file stays paused
        audio.pause(false);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QCOMPARE(finished[0][0].toULongLong(), quint64(42));
        audio.shutdown();
    }
    void R07_rapidLoads() {
        QTemporaryDir directory; const QString file = directory.path() + "/valid.wav";
        fixtureFile(file, wave());
        MpvEngine audio; QVERIFY(audio.initialize());
        QSignalSpy loaded(&audio, &AudioEngine::metadata), finished(&audio, &AudioEngine::finished);
        for (quint64 i = 1; i <= 20; ++i) audio.prepare(file, i);
        QTRY_VERIFY_WITH_TIMEOUT(!loaded.isEmpty(), 5000);
        QCOMPARE(loaded.last()[0].toULongLong(), quint64(20));
        QTest::qWait(300); QVERIFY(finished.isEmpty());
        audio.stop();
    }
    void R07_invalidFileDoesNotRestart() {
        QTemporaryDir directory; const QString file = directory.path() + "/broken.wav";
        fixtureFile(file);
        MpvEngine audio; QVERIFY(audio.initialize()); QSignalSpy failed(&audio, &AudioEngine::failed);
        QSignalSpy finished(&audio, &AudioEngine::finished);
        audio.prepare(file, 5); QTRY_VERIFY_WITH_TIMEOUT(!failed.isEmpty(), 5000);
        QTest::qWait(300); QVERIFY(finished.isEmpty());
    }
    void F12_R05_realAmplitudeAndChannels() {
        QTemporaryDir directory;
        const QString file = directory.path() + "/input.wav", capture = directory.path() + "/output.wav";
        QVERIFY(fixtureFile(file, wave()));
        MpvEngine audio(nullptr, capture); QVERIFY(audio.initialize());
        QSignalSpy buffered(&audio, &AudioEngine::buffer), finished(&audio, &AudioEngine::finished);
        audio.volume(0.75); audio.prepare(file, 8);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        audio.shutdown();
        QFile output(capture); QVERIFY(output.open(QIODevice::ReadOnly)); const QByteArray bytes = output.readAll();
        const qsizetype data = bytes.indexOf("data"); QVERIFY(data > 0);
        const quint32 count = qFromLittleEndian<quint32>(bytes.constData() + data + 4);
        QVERIFY(count >= quint32(44100 * 0.29 * 4));
        QVERIFY(data + 8 + count <= bytes.size());
        int maxLeft = 0, minRight = 0;
        for (qsizetype offset = data + 8; offset + 3 < data + 8 + count; offset += 4) {
            maxLeft = std::max(maxLeft, int(qFromLittleEndian<qint16>(bytes.constData() + offset)));
            minRight = std::min(minRight, int(qFromLittleEndian<qint16>(bytes.constData() + offset + 2)));
        }
        QVERIFY2(std::abs(maxLeft - 6000) <= 2, qPrintable(QString::number(maxLeft)));
        QVERIFY2(std::abs(minRight + 3000) <= 2, qPrintable(QString::number(minRight)));
    }
    void R06_longFileUsesBoundedCache() {
        QTemporaryDir directory; const QString file = directory.path() + "/long.wav";
        // 30 seconds at this rate exceed the byte limit. A low-rate file
        // would only exercise the time limit.
        QByteArray header = wave(32, false, 2, 96000).left(44);
        const quint32 size = 96000 * 2 * 4 * 600;
        qToLittleEndian<quint32>(size + 36, header.data() + 4);
        qToLittleEndian<quint32>(size, header.data() + 40);
        QVERIFY(fixtureFile(file, header));
        QFile sparse(file); QVERIFY(sparse.open(QIODevice::ReadWrite)); QVERIFY(sparse.resize(size + 44)); sparse.close();
        MpvEngine audio; QVERIFY(audio.initialize());
        QSignalSpy metadata(&audio, &AudioEngine::metadata), buffered(&audio, &AudioEngine::buffer);
        audio.prepare(file, 100);
        QTRY_VERIFY_WITH_TIMEOUT(!buffered.isEmpty() && buffered.last()[2].toBool(), 5000);
        QVERIFY(!metadata.isEmpty()); QVERIFY(std::abs(metadata.last()[1].toDouble() - 600) < 0.02);
        QTest::qWait(250);
        const auto forward = audio.diagnostics().value("cacheForwardBytes").toLongLong();
        QVERIFY(forward > 0); QVERIFY(forward <= 8388608 + 65536);
    }
#ifdef Q_OS_LINUX
    void F18_readyCachedTrackPlaysAfterSourceRemoval() {
        class TestCache : public WavCache {
            qint64 availableKiB() const override { return 256 * 1024; }
        } cache;
        QTemporaryDir directory;
        const auto path = directory.filePath("Grüße.wav");
        QVERIFY(fixtureFile(path, wave()));
        MpvEngine audio;
        QVERIFY(audio.initialize());
        QSignalSpy buffered(&audio, &AudioEngine::buffer), finished(&audio, &AudioEngine::finished);
        connect(&cache, &WavCache::selected, this, [&](quint64 generation, const QString &name, const auto &snapshot) {
            QVERIFY(snapshot);
            audio.prepareCached(name, generation, snapshot);
        });
        cache.select({path}, 42);
        QTRY_VERIFY(!buffered.isEmpty() && buffered.last()[2].toBool());
        QCOMPARE(audio.diagnostics().value("wholeFileCache").toBool(), true);
        QVERIFY(QFile::remove(path));
        cache.clear();
        audio.pause(false);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0][0].toULongLong(), quint64(42));
    }
#endif
};
QTEST_GUILESS_MAIN(AudioTest)
#include "test_audio.moc"
