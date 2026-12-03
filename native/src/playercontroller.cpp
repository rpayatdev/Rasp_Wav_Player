#include "playercontroller.h"
#include "wavcache.h"
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

PlayerController::PlayerController(AudioEngine *audio, QObject *parent, WavCache *cache)
    : QObject(parent), m_audio(audio), m_cache(cache) {
    if (m_cache) {
        connect(m_cache, &WavCache::selected, this, [this](quint64 generation, const QString &path, const WavCache::Snapshot &snapshot) {
            if (generation == m_generation && isLoading() && !m_closing)
                m_audio->prepareCached(path, generation, snapshot);
        });
    }
    m_loadTimeout.setSingleShot(true);
    m_loadTimeout.setInterval(15000);
    connect(&m_loadTimeout, &QTimer::timeout, this, [this] {
        if (isLoading()) fail(QStringLiteral("Der Titel ist nach 15 Sekunden noch nicht bereit. Bitte Datenträger und Datei prüfen und den Titel erneut wählen."));
    });
    connect(audio, &AudioEngine::metadata, this, [this](quint64 generation, double duration) {
        if (generation != m_generation || !isLoading() || m_closing) return;
        if (!std::isfinite(duration) || duration <= 0) {
            fail(QStringLiteral("Die WAV-Datei hat keine gültige Spieldauer.")); return;
        }
        m_duration = duration; m_metadataReady = true;
        emit positionChanged(); maybeReady();
    });
    connect(audio, &AudioEngine::buffer, this, [this](quint64 generation, double, bool ready) {
        if (generation != m_generation || !isLoading() || m_closing) return;
        m_bufferReady = ready; maybeReady();
    });
    connect(audio, &AudioEngine::position, this, [this](quint64 generation, double position) {
        if (generation != m_generation || m_closing || !std::isfinite(position) || m_state == "error") return;
        m_position = std::clamp(position, 0.0, std::max(0.0, m_duration)); emit positionChanged();
    });
    connect(audio, &AudioEngine::paused, this, [this](quint64 generation, bool paused) {
        if (generation != m_generation || m_closing || isLoading() || m_state == "error") return;
        // A delayed pause property notification must not undo newer user intent.
        if (paused != !m_desiredPlaying) return;
        transition(paused ? QStringLiteral("paused") : QStringLiteral("playing"));
    });
    connect(audio, &AudioEngine::buffering, this, [this](quint64 generation, bool buffering) {
        if (generation != m_generation || !m_desiredPlaying || m_closing) return;
        qInfo() << "Buffering" << generation << buffering << "position" << m_position;
        transition(buffering ? QStringLiteral("buffering") : QStringLiteral("playing"));
    });
    connect(audio, &AudioEngine::finished, this, [this](quint64 generation) {
        if (generation != m_generation || m_closing || generation == m_lastEnded || !ready()) return;
        m_lastEnded = generation;
        qInfo() << "Regular EOF" << generation << currentName();
        next();
    });
    connect(audio, &AudioEngine::failed, this, [this](quint64 generation, const QString &message) {
        if (m_closing || generation != m_generation || m_state == "error") return;
        fail(message);
    });
}
PlayerController::~PlayerController() {
    m_closing = true;
    if (m_cache) m_cache->clear();
    if (m_scanCancel) m_scanCancel->store(true);
    disconnect(m_audio, nullptr, this, nullptr);
    m_audio->shutdown();
}
bool PlayerController::initialize() {
    m_initialized = m_audio->initialize();
    if (!m_initialized) {
        const QString detail = m_audio->diagnostics().value("initializationError").toString();
        transition(QStringLiteral("error"));
        qCritical().noquote() << "Audio initialization failed:" << detail;
        reportError(QStringLiteral("Audiofehler"), detail.isEmpty() ? QStringLiteral("Die Audioengine ist nicht verfügbar.") : detail);
    } else m_audio->volume(m_volume);
    return m_initialized;
}
const aos::Track *PlayerController::track() const {
    const auto &tracks = m_directory.tracks;
    return m_index < 0 || m_index >= tracks.size() ? nullptr : &tracks[m_index];
}
QString PlayerController::selectedDirectory() const {
    return canGoUp() ? QDir(m_rootPath).relativeFilePath(m_directory.path) : QString();
}
QString PlayerController::directoryDisplayPath() const {
    if (!canGoUp()) return m_rootName;
    return (m_rootName.endsWith('/') ? m_rootName : m_rootName + '/') + selectedDirectory();
}
QString PlayerController::currentName() const { return track() ? aos::displayName(*track()) : QStringLiteral("Kein Track gewählt"); }
bool PlayerController::ready() const {
    return track() && m_metadataReady && m_bufferReady && m_state != "error" && !isLoading() && !m_scanning;
}
QString PlayerController::statusText() const {
    if (m_scanning) return QStringLiteral("Verzeichnis wird gelesen …");
    if (isLoading()) return QStringLiteral("Titel wird vorbereitet …");
    if (m_state == "buffering") return QStringLiteral("Wiedergabe wartet auf Audiodaten …");
    if (m_state == "error") return QStringLiteral("Wiedergabe nicht bereit");
    if (ready()) return QStringLiteral("Titel bereit");
    return {};
}
void PlayerController::transition(const QString &state) {
    if (m_state != state) qInfo() << "Player state" << m_state << "->" << state << "generation" << m_generation;
    m_state = state; emit stateChanged();
}
void PlayerController::reset() {
    ++m_generation;
    m_loadTimeout.stop();
    m_audio->stop();
    m_desiredPlaying = false; m_metadataReady = false; m_bufferReady = false;
    m_position = 0; m_duration = 0;
    transition(QStringLiteral("idle")); emit positionChanged();
}
void PlayerController::loadRoot(const QUrl &url) {
    if (!url.isLocalFile() || m_closing) return;
    const QString path = url.toLocalFile();
    if (!path.isEmpty()) openDirectory(QDir::cleanPath(path), {});
}
void PlayerController::selectDirectory(const QString &relativePath) {
    if (m_scanning || m_closing || m_rootPath.isEmpty() || QDir::isAbsolutePath(relativePath)) return;
    const QString path = QDir(m_rootPath).filePath(relativePath);
    const auto &folders = m_directory.folders;
    if (std::any_of(folders.cbegin(), folders.cend(), [&path](const auto &folder) { return folder.path == path; }))
        openDirectory(path, m_rootPath);
}
void PlayerController::goUp() {
    if (m_scanning || m_closing || !canGoUp()) return;
    openDirectory(QFileInfo(m_directory.path).absolutePath(), m_rootPath, m_directory.path);
}
void PlayerController::openDirectory(const QString &path, const QString &root, const QString &revealChild) {
    if (m_scanCancel) m_scanCancel->store(true);
    m_scanCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_scanCancel;
    const quint64 generation = ++m_scanGeneration;
    if (m_cache) m_cache->clear();
    m_scanning = true;
    m_index = -1;
    reset();
    emit selectionChanged();
    auto *watcher = new QFutureWatcher<aos::DirectoryListing>(this);
    connect(watcher, &QFutureWatcher<aos::DirectoryListing>::finished, this,
            [this, watcher, generation, path, root, revealChild] {
        watcher->deleteLater();
        if (generation != m_scanGeneration || m_closing) return;
        m_scanning = false;
        auto listing = watcher->result();
        if (!listing.error.isEmpty()) {
            reportError(QStringLiteral("Ordnerfehler"), listing.error);
            emit stateChanged();
            return;
        }
        if (root.isEmpty()) {
            m_rootPath = listing.path;
            const QString name = QFileInfo(path).fileName();
            m_rootName = name.isEmpty() ? m_rootPath : name;
        }
        m_directory = std::move(listing);
        m_folders.clear();
        m_tracks.clear();
        const QDir rootDirectory(m_rootPath);
        int revealIndex = -1;
        for (const auto &folder : m_directory.folders) {
            if (folder.path == revealChild) revealIndex = m_folders.size();
            m_folders.append(QVariantMap{{"name", folder.name}, {"path", rootDirectory.relativeFilePath(folder.path)},
                                        {"fullPath", folder.path}});
        }
        for (const auto &track : m_directory.tracks)
            m_tracks.append(QVariantMap{{"name", aos::displayName(track)}, {"path", track.path}, {"size", track.size}});
        emit libraryChanged();
        emit tracksChanged();
        emit folderScrollRequested(revealIndex);
        if (!m_tracks.isEmpty()) selectTrack(0);
        else emit stateChanged();
        emit scrollRequested(QStringLiteral("top"));
    });
    watcher->setFuture(QtConcurrent::run([path, root, cancel] { return aos::scanDirectory(path, root, cancel); }));
}
void PlayerController::selectTrack(int index) {
    if (m_closing || m_scanning || index < 0 || index >= m_tracks.size()) return;
    reset(); m_index = index; emit selectionChanged(); emit scrollRequested(QStringLiteral("current"));
    if (!m_initialized) { fail(QStringLiteral("Die Audioengine ist nicht verfügbar.")); return; }
    transition(QStringLiteral("loading")); m_loadTimeout.start();
    m_prepareTime.start();
    qInfo() << "Prepare" << m_generation << track()->path;
    m_audio->volume(m_volume);
    if (m_cache) {
        m_cache->select(WavCache::window(m_directory.tracks, m_index), m_generation);
    } else {
        m_audio->prepare(track()->path, m_generation);
    }
}
void PlayerController::maybeReady() {
    if (!isLoading() || !m_metadataReady || !m_bufferReady) return;
    m_loadTimeout.stop();
    qInfo() << "Title ready" << m_generation << "prepare_ms" << m_prepareTime.elapsed();
    if (m_cache) m_cache->allowPrefetch(true);
    transition(QStringLiteral("ready"));
}
void PlayerController::toggle() { togglePlayback("touch"); }
void PlayerController::toggleFromGpio() { togglePlayback("gpio"); }
void PlayerController::togglePlayback(const char *source) {
    if (m_closing || !ready()) return;
    m_desiredPlaying = !m_desiredPlaying;
    if (m_cache && m_desiredPlaying) m_cache->allowPrefetch(false);
    qInfo() << "Toggle" << source << m_generation << "play" << m_desiredPlaying << "position" << m_position;
    m_audio->pause(!m_desiredPlaying);
    transition(m_desiredPlaying ? QStringLiteral("playing") : QStringLiteral("paused"));
}
void PlayerController::previous() {
    if (m_scanning || m_tracks.isEmpty()) return;
    const bool wrap = m_index <= 0;
    selectTrack(wrap ? int(m_tracks.size()) - 1 : m_index - 1);
    if (wrap) emit scrollRequested(QStringLiteral("bottom"));
}
void PlayerController::next() {
    if (m_scanning || m_tracks.isEmpty()) return;
    const bool wrap = m_index == m_tracks.size() - 1;
    selectTrack((m_index + 1) % int(m_tracks.size()));
    if (wrap) emit scrollRequested(QStringLiteral("top"));
}
void PlayerController::seekToFraction(double fraction) {
    if (!ready() || !std::isfinite(fraction) || m_duration <= 0 || m_closing) return;
    const double position = std::clamp(fraction, 0.0, 1.0) * m_duration;
    m_audio->seek(position); m_position = position; emit positionChanged();
}
void PlayerController::setVolume(double linear) {
    if (!std::isfinite(linear) || m_closing) return;
    m_volume = std::round(std::clamp(linear, 0.0, 1.0) * 100) / 100;
    if (m_initialized) m_audio->volume(m_volume);
    emit volumeChanged();
}
void PlayerController::fail(const QString &message) {
    qWarning() << "Playback failed" << m_generation << message;
    ++m_generation; m_loadTimeout.stop(); m_desiredPlaying = false;
    m_metadataReady = false; m_bufferReady = false; m_audio->stop();
    if (m_cache) m_cache->clear();
    transition(QStringLiteral("error"));
    reportError(QStringLiteral("Wiedergabe-Fehler"), message);
}
void PlayerController::reportError(const QString &title, const QString &message) {
    const QVariantMap error{{"title", title}, {"message", message}};
    if (!m_errors.isEmpty() && m_errors.last().toMap() == error) return;
    if (m_errors.size() >= 100) m_errors.removeLast();
    m_errors.append(error); emit errorsChanged();
}
void PlayerController::dismissError() {
    if (m_errors.isEmpty()) return;
    m_errors.removeFirst(); emit errorsChanged();
}
void PlayerController::setGpioStatus(const QString &status) { m_gpioStatus = status; emit gpioStatusChanged(); }
void PlayerController::close() {
    if (m_closing) return;
    m_closing = true; ++m_generation; ++m_scanGeneration;
    m_loadTimeout.stop();
    if (m_scanCancel) m_scanCancel->store(true);
    if (m_cache) m_cache->clear();
    m_desiredPlaying = false; m_audio->shutdown();
    emit closeRequested();
}
QVariantMap PlayerController::diagnostics() const {
    return {{"state", m_state}, {"generation", QVariant::fromValue(m_generation)}, {"root", m_rootPath},
        {"track", track() ? track()->path : QString()}, {"positionSeconds", m_position},
        {"durationSeconds", m_duration}, {"volumeLinear", m_volume}, {"gpio", m_gpioStatus},
        {"audio", m_audio->diagnostics()}};
}
