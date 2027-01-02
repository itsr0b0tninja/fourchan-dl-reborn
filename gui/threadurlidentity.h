#ifndef THREADURLIDENTITY_H
#define THREADURLIDENTITY_H

#include <QString>
#include <QUrl>

// A URL fragment is a post anchor on 4chan, but is the ENTIRE navigation
// route on 5chan.app (#/board/thread/CID). Dropping it falsely identifies
// every 5chan thread as the same tab, preventing board overview discovery.
namespace ThreadUrlIdentity {

inline QString key(const QString &raw) {
    const QString trimmed = raw.trimmed();
    const QUrl url(trimmed);
    if (!url.isValid() || url.host().isEmpty())
        return trimmed;

    if (url.host().compare(QLatin1String("5chan.app"), Qt::CaseInsensitive) == 0)
        return url.toString(QUrl::FullyEncoded);

    QUrl withoutPostAnchor = url;
    withoutPostAnchor.setFragment(QString());
    return withoutPostAnchor.toString(QUrl::FullyEncoded);
}

} // namespace ThreadUrlIdentity
#endif
