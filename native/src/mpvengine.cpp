#include "mpvengine.h"
#include "library.h"
#include "wavcache.h"
#include <mpv/client.h>
#include <QDebug>
#include <clocale>
#include <cmath>

static_assert(MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 0), "libmpv client API 2.0 is required");

MpvEngine::MpvEngine(QObject *parent, const QString &captureFile) : AudioEngine(parent), m_captureFile(captureFile) {
    m_sampleTimer.setInterval(200);
    connect(&m_sampleTimer, &QTimer::timeout, this, &MpvEngine::sample);
}
MpvEngine::~MpvEngine() { shutdown(); }

bool MpvEngine::initialize() {
    if (m_handle) return true;
    // Qt startup applies the session locale. Set libmpv's process requirement
    // here so the launcher, diagnostics, and standalone audio tests share it.
    // QLocale and UTF-8 use separate settings.
    if (!std::setlocale(LC_NUMERIC, "C")) {
        m_initError = QStringLiteral("Das von libmpv benötigte Zahlenformat C konnte nicht gesetzt werden.");
        qCritical().noquote() << m_initError;
        return false;
    }
    m_handle = mpv_create();
    if (!m_handle) {
        const auto version = mpv_client_api_version();
        m_initError = QStringLiteral("libmpv konnte nicht gestartet werden (mpv_create, API %1.%2, LC_NUMERIC=%3).")
            .arg(version >> 16).arg(version & 0xffff).arg(QString::fromLatin1(std::setlocale(LC_NUMERIC, nullptr)));
        qCritical().noquote() << m_initError;
        return false;
    }
    const std::pair<const char *, const char *> options[] = {
        {"config", "no"}, {"terminal", "no"}, {"load-scripts", "no"},
        {"vid", "no"}, {"idle", "yes"}, {"pause", "yes"},
        {"loop-file", "no"}, {"loop-playlist", "no"}, {"keep-open", "no"},
        {"replaygain", "no"}, {"volume-max", "100"}, {"cache", "yes"},
        {"cache-secs", "30"}, {"demuxer-max-bytes", "8388608"}, {"cache-pause-initial", "no"},
        {"demuxer-max-back-bytes", "0"}, {"cache-on-disk", "no"},
        {"audio-client-name", "AOS WAV Player"}, {"input-default-bindings", "no"}
    };
    for (const auto &[name, value] : options) {
        const int error = mpv_set_option_string(m_handle, name, value);
        if (error < 0) {
            m_initError = QStringLiteral("Audiooption %1: %2").arg(QString::fromUtf8(name), QString::fromUtf8(mpv_error_string(error)));
            shutdown(); return false;
        }
    }
    for (const auto &[env, option] : {std::pair{"AOS_AUDIO_DEVICE", "audio-device"}, std::pair{"AOS_AUDIO_DRIVER", "ao"}}) {
        const QByteArray value = qgetenv(env);
        if (!value.isEmpty() && mpv_set_option_string(m_handle, option, value.constData()) < 0) {
            m_initError = QStringLiteral("Ungültige Audioeinstellung: %1").arg(QString::fromUtf8(env));
            shutdown(); return false;
        }
    }
    if (!m_captureFile.isEmpty()) {
        // Keep the production path untouched: verify real decoded samples via
        // mpv's PCM output, never by substituting a second volume calculation.
        const QList<QPair<QByteArray, QByteArray>> captureOptions = {
            {"ao", "pcm"}, {"ao-pcm-file", m_captureFile.toUtf8()}, {"ao-pcm-waveheader", "yes"},
            {"audio-format", "s16"}, {"audio-samplerate", "44100"}, {"audio-channels", "stereo"}
        };
        for (const auto &option : captureOptions) {
            const int error = mpv_set_option_string(m_handle, option.first.constData(), option.second.constData());
            if (error < 0) { m_initError = QString::fromUtf8(mpv_error_string(error)); shutdown(); return false; }
        }
    }
    const int error = mpv_initialize(m_handle);
    if (error < 0) {
        m_initError = QStringLiteral("Audio konnte nicht initialisiert werden: %1").arg(QString::fromUtf8(mpv_error_string(error)));
        shutdown(); return false;
    }
    m_closing = false;
    mpv_set_wakeup_callback(m_handle, &MpvEngine::wakeup, this);
    mpv_observe_property(m_handle, 1, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_handle, 2, "paused-for-cache", MPV_FORMAT_FLAG);
    mpv_request_log_messages(m_handle, "warn");
    m_sampleTimer.start();
    qInfo() << "libmpv initialized" << diagnostics();
    return true;
}

