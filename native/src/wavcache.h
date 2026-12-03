#pragma once

#include "library.h"
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <memory>

class CachedWav {
public:
    ~CachedWav();
    CachedWav(const CachedWav &) = delete;
    CachedWav &operator=(const CachedWav &) = delete;
    QString inputPath() const;

private:
    friend class WavCache;
    struct Identity {
        quint64 device, inode;
        qint64 size, modified, modifiedNs, changed, changedNs;
        bool operator==(const Identity &other) const;
    };
    CachedWav(int fd, Identity identity) : m_fd(fd), m_identity(identity) {}
    int m_fd;
    Identity m_identity;
};

class WavCache : public QObject {
    Q_OBJECT
public:
    using Snapshot = std::shared_ptr<const CachedWav>;
    explicit WavCache(QObject *parent = nullptr);
    ~WavCache() override;
    static QStringList window(const QVector<aos::Track> &tracks, int index);
    void select(QStringList paths, quint64 generation);
    void allowPrefetch(bool enabled);
    void clear();
    qint64 liveBytes();

signals:
    void selected(quint64 generation, const QString &path, const Snapshot &snapshot);

protected:
    virtual qint64 availableKiB() const;

private:
    struct Result { Snapshot snapshot; bool hit = false; };
    static Result read(const QString &path, Snapshot cached, qint64 limit,
                       const std::atomic_bool &cancelled);
    bool m_busy = false;
    bool m_readingNeighbor = false;
    bool m_prefetch = false;
    bool m_selectPending = false;
    quint64 m_generation = 0;
    QStringList m_window;
    QHash<QString, Snapshot> m_entries;
    QVector<std::weak_ptr<const CachedWav>> m_allocations;
    QSet<QString> m_attempted;
    std::shared_ptr<std::atomic_bool> m_cancel;
    void schedule();
};
