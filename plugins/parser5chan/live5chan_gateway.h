#ifndef LIVE5CHAN_GATEWAY_H
#define LIVE5CHAN_GATEWAY_H

#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QQueue>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QVector>
#include <functional>

namespace FivechanLive {
struct Board {
    QString code;
    QString address;
    QString publicKey;
};
QJsonObject normalizePost(const QJsonObject &record, const QString &address);
QJsonArray boardPosts(const QJsonObject &community, const QString &address);
QJsonObject firstPostPage(const QJsonObject &community);
}

class Live5chanGateway : public QObject {
public:
    using Reply = std::function<void(bool, const QJsonObject &, const QString &)>;
    static Live5chanGateway *instance();
    bool ready() const;
    QUrl urlFor(const QString &kind, const QString &value = QString(),
                const QString &board = QString(), bool catalog = false) const;
    QVector<FivechanLive::Board> boardsFor(const QString &codeOrAddress) const;
    QStringList boardCodes() const;
    QString codeForBoard(const QString &codeOrAddress) const;
    // Exposed for live regression tests and diagnostics.
    int activeRequests() const { return activeNetworkRequests; }
    int queuedRequests() const { return pendingRequests.size(); }
    // Requests have a Qt owner: closing a tab cancels its outstanding work.
    void fetchJson(const QString &relativePath, QObject *owner, const Reply &callback);
    void respond(const QPointer<QTcpSocket> &socket, int code, const QJsonObject &json);

private:
    explicit Live5chanGateway(QObject *parent);
    void incoming();
    void dispatch(const QPointer<QTcpSocket> &socket, const QUrl &url);
    struct NetworkJob {
        QString path;
        QPointer<QObject> owner;
        Reply callback;
        int gatewayIndex;
    };
    void pumpRequests();
    void startNetworkAttempt(const NetworkJob &job);
    void networkJobFinished();
    QQueue<NetworkJob> pendingRequests;
    int activeNetworkRequests;
    QTcpServer server;
    QNetworkAccessManager network;
    QString token;
    QVector<FivechanLive::Board> boards;
};
#endif
