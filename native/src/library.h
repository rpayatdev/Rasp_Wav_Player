#pragma once
#include <QString>
#include <QVector>
#include <atomic>
#include <memory>

namespace aos {
struct Track { QString name; QString path; qint64 size = 0; };
struct Folder { QString relativePath; QVector<Track> tracks; };
struct Library {
    QString rootPath;
    QString rootName;
    QVector<Folder> folders;
    QString error;
};
bool trackLess(const Track &a, const Track &b);
Library scanLibrary(const QString &path, const std::shared_ptr<std::atomic_bool> &cancel);
QString displayName(const Track &track);
QString formatTime(double seconds);
double mpvVolume(double linear);
}
