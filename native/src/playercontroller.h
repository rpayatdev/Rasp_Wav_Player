#pragma once
#include "audioengine.h"
#include "library.h"
#include <QTimer>
#include <QElapsedTimer>
#include <QUrl>
#include <QVariantList>

class WavCache;

class PlayerController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList folders READ folders NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(QString rootName READ rootName NOTIFY libraryChanged)
    Q_PROPERTY(QString selectedDirectory READ selectedDirectory NOTIFY libraryChanged)
    Q_PROPERTY(QString directoryDisplayPath READ directoryDisplayPath NOTIFY libraryChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY libraryChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY selectionChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY selectionChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY stateChanged)
    Q_PROPERTY(bool isLoading READ isLoading NOTIFY stateChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY stateChanged)
    Q_PROPERTY(double positionSeconds READ positionSeconds NOTIFY positionChanged)
    Q_PROPERTY(double durationSeconds READ durationSeconds NOTIFY positionChanged)
    Q_PROPERTY(double volumeLinear READ volumeLinear NOTIFY volumeChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QVariantList errors READ errors NOTIFY errorsChanged)
    Q_PROPERTY(QString gpioStatus READ gpioStatus NOTIFY gpioStatusChanged)
public:
    explicit PlayerController(AudioEngine *audio, QObject *parent = nullptr, WavCache *cache = nullptr);
    ~PlayerController() override;
    bool initialize();
    QVariantList folders() const { return m_folders; }
    QVariantList tracks() const { return m_tracks; }
    QString rootName() const { return m_rootName; }
    QString selectedDirectory() const;
    QString directoryDisplayPath() const;
    bool canGoUp() const { return !m_rootPath.isEmpty() && m_directory.path != m_rootPath; }
    int currentIndex() const { return m_index; }
    QString currentName() const;
    QString state() const { return m_state; }
    bool ready() const;
    bool isPlaying() const { return m_desiredPlaying; }
    bool isLoading() const { return m_state == QStringLiteral("loading"); }
    bool isScanning() const { return m_scanning; }
    double positionSeconds() const { return m_position; }
    double durationSeconds() const { return m_duration; }
    double volumeLinear() const { return m_volume; }
    QString statusText() const;
    QVariantList errors() const { return m_errors; }
    QString gpioStatus() const { return m_gpioStatus; }
    QVariantMap diagnostics() const;
    Q_INVOKABLE void loadRoot(const QUrl &url);
    Q_INVOKABLE void selectDirectory(const QString &relativePath);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void selectTrack(int index);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void next();
    Q_INVOKABLE void seekToFraction(double fraction);
    Q_INVOKABLE void setVolume(double linear);
    Q_INVOKABLE void dismissError();
    Q_INVOKABLE QString timeText(double seconds) const { return aos::formatTime(seconds); }
    Q_INVOKABLE void close();
    void setGpioStatus(const QString &status);
    void toggleFromGpio();
    void reportError(const QString &title, const QString &message);
signals:
    void libraryChanged();
    void tracksChanged();
    void selectionChanged();
    void stateChanged();
    void positionChanged();
    void volumeChanged();
    void errorsChanged();
    void gpioStatusChanged();
    void scrollRequested(const QString &where);
    void folderScrollRequested(int index);
    void closeRequested();
private:
    AudioEngine *m_audio;
    WavCache *m_cache;
    QElapsedTimer m_prepareTime;
    aos::DirectoryListing m_directory;
    QString m_rootPath, m_rootName;
    QVariantList m_folders, m_tracks, m_errors;
    int m_index = -1;
    quint64 m_generation = 0, m_scanGeneration = 0, m_lastEnded = 0;
    QString m_state = QStringLiteral("idle");
    QString m_gpioStatus = QStringLiteral("nicht verbunden");
    bool m_scanning = false, m_initialized = false, m_closing = false;
    bool m_metadataReady = false, m_bufferReady = false, m_desiredPlaying = false;
    double m_position = 0, m_duration = 0, m_volume = 0.75;
    QTimer m_loadTimeout;
    std::shared_ptr<std::atomic_bool> m_scanCancel;
    void openDirectory(const QString &path, const QString &root, const QString &revealChild = {});
    void transition(const QString &state);
    void reset();
    void maybeReady();
    void togglePlayback(const char *source);
    void fail(const QString &message);
    const aos::Track *track() const;
};
