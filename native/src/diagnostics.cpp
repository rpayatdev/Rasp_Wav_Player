#include "diagnostics.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSysInfo>
#include <cstdio>

DiagnosticsLog *DiagnosticsLog::s_instance = nullptr;
DiagnosticsLog::DiagnosticsLog(const QString &directory, QObject *parent) : QObject(parent) {
    QDir().mkpath(directory); m_path = directory + QStringLiteral("/native.log");
    m_clock.start(); s_instance = this; m_previous = qInstallMessageHandler(&DiagnosticsLog::message);
    m_timer.setInterval(1000); connect(&m_timer, &QTimer::timeout, this, &DiagnosticsLog::flush); m_timer.start();
}
DiagnosticsLog::~DiagnosticsLog() { m_timer.stop(); qInstallMessageHandler(m_previous); flush(); s_instance = nullptr; }
void DiagnosticsLog::message(QtMsgType type, const QMessageLogContext &, const QString &text) {
    auto *self = s_instance;
    if (!self) return;
    const QString line = QStringLiteral("%1 mono_ms=%2 level=%3 %4\n")
        .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs))
        .arg(self->m_clock.elapsed()).arg(int(type)).arg(text.left(8192));
    { QMutexLocker lock(&self->m_mutex);
      if (self->m_pending.size() >= 256) self->m_pending.removeFirst();
      self->m_pending.append(line); }
    if (type == QtFatalMsg) { self->flush(); std::abort(); }
}
void DiagnosticsLog::flush() {
    QStringList pending;
    { QMutexLocker lock(&m_mutex); pending.swap(m_pending); }
    if (pending.isEmpty()) return;
    if (QFileInfo(m_path).size() >= 2 * 1024 * 1024) {
        QFile::remove(m_path + QStringLiteral(".3"));
        for (int i = 2; i >= 1; --i) QFile::rename(m_path + '.' + QString::number(i), m_path + '.' + QString::number(i + 1));
        QFile::rename(m_path, m_path + QStringLiteral(".1"));
    }
    QFile file(m_path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append)) file.write(pending.join(QString()).toUtf8());
    else std::fprintf(stderr, "AOS: Diagnoseprotokoll nicht beschreibbar\n");
}
#ifdef Q_OS_LINUX
static QString read(const QString &path, qint64 limit = 32768) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(limit)) : QStringLiteral("nicht verfügbar");
}
static QString run(const QString &program, const QStringList &arguments) {
    QProcess process; process.start(program, arguments);
    if (!process.waitForStarted(1000)) return QStringLiteral("nicht verfügbar");
    if (!process.waitForFinished(2000)) { process.kill(); process.waitForFinished(1000); return QStringLiteral("Zeitüberschreitung"); }
    return QString::fromUtf8(process.readAllStandardOutput().left(131072))
        + QString::fromUtf8(process.readAllStandardError().left(8192));
}
#endif
QVariantMap DiagnosticsLog::systemSnapshot() {
    QVariantMap result{{"applicationVersion", QStringLiteral(AOS_VERSION)}, {"qtVersion", QString::fromLatin1(qVersion())},
        {"architecture", QSysInfo::currentCpuArchitecture()}, {"kernel", QSysInfo::kernelVersion()},
        {"operatingSystem", QSysInfo::prettyProductName()}, {"timestampUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
#ifdef Q_OS_LINUX
    result.insert("osRelease", read(QStringLiteral("/etc/os-release")));
    result.insert("memory", read(QStringLiteral("/proc/meminfo")));
    result.insert("load", read(QStringLiteral("/proc/loadavg")));
    result.insert("temperatureMilliC", read(QStringLiteral("/sys/class/thermal/thermal_zone0/temp")));
    result.insert("throttled", run(QStringLiteral("vcgencmd"), {QStringLiteral("get_throttled")}));
    result.insert("usb", run(QStringLiteral("lsusb"), {}));
    result.insert("alsa", run(QStringLiteral("aplay"), {QStringLiteral("-l")}));
    result.insert("pipewire", run(QStringLiteral("wpctl"), {QStringLiteral("status")}));
    result.insert("pulseDefaultSink", run(QStringLiteral("pactl"), {QStringLiteral("get-default-sink")}));
    result.insert("pulseStreams", run(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sink-inputs")}));
    result.insert("kernelLog", run(QStringLiteral("journalctl"), {QStringLiteral("-k"), QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("200"), QStringLiteral("--no-pager")}));
#endif
    return result;
}
bool DiagnosticsLog::writeReport(const QString &path, const QVariantMap &player) {
    auto report = systemSnapshot(); report.insert("player", player);
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(QJsonObject::fromVariantMap(report)).toJson()) >= 0 && file.commit();
}
