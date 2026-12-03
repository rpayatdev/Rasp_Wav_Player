#pragma once
#include <QObject>
#include <QMutex>
#include <QTimer>
#include <QElapsedTimer>
#include <QVariantMap>

class DiagnosticsLog final : public QObject {
    Q_OBJECT
public:
    explicit DiagnosticsLog(const QString &directory, QObject *parent = nullptr);
    ~DiagnosticsLog() override;
    void flush();
    static QVariantMap systemSnapshot();
    static bool writeReport(const QString &path, const QVariantMap &player);
private:
    QString m_path;
    QMutex m_mutex;
    QStringList m_pending;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QtMessageHandler m_previous = nullptr;
    static DiagnosticsLog *s_instance;
    static void message(QtMsgType type, const QMessageLogContext &, const QString &text);
};
