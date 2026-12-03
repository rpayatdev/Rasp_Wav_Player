#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDataStream>

inline bool fixtureFile(const QString &path, const QByteArray &bytes = "not audio") {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
inline QByteArray wave(int bits = 16, bool floating = false, int channels = 2, int rate = 44100, double duration = 0.3) {
    const int frames = int(rate * duration);
    const int size = frames * channels * (bits / 8);
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    out.writeRawData("RIFF", 4); out << quint32(size + 36); out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(floating ? 3 : 1) << quint16(channels) << quint32(rate)
        << quint32(rate * channels * bits / 8) << quint16(channels * bits / 8) << quint16(bits);
    out.writeRawData("data", 4); out << quint32(size);
    for (int frame = 0; frame < frames; ++frame) {
        for (int channel = 0; channel < channels; ++channel) {
            const qint32 sample = channel == 0 ? 8000 : -4000;
            if (floating) out << float(sample / 32768.0);
            else if (bits == 16) out << qint16(sample);
            else if (bits == 24) { const quint32 value = quint32(sample * 256); out << quint8(value) << quint8(value >> 8) << quint8(value >> 16); }
            else out << qint32(sample * 65536);
        }
    }
    return bytes;
}
