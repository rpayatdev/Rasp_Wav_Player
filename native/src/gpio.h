#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include <memory>

// Testable independently of Linux, libgpiod and wall-clock changes.
class ButtonDebouncer {
public:
    explicit ButtonDebouncer(bool initialHigh = true) : m_raw(initialHigh), m_stable(initialHigh) {}
    qint64 pressStartedAt() const { return m_lastPress; }
    bool sample(bool high, qint64 nowMs) {
        if (high != m_raw) {
            // Buffered kernel edges may describe a complete press that happened
            // while the GUI was busy. Settle the preceding interval first.
            const bool settled = m_raw != m_stable && nowMs - m_changedAt >= 12;
            const bool press = settled && m_stable && !m_raw;
            if (press) m_lastPress = m_changedAt;
            if (settled) m_stable = m_raw;
            m_raw = high; m_changedAt = nowMs;
            return press;
        }
        if (high == m_stable || nowMs - m_changedAt < 12) return false;
        const bool press = m_stable && !high;
        if (press) m_lastPress = m_changedAt;
        m_stable = high;
        return press;
    }
private:
    bool m_raw, m_stable;
    qint64 m_changedAt = 0;
    qint64 m_lastPress = 0;
};

class GpioButton final : public QObject {
    Q_OBJECT
public:
    explicit GpioButton(bool simulation, QObject *parent = nullptr);
    ~GpioButton() override;
    void start();
    void shutdown();
    Q_INVOKABLE void simulatePress();
signals:
    void pressed();
    void statusChanged(const QString &status);
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_simulation;
    QElapsedTimer m_clock;
    QTimer m_timer;
    ButtonDebouncer m_debouncer;
    void readEvents();
    int level() const;
    void readFailed();
    void deliverPress();
};
