#include "library.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <unicode/coll.h>
#include <algorithm>
#include <cmath>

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

static bool nameLess(const QString &left, const QString &right) {
    static const QRegularExpression token(QStringLiteral("[0-9]+|[^0-9]+"));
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

bool trackLess(const Track &a, const Track &b) {
    return nameLess(displayName(a), displayName(b));
}

DirectoryListing scanDirectory(const QString &path, const QString &root,
                               const std::shared_ptr<std::atomic_bool> &cancel) {
    DirectoryListing result;
    if (cancel->load()) return result;
    QFileInfo directory(path);
    const QString canonical = directory.canonicalFilePath();
    const auto readable = [&directory] {
        return directory.isDir() && directory.isReadable() && directory.isExecutable();
    };
    if (canonical.isEmpty() || !readable()) {
        result.error = QStringLiteral("Der Ordner „%1“ ist nicht lesbar.").arg(path);
        return result;
    }
    const QString rootPrefix = root.endsWith('/') ? root : root + '/';
    if (!root.isEmpty() && (canonical != path || (canonical != root && !canonical.startsWith(rootPrefix)))) {
        result.error = QStringLiteral("Der Ordner „%1“ ist kein regulärer Ordner im Stammordner.").arg(path);
        return result;
    }

    QDirIterator entries(canonical, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (!cancel->load() && entries.hasNext()) {
        entries.next();
        const QFileInfo file = entries.fileInfo();
        if (file.isSymLink()) continue;
        if (file.isDir()) result.folders.append({file.fileName(), file.absoluteFilePath()});
        else if (file.isFile() && file.suffix().compare(QStringLiteral("wav"), Qt::CaseInsensitive) == 0)
            result.tracks.append({file.fileName(), file.absoluteFilePath(), file.size()});
    }
    if (cancel->load()) return {};
    directory.refresh();
    if (!readable() || directory.canonicalFilePath() != canonical) {
        result.error = QStringLiteral("Der Ordner „%1“ ist nicht mehr lesbar.").arg(path);
        return result;
    }
    result.path = canonical;
    std::stable_sort(result.tracks.begin(), result.tracks.end(), trackLess);
    std::stable_sort(result.folders.begin(), result.folders.end(), [](const Folder &a, const Folder &b) {
        return nameLess(a.name, b.name);
    });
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
