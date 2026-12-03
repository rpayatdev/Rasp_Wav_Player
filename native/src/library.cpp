#include "library.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <unicode/coll.h>
#include <algorithm>
#include <cmath>
#include <functional>

namespace aos {
QString displayName(const Track &track) { return track.name.section('/', -1); }

static int textCompare(const QString &a, const QString &b) {
    // Intl.Collator('de-DE', {sensitivity:'base'}), matching the kiosk locale.
    thread_local std::unique_ptr<icu::Collator> collator = [] {
        UErrorCode status = U_ZERO_ERROR;
        std::unique_ptr<icu::Collator> result(icu::Collator::createInstance(icu::Locale("de_DE"), status));
        if (U_FAILURE(status)) return std::unique_ptr<icu::Collator>();
        result->setStrength(icu::Collator::PRIMARY);
        return result;
    }();
    if (!collator) return QString::compare(a, b, Qt::CaseInsensitive);
    UErrorCode status = U_ZERO_ERROR;
    auto result = collator->compare(
        icu::UnicodeString(reinterpret_cast<const UChar *>(a.utf16()), int(a.size())),
        icu::UnicodeString(reinterpret_cast<const UChar *>(b.utf16()), int(b.size())), status);
    return U_FAILURE(status) ? QString::compare(a, b, Qt::CaseInsensitive) : int(result);
}

bool trackLess(const Track &a, const Track &b) {
    static const QRegularExpression token(QStringLiteral("[0-9]+|[^0-9]+"));
    const QString left = displayName(a), right = displayName(b);
    auto isDigit = [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); };
    const bool ld = !left.isEmpty() && isDigit(left[0]);
    const bool rd = !right.isEmpty() && isDigit(right[0]);
    if (ld != rd) return ld;
    auto li = token.globalMatch(left.toLower()), ri = token.globalMatch(right.toLower());
    while (li.hasNext() && ri.hasNext()) {
        const auto l = li.next().captured(), r = ri.next().captured();
        const bool ln = isDigit(l[0]), rn = isDigit(r[0]);
        if (ln != rn) return ln;
        if (ln) {
            // JS Number semantics, including leading-zero equivalence.
            const double lv = l.toDouble(), rv = r.toDouble();
            if (lv != rv) return lv < rv;
        } else {
            const int cmp = textCompare(l, r);
            if (cmp != 0) return cmp < 0;
        }
    }
    return !li.hasNext() && ri.hasNext();
}

Library scanLibrary(const QString &path, const std::shared_ptr<std::atomic_bool> &cancel) {
    Library result;
    const QFileInfo root(path);
    if (!root.isDir() || !root.isReadable()) {
        result.error = QStringLiteral("Das gewählte Verzeichnis ist nicht lesbar.");
        return result;
    }
    result.rootPath = root.canonicalFilePath();
    result.rootName = root.fileName().isEmpty() ? result.rootPath : root.fileName();
    std::function<void(const QString &, const QString &)> walk = [&](const QString &absolute, const QString &relative) {
        if (cancel->load()) return;
        const QFileInfo info(absolute);
        if (!info.isDir() || !info.isReadable() || !info.isExecutable()) {
            result.error = QStringLiteral("Verzeichnis nicht lesbar: %1").arg(relative);
            return;
        }
        const qsizetype folderIndex = result.folders.size();
        result.folders.append({relative, {}});
        QVector<QFileInfo> children;
        QDirIterator entries(absolute, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        while (entries.hasNext() && !cancel->load()) {
            entries.next();
            const QFileInfo file = entries.fileInfo();
            // Avoid cycles and escaping the selected library through symlinks.
            if (file.isSymLink()) continue;
            if (file.isDir()) children.append(file);
            else if (file.isFile() && file.suffix().compare(QStringLiteral("wav"), Qt::CaseInsensitive) == 0) {
                const QString name = relative.isEmpty() ? file.fileName() : relative + '/' + file.fileName();
                result.folders[folderIndex].tracks.append({name, file.absoluteFilePath(), file.size()});
            }
        }
        auto &tracks = result.folders[folderIndex].tracks;
        std::stable_sort(tracks.begin(), tracks.end(), trackLess);
        for (const auto &child : children) {
            if (!result.error.isEmpty() || cancel->load()) return;
            walk(child.absoluteFilePath(), relative.isEmpty() ? child.fileName() : relative + '/' + child.fileName());
        }
    };
    walk(result.rootPath, {});
    if (cancel->load()) return {};
    return result;
}

QString formatTime(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) return QStringLiteral("00:00");
    return QStringLiteral("%1:%2").arg(QString::number(std::floor(seconds / 60), 'f', 0).rightJustified(2, '0'))
        .arg(int(std::fmod(std::floor(seconds), 60)), 2, 10, QLatin1Char('0'));
}
double mpvVolume(double linear) {
    return std::isfinite(linear) ? 100.0 * std::cbrt(std::clamp(linear, 0.0, 1.0)) : 0.0;
}
}
