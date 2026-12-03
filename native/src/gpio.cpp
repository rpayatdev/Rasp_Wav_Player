#include "gpio.h"
#include <QDebug>
#include <QSocketNotifier>
#ifdef AOS_HAS_GPIO
#include <gpiod.h>
#include <fcntl.h>
#include <cerrno>
#endif

struct GpioButton::Impl {
    QSocketNotifier *notifier = nullptr;
#ifdef AOS_HAS_GPIO
    gpiod_chip *chip = nullptr;
#ifdef AOS_GPIOD_V2
    gpiod_line_request *request = nullptr;
    gpiod_edge_event_buffer *events = nullptr;
#else
    gpiod_line *line = nullptr;
#endif
#endif
};
GpioButton::GpioButton(bool simulation, QObject *parent)
    : QObject(parent), m_impl(std::make_unique<Impl>()), m_simulation(simulation) {
    m_timer.setSingleShot(true); m_timer.setInterval(12); m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // Drain timestamped edges before sampling the current pin: otherwise a
        // timer delayed by rendering could mistake an old bounce for a hold.
        readEvents();
        if (!m_impl->notifier) return;
        const int value = level();
        if (value < 0) { readFailed(); return; }
        if (m_debouncer.sample(value != 0, m_clock.msecsSinceReference() + m_clock.elapsed())) {
            deliverPress();
        }
    });
}
GpioButton::~GpioButton() { shutdown(); }
void GpioButton::start() {
    if (m_simulation) { emit statusChanged(QStringLiteral("Simulation")); return; }
#ifdef AOS_HAS_GPIO
    const QByteArray device = qEnvironmentVariable("AOS_GPIO_CHIP", QStringLiteral("/dev/gpiochip0")).toLocal8Bit();
    m_impl->chip = gpiod_chip_open(device.constData());
    if (!m_impl->chip) { readFailed(); return; }
    int fd = -1;
#ifdef AOS_GPIOD_V2
    auto *settings = gpiod_line_settings_new();
    auto *config = gpiod_line_config_new();
    auto *requestConfig = gpiod_request_config_new();
    const unsigned int offset = 27;
    if (!settings || !config || !requestConfig) {
        if (settings) gpiod_line_settings_free(settings);
        if (config) gpiod_line_config_free(config);
        if (requestConfig) gpiod_request_config_free(requestConfig);
        readFailed(); return;
    }
    gpiod_line_settings_set_direction(settings, GPIOD_LINE_DIRECTION_INPUT);
    gpiod_line_settings_set_bias(settings, GPIOD_LINE_BIAS_PULL_UP);
    gpiod_line_settings_set_edge_detection(settings, GPIOD_LINE_EDGE_BOTH);
    gpiod_line_settings_set_event_clock(settings, GPIOD_LINE_CLOCK_MONOTONIC);
    gpiod_request_config_set_consumer(requestConfig, "aos-wav-player");
    const int added = gpiod_line_config_add_line_settings(config, &offset, 1, settings);
    if (added == 0) m_impl->request = gpiod_chip_request_lines(m_impl->chip, requestConfig, config);
    gpiod_line_settings_free(settings); gpiod_line_config_free(config); gpiod_request_config_free(requestConfig);
    if (!m_impl->request) { readFailed(); return; }
    m_impl->events = gpiod_edge_event_buffer_new(16);
    if (!m_impl->events) { readFailed(); return; }
    fd = gpiod_line_request_get_fd(m_impl->request);
#else
    m_impl->line = gpiod_chip_get_line(m_impl->chip, 27);
    if (!m_impl->line || gpiod_line_request_both_edges_events_flags(
        m_impl->line, "aos-wav-player", GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP) < 0) { readFailed(); return; }
    fd = gpiod_line_event_get_fd(m_impl->line);
#endif
    if (fd < 0 || fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) { readFailed(); return; }
    const int initial = level();
    if (initial < 0) { readFailed(); return; }
    m_debouncer = ButtonDebouncer(initial != 0); m_clock.start();
    m_impl->notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_impl->notifier, &QSocketNotifier::activated, this, [this] { readEvents(); });
    qInfo() << "GPIO requested" << device << "BCM 27 pull-up debounce 12ms";
    emit statusChanged(QStringLiteral("verbunden"));
#else
    emit statusChanged(QStringLiteral("nicht verfügbar"));
#endif
}
int GpioButton::level() const {
#ifdef AOS_HAS_GPIO
#ifdef AOS_GPIOD_V2
    return m_impl->request ? gpiod_line_request_get_value(m_impl->request, 27) : -1;
#else
    return m_impl->line ? gpiod_line_get_value(m_impl->line) : -1;
#endif
#else
    return -1;
#endif
}
void GpioButton::readEvents() {
#ifdef AOS_HAS_GPIO
    for (;;) {
#ifdef AOS_GPIOD_V2
        const int count = gpiod_line_request_read_edge_events(m_impl->request, m_impl->events, 16);
        if (count < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN) readFailed();
            break;
        }
        for (int i = 0; i < count; ++i) {
            auto *event = gpiod_edge_event_buffer_get_event(m_impl->events, i);
            const bool high = gpiod_edge_event_get_event_type(event) == GPIOD_EDGE_EVENT_RISING_EDGE;
            const qint64 timeMs = qint64(gpiod_edge_event_get_timestamp_ns(event) / 1000000);
            if (m_debouncer.sample(high, timeMs)) deliverPress();
        }
        if (count == 0) break;
#else
        gpiod_line_event event{};
        if (gpiod_line_event_read_fd(gpiod_line_event_get_fd(m_impl->line), &event) < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN) readFailed();
            break;
        }
        const qint64 timeMs = qint64(event.ts.tv_sec) * 1000 + event.ts.tv_nsec / 1000000;
        if (m_debouncer.sample(event.event_type == GPIOD_LINE_EVENT_RISING_EDGE, timeMs)) deliverPress();
#endif
        m_timer.start();
    }
#endif
}
void GpioButton::deliverPress() {
    const auto now = m_clock.msecsSinceReference() + m_clock.elapsed();
    qInfo() << "GPIO press edge_mono_ms" << m_debouncer.pressStartedAt()
            << "dispatch_ms" << now - m_debouncer.pressStartedAt();
    emit pressed();
}
void GpioButton::readFailed() {
    qWarning() << "GPIO request/read failed; check BCM 27, chip and gpio group permissions";
    shutdown(); emit statusChanged(QStringLiteral("Fehler"));
}
void GpioButton::simulatePress() { if (m_simulation) emit pressed(); }
void GpioButton::shutdown() {
    m_timer.stop();
    delete m_impl->notifier; m_impl->notifier = nullptr;
#ifdef AOS_HAS_GPIO
#ifdef AOS_GPIOD_V2
    if (m_impl->events) gpiod_edge_event_buffer_free(m_impl->events);
    if (m_impl->request) gpiod_line_request_release(m_impl->request);
    m_impl->events = nullptr; m_impl->request = nullptr;
#else
    if (m_impl->line) gpiod_line_release(m_impl->line);
    m_impl->line = nullptr;
#endif
    if (m_impl->chip) gpiod_chip_close(m_impl->chip);
    m_impl->chip = nullptr;
#endif
}
