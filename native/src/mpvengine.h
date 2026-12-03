#pragma once
#include "audioengine.h"
#include <QHash>
#include <QTimer>
#include <QElapsedTimer>
#include <QVector>
#include <atomic>
#include <optional>
struct mpv_handle;

class MpvEngine final : public AudioEngine {
    Q_OBJECT
public:
    // captureFile is only used by offline output-verification tests.
    explicit MpvEngine(QObject *parent = nullptr, const QString &captureFile = {});
    ~MpvEngine() override;
    bool initialize() override;
    void prepare(const QString &path, quint64 generation) override;
    void prepareCached(const QString &path, quint64 generation, std::shared_ptr<const CachedWav> snapshot) override;
    void pause(bool paused) override;
    void seek(double seconds) override;
    void volume(double linear) override;
    void stop() override;
    void shutdown() override;
    QVariantMap diagnostics() const override;
private:
    enum class RequestKind { StopBarrier, Load, Resume, Control };
    struct Request { RequestKind kind; quint64 generation; };
    struct Load { QString path; quint64 generation; std::shared_ptr<const CachedWav> snapshot; };
    mpv_handle *m_handle = nullptr;
    std::atomic_bool m_eventQueued{false};
    std::atomic_bool m_closing{false};
    QHash<quint64, Request> m_requests;
    std::optional<Load> m_pendingLoad;
    quint64 m_serial = 0;
    quint64 m_generation = 0;
    qint64 m_entry = -1;
    bool m_stopping = false;
    bool m_loaded = false;
    bool m_bufferReady = false;
    bool m_audioPrepared = false;
    QString m_path;
    QString m_inputPath;
    std::shared_ptr<const CachedWav> m_activeSnapshot;
    QVector<std::shared_ptr<const CachedWav>> m_retiredSnapshots;
    QString m_initError;
    QString m_captureFile;
    qint64 m_forwardBytes = 0;
    QElapsedTimer m_progressClock;
    QElapsedTimer m_resumeClock;
    double m_previousPosition = -1;
    bool m_stallReported = false;
    QTimer m_sampleTimer;
    static void wakeup(void *context);
    void drain();
    void sample();
    void command(const QStringList &args, RequestKind kind = RequestKind::Control);
    void setProperty(const char *name, const QString &value);
    void retireSnapshot();
    double number(const char *name, double fallback = 0) const;
    bool flag(const char *name) const;
    QString string(const char *name) const;
};
