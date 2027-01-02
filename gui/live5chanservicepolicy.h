#ifndef LIVE5CHANSERVICEPOLICY_H
#define LIVE5CHANSERVICEPOLICY_H

#include <QRegExp>
#include <QUrl>
#include <QtGlobal>

// 5chan's local parser service aggregates current IPNS and reply pages.
// Unlike an ordinary HTTP document, /all may need to contact many live
// communities before its JSON is ready. Extend only this loopback service's
// initial timeout, leaving every external 4chan/download request unchanged.
namespace Live5chanServicePolicy {
inline bool isLiveService(const QUrl &url) {
    return url.scheme() == QLatin1String("http") &&
            url.host() == QLatin1String("127.0.0.1") &&
            QRegExp("^/[0-9a-f-]{36}/(board|all|thread)$")
                 .exactMatch(url.path());
}
inline int initialTimeoutMs(const QUrl &url,int ordinaryMs) {
    return isLiveService(url) ? qMax(ordinaryMs,115000) : ordinaryMs;
}
}
#endif
