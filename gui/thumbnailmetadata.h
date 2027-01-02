#ifndef THUMBNAILMETADATA_H
#define THUMBNAILMETADATA_H

#include <QFileInfo>
#include <QListWidgetItem>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QRegExp>
#include <QSize>
#include <QHostAddress>

// Keep the actual disk path separate from its optional visual caption.
// Delete, reload, open and thumbnail-cache actions must never receive
// a caption containing the extension label.
namespace ThumbnailMetadata {

inline bool isVideo(const QString &path) {
    const QString extension = QFileInfo(path).suffix().toLower();
    return extension == QLatin1String("webm") ||
           extension == QLatin1String("mp4");
}

// Only fetch the tiny JPEG preview supplied by 4chan, never an arbitrary URL.
inline QUrl videoPreviewUrl(const QString &raw) {
    const QUrl url(raw);
    if (!url.isValid() || url.scheme() != QLatin1String("https") ||
            url.host().compare(QLatin1String("i.4cdn.org"), Qt::CaseInsensitive) != 0 ||
            url.port(-1) != -1 || url.hasQuery() || url.hasFragment() ||
            !QRegExp("^/[a-zA-Z0-9]+/[0-9]+s\\.jpg$").exactMatch(url.path()))
        return QUrl();
    return url;
}

// 5chan posts often use external image hosts. Only permit direct HTTPS
// image previews on public DNS names, never private networks or link pages.
inline QUrl externalVideoPreviewUrl(const QString &raw) {
    const QUrl url(raw);
    if (!url.isValid() || url.scheme() != QLatin1String("https") ||
            url.host().isEmpty() || !url.userInfo().isEmpty() ||
            url.hasFragment() || url.port(-1) != -1)
        return QUrl();
    const QString host = url.host().toLower();
    if (host == QLatin1String("localhost") ||
            host.endsWith(QLatin1String(".localhost")) ||
            host.endsWith(QLatin1String(".local")) ||
            host.endsWith(QLatin1String(".internal")) ||
            host.endsWith(QLatin1String(".lan")) ||
            !QHostAddress(host).isNull() ||
            host.startsWith(QLatin1String("i.4cdn.org.")))
        return QUrl();
    const QString ext = QFileInfo(url.path()).suffix().toLower();
    if (ext != QLatin1String("jpg") && ext != QLatin1String("jpeg") &&
            ext != QLatin1String("png") && ext != QLatin1String("webp"))
        return QUrl();
    return url;
}

inline QString label(const QString &path, bool showExtension, bool showPath) {
    QStringList lines;
    const QString extension = QFileInfo(path).suffix().toLower();
    if (showExtension && !extension.isEmpty())
        lines << QStringLiteral(".%1").arg(extension);
    if (showPath)
        lines << path;
    return lines.join(QLatin1String("\n"));
}

// Fixed icon size plus just enough room for the visible captions.
// Avoid storing long full paths in the cell's height calculation.
inline QSize gridCellSize(const QSize &iconSize, bool showExtension,
                         bool showPath, int lineSpacing) {
    const int lines = (showExtension ? 1 : 0) + (showPath ? 1 : 0);
    const int captionHeight = lines == 0
            ? 0 : 4 + lines * qMax(12, lineSpacing);
    return QSize(iconSize.width() + 16,
                 iconSize.height() + 8 + captionHeight);
}

inline QString filePath(const QListWidgetItem *item) {
    if (!item)
        return QString();
    const QString stored = item->data(Qt::UserRole).toString();
    return stored.isEmpty() ? item->text() : stored;
}

} // namespace ThumbnailMetadata

#endif // THUMBNAILMETADATA_H