void MpvEngine::wakeup(void *context) {
    auto *self = static_cast<MpvEngine *>(context);
    if (self->m_closing.load() || self->m_eventQueued.exchange(true)) return;
    QMetaObject::invokeMethod(self, [self] {
        self->m_eventQueued = false;
        self->drain();
    }, Qt::QueuedConnection);
}

void MpvEngine::command(const QStringList &args, RequestKind kind) {
    if (!m_handle || m_closing.load()) return;
    QList<QByteArray> bytes;
    QVector<const char *> pointers;
    for (const QString &arg : args) bytes.append(arg.toUtf8());
    for (const auto &arg : bytes) pointers.append(arg.constData());
    pointers.append(nullptr);
    const quint64 serial = ++m_serial;
    m_requests.insert(serial, {kind, m_generation});
    const int error = mpv_command_async(m_handle, serial, pointers.data());
    if (error < 0) {
        m_requests.remove(serial);
        emit failed(m_generation, QString::fromUtf8(mpv_error_string(error)));
    }
}
void MpvEngine::setProperty(const char *name, const QString &value) {
    command({QStringLiteral("set"), QString::fromUtf8(name), value});
}
void MpvEngine::prepare(const QString &path, quint64 generation) {
    prepareCached(path, generation, nullptr);
}
void MpvEngine::prepareCached(const QString &path, quint64 generation, std::shared_ptr<const CachedWav> snapshot) {
    m_pendingLoad = Load{path, generation, std::move(snapshot)};
    retireSnapshot();
    m_generation = 0; m_loaded = false; m_entry = -1; m_bufferReady = false; m_audioPrepared = false;
    m_sampleTimer.setInterval(50);
    m_previousPosition = -1; m_progressClock.invalidate(); m_stallReported = false;
    // The stop reply is a barrier: drain the old file's events before assigning
    // the new generation. Rapid selections replace pendingLoad, never queue songs.
    if (!m_stopping) {
        m_stopping = true;
        command({QStringLiteral("stop")}, RequestKind::StopBarrier);
    }
}
void MpvEngine::pause(bool value) {
    if (value) {
        setProperty("pause", QStringLiteral("yes"));
    } else {
        m_resumeClock.start();
        command({QStringLiteral("set"), QStringLiteral("pause"), QStringLiteral("no")}, RequestKind::Resume);
    }
}
void MpvEngine::seek(double seconds) {
    if (std::isfinite(seconds) && seconds >= 0)
        command({QStringLiteral("seek"), QString::number(seconds, 'f', 6), QStringLiteral("absolute+exact")});
}
void MpvEngine::volume(double linear) { setProperty("volume", QString::number(aos::mpvVolume(linear), 'f', 9)); }
void MpvEngine::stop() {
    retireSnapshot();
    m_pendingLoad.reset(); m_generation = 0; m_loaded = false; m_entry = -1;
    if (!m_stopping && m_handle) {
        m_stopping = true;
        command({QStringLiteral("stop")}, RequestKind::StopBarrier);
    }
}
void MpvEngine::retireSnapshot() {
    // A stop reply can arrive before libmpv has closed the old stream.
    if (m_activeSnapshot) m_retiredSnapshots.append(std::move(m_activeSnapshot));
}

