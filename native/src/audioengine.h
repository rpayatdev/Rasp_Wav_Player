#pragma once
#include <QObject>
#include <QVariantMap>
#include <memory>

class CachedWav;

class AudioEngine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool initialize() = 0;
    virtual void prepare(const QString &path, quint64 generation) = 0;
    virtual void prepareCached(const QString &path, quint64 generation, std::shared_ptr<const CachedWav>) {
        prepare(path, generation);
    }
    virtual void pause(bool paused) = 0;
    virtual void seek(double seconds) = 0;
    virtual void volume(double linear) = 0;
    virtual void stop() = 0;
    virtual void shutdown() = 0;
    virtual QVariantMap diagnostics() const = 0;
signals:
    void metadata(quint64 generation, double duration);
    void buffer(quint64 generation, double seconds, bool ready);
    void position(quint64 generation, double seconds);
    void paused(quint64 generation, bool paused);
    void buffering(quint64 generation, bool buffering);
    void finished(quint64 generation);
    void failed(quint64 generation, const QString &message);
};
