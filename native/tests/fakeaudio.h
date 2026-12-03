#pragma once
#include "audioengine.h"
#include <QTimer>

class FakeAudio final : public AudioEngine {
public:
    bool initializeOk = true, autoReady = false, isPaused = true;
    bool closed = false;
    quint64 generation = 0;
    int prepares = 0, stops = 0;
    double lastSeek = -1, lastVolume = -1;
    QString path;
    bool initialize() override { return initializeOk; }
    void prepare(const QString &value, quint64 id) override {
        path = value; generation = id; ++prepares; isPaused = true;
        if (autoReady) QTimer::singleShot(0, this, [this, id] { makeReady(id); });
    }
    void makeReady(quint64 id = 0) {
        if (!id) id = generation;
        emit metadata(id, 120.5); emit buffer(id, 30, true);
    }
    void pause(bool paused) override { isPaused = paused; emit this->paused(generation, paused); }
    void seek(double value) override { lastSeek = value; }
    void volume(double value) override { lastVolume = value; }
    void stop() override { ++stops; isPaused = true; }
    void shutdown() override { closed = true; }
    QVariantMap diagnostics() const override { return {{"fake", true}}; }
};