void MpvEngine::drain() {
    if (!m_handle || m_closing.load()) return;
    for (;;) {
        mpv_event *event = mpv_wait_event(m_handle, 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_COMMAND_REPLY) {
            if (!m_requests.contains(event->reply_userdata)) continue;
            const auto request = m_requests.take(event->reply_userdata);
            if (request.kind == RequestKind::StopBarrier) {
                m_stopping = false;
                if (m_pendingLoad) {
                    const Load load = *m_pendingLoad; m_pendingLoad.reset();
                    m_generation = load.generation; m_path = load.path;
                    m_activeSnapshot = load.snapshot;
                    m_inputPath = m_activeSnapshot ? m_activeSnapshot->inputPath() : m_path;
                    m_entry = -1; m_loaded = false; m_bufferReady = false;
                    // PCM capture is an offline test renderer; production
                    // preparation always remains paused.
                    setProperty("pause", m_captureFile.isEmpty() ? QStringLiteral("yes") : QStringLiteral("no"));
                    command({QStringLiteral("loadfile"), m_inputPath, QStringLiteral("replace")}, RequestKind::Load);
                }
            } else if (event->error < 0 && request.generation != 0 && request.generation == m_generation) {
                emit failed(m_generation, QString::fromUtf8(mpv_error_string(event->error)));
            } else if (request.kind == RequestKind::Resume && request.generation == m_generation
                       && m_resumeClock.isValid()) {
                qInfo() << "Audio resume command acknowledged" << m_generation << "command_ms" << m_resumeClock.elapsed();
            }
        } else if (event->event_id == MPV_EVENT_START_FILE && m_generation != 0 && !m_stopping) {
            m_entry = static_cast<mpv_event_start_file *>(event->data)->playlist_entry_id;
        } else if (event->event_id == MPV_EVENT_FILE_LOADED && m_generation != 0 && m_entry >= 0 && !m_stopping) {
            if (string("path") != m_inputPath) continue;
            m_retiredSnapshots.clear();
            m_loaded = true;
            emit metadata(m_generation, number("duration"));
            sample();
        } else if (event->event_id == MPV_EVENT_PLAYBACK_RESTART && m_loaded && !m_stopping) {
            // mpv can queue initial decoded audio while still paused. Wait for
            // that restart and an opened output before advertising readiness.
            m_audioPrepared = true;
            sample();
        } else if (event->event_id == MPV_EVENT_IDLE && flag("idle-active")) {
            m_retiredSnapshots.clear();
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (m_generation == 0 || m_stopping || end->playlist_entry_id != m_entry) continue;
            const quint64 generation = m_generation;
            m_loaded = false;
            m_activeSnapshot.reset();
            if (end->reason == MPV_END_FILE_REASON_EOF) emit finished(generation);
            else if (end->reason == MPV_END_FILE_REASON_ERROR)
                emit failed(generation, QString::fromUtf8(mpv_error_string(end->error)));
        } else if (event->event_id == MPV_EVENT_PROPERTY_CHANGE && m_loaded && m_generation != 0) {
            const auto *property = static_cast<mpv_event_property *>(event->data);
            if (property->format != MPV_FORMAT_FLAG || !property->data) continue;
            const bool value = *static_cast<int *>(property->data) != 0;
            if (event->reply_userdata == 1) emit paused(m_generation, value);
            else if (event->reply_userdata == 2) emit buffering(m_generation, value);
        } else if (event->event_id == MPV_EVENT_LOG_MESSAGE) {
            const auto *log = static_cast<mpv_event_log_message *>(event->data);
            qWarning().noquote() << "mpv" << log->prefix << QString::fromUtf8(log->text).trimmed();
        } else if (event->event_id == MPV_EVENT_QUEUE_OVERFLOW) {
            emit failed(m_generation, QStringLiteral("Audio-Ereigniswarteschlange übergelaufen."));
        } else if (event->event_id == MPV_EVENT_SHUTDOWN && !m_closing.load()) {
            emit failed(m_generation, QStringLiteral("Die Audioengine wurde unerwartet beendet."));
        }
    }
}

