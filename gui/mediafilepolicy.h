#ifndef MEDIAFILEPOLICY_H
#define MEDIAFILEPOLICY_H
#include <QFileInfo>
#include <QRegExp>
#include <QStringList>
#include <QUrl>

// 5chan and future parsers may supply media files hosted outside 4cdn.org,
// with hyphens, query strings or WebP extensions. Never derive a directory
// from untrusted media metadata: all output names are basenames only.
namespace MediaFilePolicy {
inline bool isMedia(const QUrl &url) {
    if (!url.isValid() || (url.scheme() != "https" && url.scheme() != "http"))
        return false;
    const QString ext = QFileInfo(url.path()).suffix().toLower();
    static const QStringList supported = QStringList()
            << "jpg" << "jpeg" << "png" << "gif" << "webp"
            << "bmp" << "mp4" << "webm";
    return supported.contains(ext);
}

inline QString safeBasename(QString name) {
    name = QFileInfo(name.replace('\\', '/')).fileName();
    name.replace(QRegExp("[^A-Za-z0-9_. ()-]"), "_");
    while (name.startsWith('.')) name.remove(0, 1);
    return name.left(160);
}

inline QString filename(const QUrl &url, const QString &original, bool useOriginal) {
    if (useOriginal && !original.isEmpty())
        return safeBasename(original);

    // Retain existing 4chan filenames, whose numeric time ID is the file key.
    if (url.host().compare("i.4cdn.org", Qt::CaseInsensitive) == 0) {
        const QRegExp name("([A-Za-z0-9_]+\\.(jpg|jpeg|png|gif|webm|mp4))$",
                           Qt::CaseInsensitive);
        if (name.indexIn(url.path()) >= 0)
            return safeBasename(name.cap(1));
    }

    // Third-party filenames aren't globally unique, so the 5chan plugin
    // supplies post-CID-prefixed original names even with Original off.
    return safeBasename(original);
}
}
#endif
