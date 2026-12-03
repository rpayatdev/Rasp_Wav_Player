#pragma once
#include <QString>
#include <QVector>
#include <atomic>
#include <memory>

namespace aos {
struct Track { QString name; QString path; qint64 size = 0; };
struct Folder { QString name; QString path; };
struct DirectoryListing {
    QString path;
    QVector<Folder> folders;
    QVector<Track> tracks;
    QString error;
};
bool trackLess(const Track &a, const Track &b);
DirectoryListing scanDirectory(const QString &path, const QString &root,
                               const std::shared_ptr<std::atomic_bool> &cancel);
QString displayName(const Track &track);
QString formatTime(double seconds);
double mpvVolume(double linear);
}
