#include "wavcache.h"
#include <QDebug>
#include <QFile>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#ifdef Q_OS_LINUX
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 WindowBytes = 20 * MiB;
constexpr qint64 MaxFileBytes = 8 * MiB;
constexpr qint64 FullWindowKiB = 128 * 1024;
constexpr qint64 MinimumKiB = 64 * 1024;

#ifdef Q_OS_LINUX
struct Fd {
    int value;
    ~Fd() { if (value >= 0) ::close(value); }
};
#endif
}

CachedWav::~CachedWav() {
#ifdef Q_OS_LINUX
    ::close(m_fd);
#endif
}

QString CachedWav::inputPath() const {
    return QStringLiteral("/proc/self/fd/%1").arg(m_fd);
}

bool CachedWav::Identity::operator==(const Identity &other) const {
    return device == other.device && inode == other.inode && size == other.size
        && modified == other.modified && modifiedNs == other.modifiedNs
        && changed == other.changed && changedNs == other.changedNs;
}

WavCache::WavCache(QObject *parent) : QObject(parent) {}
WavCache::~WavCache() { if (m_cancel) m_cancel->store(true); }

QStringList WavCache::window(const QVector<aos::Track> &tracks, int index) {
    QStringList result;
    if (index < 0 || index >= tracks.size()) return result;
    for (const int offset : {0, 1, -1, 2}) {
        const auto count = tracks.size();
        const QString &path = tracks[(index + offset + count) % count].path;
        if (!result.contains(path)) result.append(path);
    }
    return result;
}

void WavCache::select(QStringList paths, quint64 generation) {
    if (m_cancel) m_cancel->store(true);
    m_window = std::move(paths);
    m_generation = generation;
    m_selectPending = !m_window.isEmpty();
    m_prefetch = false;
    m_attempted.clear();
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (!m_window.contains(it.key())) it = m_entries.erase(it);
        else ++it;
    }
    schedule();
}

void WavCache::allowPrefetch(bool enabled) {
    m_prefetch = enabled;
    if (!enabled) {
        if (m_readingNeighbor && m_cancel) m_cancel->store(true);
        return;
    }
    QMetaObject::invokeMethod(this, [this] { schedule(); }, Qt::QueuedConnection);
}

void WavCache::clear() {
    if (m_cancel) m_cancel->store(true);
    m_window.clear();
    m_entries.clear();
    m_attempted.clear();
    m_selectPending = false;
    m_prefetch = false;
}

qint64 WavCache::liveBytes() {
    qint64 bytes = 0;
    for (auto it = m_allocations.begin(); it != m_allocations.end();) {
        if (const auto snapshot = it->lock()) {
            bytes += snapshot->m_identity.size;
            ++it;
        } else {
            it = m_allocations.erase(it);
        }
    }
    return bytes;
}

qint64 WavCache::availableKiB() const {
#ifdef Q_OS_LINUX
    QFile memory(QStringLiteral("/proc/meminfo"));
    if (memory.open(QIODevice::ReadOnly)) {
        while (true) {
            const QByteArray line = memory.readLine();
            if (line.isEmpty()) break;
            if (line.startsWith("MemAvailable:")) return line.simplified().split(' ').value(1).toLongLong();
        }
    }
#endif
    return 0;
}

void WavCache::schedule() {
    if (m_busy || m_window.isEmpty() || (!m_selectPending && !m_prefetch)) return;
    const bool focus = m_selectPending;
    const qint64 available = availableKiB();
    const QString current = m_window.first();
    if (available < FullWindowKiB) {
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if (it.key() != current) it = m_entries.erase(it);
            else ++it;
        }
    }
    QString path;
    if (focus) {
        path = current;
        m_selectPending = false;
    } else {
        if (available < FullWindowKiB) return;
        for (qsizetype i = 1; i < m_window.size(); ++i) {
            const auto &neighbor = m_window[i];
            if (!m_entries.contains(neighbor) && !m_attempted.contains(neighbor)) {
                path = neighbor;
                break;
            }
        }
        if (path.isEmpty()) return;
    }
    const qint64 budget = available >= FullWindowKiB ? WindowBytes : available >= MinimumKiB ? MaxFileBytes : 0;
    const qint64 limit = std::clamp(budget - liveBytes(), qint64(0), MaxFileBytes);
    if (!focus && limit == 0) return;
    const Snapshot cached = m_entries.value(path);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    m_busy = true;
    m_readingNeighbor = !focus;
    const auto generation = m_generation;
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, cancel, generation, path, focus] {
        const auto result = watcher->result();
        watcher->deleteLater();
        m_busy = false;
        m_readingNeighbor = false;
        if (result.snapshot && !result.hit) m_allocations.append(result.snapshot);
        if (!cancel->load() && generation == m_generation) {
            if (result.snapshot) m_entries.insert(path, result.snapshot);
            else m_entries.remove(path);
            m_attempted.insert(path);
            qInfo() << "WAV cache" << (result.hit ? "hit" : result.snapshot ? "filled" : "stream")
                    << path << "liveBytes" << liveBytes();
            if (focus) emit selected(generation, path, result.snapshot);
        }
        // Release the worker's result before budgeting the next copy.
        QMetaObject::invokeMethod(this, [this] { schedule(); }, Qt::QueuedConnection);
    });
    watcher->setFuture(QtConcurrent::run([path, cached, limit, cancel] { return read(path, cached, limit, *cancel); }));
}

WavCache::Result WavCache::read(const QString &path, Snapshot cached, qint64 limit,
                               const std::atomic_bool &cancelled) {
#ifdef Q_OS_LINUX
    if (cancelled.load() || (!cached && limit == 0)) return {};
    Fd input{::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
    struct stat status {};
    if (input.value < 0 || ::fstat(input.value, &status) != 0 || !S_ISREG(status.st_mode)) return {};
    const auto identityOf = [](const struct stat &s) {
        return CachedWav::Identity{quint64(s.st_dev), quint64(s.st_ino), s.st_size,
            s.st_mtim.tv_sec, s.st_mtim.tv_nsec, s.st_ctim.tv_sec, s.st_ctim.tv_nsec};
    };
    const auto identity = identityOf(status);
    if (cached && identity == cached->m_identity) return {std::move(cached), true};
    if (identity.size <= 0 || identity.size > limit) return {};
    Fd output{::memfd_create("aos-wav", MFD_CLOEXEC | MFD_ALLOW_SEALING)};
    if (output.value < 0) return {};
    char block[64 * 1024];
    qint64 remaining = identity.size;
    while (remaining > 0) {
        if (cancelled.load()) return {};
        const auto count = ::read(input.value, block, size_t(std::min(remaining, qint64(sizeof block))));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return {};
        for (ssize_t offset = 0; offset < count;) {
            const auto written = ::write(output.value, block + offset, size_t(count - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) return {};
            offset += written;
        }
        remaining -= count;
    }
    if (cancelled.load() || ::fstat(input.value, &status) != 0 || !(identityOf(status) == identity)
        || ::fcntl(output.value, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) < 0) return {};
    auto snapshot = Snapshot(new CachedWav(output.value, identity));
    output.value = -1;
    return {std::move(snapshot), false};
#else
    Q_UNUSED(path); Q_UNUSED(cached); Q_UNUSED(limit); Q_UNUSED(cancelled);
    return {};
#endif
}