double MpvEngine::number(const char *name, double fallback) const {
    double value = fallback;
    if (m_handle && mpv_get_property(m_handle, name, MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) return value;
    return fallback;
}
bool MpvEngine::flag(const char *name) const {
    int value = 0;
    return m_handle && mpv_get_property(m_handle, name, MPV_FORMAT_FLAG, &value) >= 0 && value != 0;
}
QString MpvEngine::string(const char *name) const {
    if (!m_handle) return {};
    char *value = mpv_get_property_string(m_handle, name);
    const QString result = QString::fromUtf8(value ? value : "");
    mpv_free(value); return result;
}
void MpvEngine::sample() {
    if (!m_handle || !m_loaded || !m_generation || m_stopping) return;
    const double seconds = number("demuxer-cache-duration");
    bool eof = false;
    mpv_node node{};
    if (mpv_get_property(m_handle, "demuxer-cache-state", MPV_FORMAT_NODE, &node) >= 0) {
        if (node.format == MPV_FORMAT_NODE_MAP) {
            for (int i = 0; i < node.u.list->num; ++i) {
                const auto &value = node.u.list->values[i];
                if (QByteArray(node.u.list->keys[i]) == "eof-cached" && value.format == MPV_FORMAT_FLAG)
                    eof = value.u.flag != 0;
                if (QByteArray(node.u.list->keys[i]) == "fw-bytes" && value.format == MPV_FORMAT_INT64)
                    m_forwardBytes = value.u.int64;
            }
        }
        mpv_free_node_contents(&node);
    }
    const bool sourceReady = m_activeSnapshot || seconds >= 2.0 || flag("demuxer-cache-idle") || eof;
    const bool ready = m_bufferReady || (m_audioPrepared && sourceReady && !string("current-ao").isEmpty());
    if (ready && !m_bufferReady) {
        m_bufferReady = true;
        m_sampleTimer.setInterval(200);
        qInfo() << "Audio buffer ready" << m_generation << "seconds" << seconds << "eof" << eof;
        qInfo() << "Audio format and output" << diagnostics();
    }
    emit buffer(m_generation, seconds, ready);
    const double currentPosition = number("time-pos");
    if (flag("pause") || std::abs(currentPosition - m_previousPosition) > 0.02 || !m_progressClock.isValid()) {
        m_progressClock.restart(); m_stallReported = false;
    } else if (m_progressClock.elapsed() >= 1500 && !m_stallReported) {
        m_stallReported = true;
        // Observe stalls throughout a song; never seek/restart to hide them.
        qWarning() << "Playback progress stalled" << m_generation << "position" << currentPosition
                   << "cacheSeconds" << seconds << "cacheBytes" << m_forwardBytes;
    }
    m_previousPosition = currentPosition;
    emit position(m_generation, currentPosition);
}
QVariantMap MpvEngine::diagnostics() const {
    return {{"version", string("mpv-version")}, {"audioDevice", string("audio-device")},
        {"audioDevices", string("audio-device-list")}, {"output", string("current-ao")},
        {"inputFormat", string("audio-params")}, {"outputFormat", string("audio-out-params")},
        {"cache", string("demuxer-cache-state")}, {"cacheForwardBytes", m_forwardBytes},
        {"wholeFileCache", bool(m_activeSnapshot)},
        {"path", m_path}, {"initializationError", m_initError}};
}
void MpvEngine::shutdown() {
    m_sampleTimer.stop(); m_closing = true; m_pendingLoad.reset();
    if (m_handle) {
        mpv_set_wakeup_callback(m_handle, nullptr, nullptr);
        mpv_terminate_destroy(m_handle);
        m_handle = nullptr;
    }
    m_requests.clear(); m_generation = 0; m_loaded = false;
    m_activeSnapshot.reset();
    m_retiredSnapshots.clear();
}
