#include "live5chan_gateway.h"
#include <QCoreApplication>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QRegExp>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <QUrlQuery>
#include <algorithm>

namespace {
const QStringList gateways = QStringList()
        << "https://gateway.routing.lol"
        << "https://ipfsgateway.xyz"
        << "https://gateway.routerofbitsocial.xyz";
bool validCid(const QString &s) {
    return QRegExp("^(Qm[1-9A-HJ-NP-Za-km-z]{44}|bafy[a-z2-7]{20,110})$").exactMatch(s);
}
bool validKey(const QString &s) {
    return QRegExp("^[a-zA-Z0-9]{20,120}$").exactMatch(s);
}
int number(const QJsonValue &v) { return v.isDouble() ? v.toInt() : 0; }
bool flag(const QJsonObject &a, const QJsonObject &b, const QString &key) {
    return a.value(key).toBool() || b.value(key).toBool();
}
QJsonObject pageFromPages(const QJsonObject &pages) {
    for (const QString &sort : QStringList() << "active" << "new" << "hot" << "best" << "old")
        if (pages.value(sort).isObject())
            return pages.value(sort).toObject();
    for (auto it=pages.constBegin(); it!=pages.constEnd(); ++it)
        if (it.value().isObject()) return it.value().toObject();
    return QJsonObject();
}
QString firstPageCid(const QJsonObject &pages) {
    const QJsonObject cids=pages.value("pageCids").toObject();
    for (const QString &sort : QStringList() << "new" << "active" << "old" << "best") {
        const QString cid=cids.value(sort).toString();
        if (validCid(cid)) return cid;
    }
    return QString();
}
QString replyNextCid(const QJsonObject &page) {
    const QString next=page.value("nextCid").toString();
    return validCid(next) ? next : QString();
}
QString boardAddress(const QJsonObject &root, const QString &fallback) {
    const QString name=root.value("name").toString();
    return name.isEmpty() ? fallback : name;
}
struct EntryPage { QJsonObject page; QString address; };
}

namespace FivechanLive {
QJsonObject firstPostPage(const QJsonObject &community) {
    const QJsonObject posts=community.value("posts").toObject();
    return pageFromPages(posts.value("pages").toObject());
}
QJsonObject normalizePost(const QJsonObject &record, const QString &address) {
    const QJsonObject signedPost=record.value("comment").toObject();
    const QJsonObject update=record.value("commentUpdate").toObject();
    const QString cid=update.value("cid").toString();
    if (!validCid(cid) || signedPost.isEmpty()) return QJsonObject();
    const QJsonObject edit=update.value("edit").toObject();
    QJsonObject item;
    item.insert("cid",cid);
    item.insert("community_address",address);
    item.insert("title",signedPost.value("title"));
    item.insert("content",signedPost.value("content"));
    item.insert("link",signedPost.value("link"));
    item.insert("thumbnail_url",signedPost.value("thumbnailUrl"));
    item.insert("timestamp",signedPost.value("timestamp"));
    item.insert("depth",signedPost.value("depth"));
    item.insert("archived",flag(signedPost,update,"archived") ? 1 : 0);
    item.insert("removed",flag(signedPost,update,"removed") ? 1 : 0);
    item.insert("deleted",(flag(signedPost,update,"deleted") || edit.value("deleted").toBool()) ? 1 : 0);
    item.insert("pendingApproval",flag(signedPost,update,"pendingApproval") ? 1 : 0);
    item.insert("takedown",0);
    const int activity=qMax(number(signedPost.value("timestamp")),
                            number(update.value("lastReplyTimestamp")));
    item.insert("activity_time",activity);
    return item;
}
QJsonArray boardPosts(const QJsonObject &community, const QString &address) {
    QJsonArray found;
    const QJsonObject page=firstPostPage(community);
    const QJsonArray entries=page.value("comments").toArray();
    for (const QJsonValue &value : entries) {
        if (!value.isObject()) continue;
        const QJsonObject post=normalizePost(value.toObject(),address);
        if (post.isEmpty() || number(post.value("depth")) != 0
                || number(post.value("archived")) || number(post.value("removed"))
                || number(post.value("deleted")) || number(post.value("pendingApproval")))
            continue;
        found.append(post);
    }
    return found;
}
}

class LiveAllScan : public QObject {
public:
    LiveAllScan(Live5chanGateway *gateway, QPointer<QTcpSocket> socket,
                const QStringList &selection)
        : QObject(gateway), gateway(gateway), client(socket),
          active(0), next(0), done(0), failed(0), ended(false) {
        const QStringList available=gateway->boardCodes();
        if (selection.isEmpty()) codes=available;
        else for (const QString &code : selection)
            if (available.contains(code) && !codes.contains(code)) codes.append(code);
    }
    void start() {
        if (client) QObject::connect(client.data(), &QTcpSocket::disconnected,
                                     this, [this]() {
            ended=true;
            deleteLater();
        });
        // Do not run an old /all scan across multiple normal rescan ticks.
        QTimer::singleShot(25000,this,[this]() { finish(); });
        launch();
    }
private:
    void launch() {
        while (!ended && active < 9 && next < codes.size()) {
            const QString code=codes.at(next++);
            ++active;
            fetchCandidate(code,0);
        }
        if (!ended && active==0 && next>=codes.size()) finish();
    }
    void fetchCandidate(const QString &code, int candidateIndex) {
        const QVector<FivechanLive::Board> options=gateway->boardsFor(code);
        if (candidateIndex >= options.size()) { ++failed; completeOne(); return; }
        const FivechanLive::Board board=options.at(candidateIndex);
        if (!validKey(board.publicKey)) { fetchCandidate(code,candidateIndex+1); return; }
        const QPointer<LiveAllScan> guard(this);
        gateway->fetchJson("/ipns/"+board.publicKey,this,
                [guard,code,candidateIndex,board](bool ok,const QJsonObject &json,const QString &) {
            if (!guard || guard->ended) return;
            LiveAllScan *self=guard.data();
            if (!ok || !json.value("posts").isObject()) {
                self->fetchCandidate(code,candidateIndex+1);
                return;
            }
            const QJsonArray list=FivechanLive::boardPosts(json,boardAddress(json,board.address));
            for (const QJsonValue &p : list) {
                const QJsonObject entry=p.toObject();
                const QString cid=entry.value("cid").toString();
                if (!self->seen.contains(cid)) { self->seen.insert(cid); self->results.append(entry); }
            }
            self->completeOne();
        });
    }
    void completeOne() { ++done; --active; launch(); }
    void finish() {
        if (ended) return;
        ended=true;
        QVector<QJsonObject> sorted=results;
        std::sort(sorted.begin(),sorted.end(),[](const QJsonObject &a,const QJsonObject &b) {
            return number(a.value("activity_time")) > number(b.value("activity_time"));
        });
        QJsonArray items;
        // First page only. Reborn owns the rescan interval and tab creation.
        const int limit = 15;
        for (int i=0;i<sorted.size() && i<limit;i++) items.append(sorted.at(i));
        QJsonObject result;
        result.insert("posts",items);
        result.insert("source","bitsocial-live");
        result.insert("total",sorted.size());
        result.insert("boards_checked",done);
        result.insert("boards_failed",failed);
        if (!done || (results.isEmpty() && failed==done))
            gateway->respond(client,503,QJsonObject{{"error","No live 5chan boards responded"}});
        else
            gateway->respond(client,200,result);
        deleteLater();
    }
    Live5chanGateway *gateway;
    QPointer<QTcpSocket> client;
    QStringList codes;
    int active,next,done,failed;
    bool ended;
    QSet<QString> seen;
    QVector<QJsonObject> results;
};

class LiveThreadScan : public QObject {
public:
    LiveThreadScan(Live5chanGateway *gateway,QPointer<QTcpSocket> socket,
                   const QString &board,const QString &cid)
        : QObject(gateway), gateway(gateway),client(socket),board(board),cid(cid),
          pagesRead(0),replyPagesRead(0),finished(false) {}
    void start() {
        if (client) QObject::connect(client.data(), &QTcpSocket::disconnected,
                                     this, [this]() {
            finished=true;
            deleteLater();
        });
        const QVector<FivechanLive::Board> matching=gateway->boardsFor(board);
        if (matching.isEmpty() || !validKey(matching.first().publicKey)) { fail(404,"Unknown 5chan board"); return; }
        address=matching.first().address;
        const QPointer<LiveThreadScan> guard(this);
        gateway->fetchJson("/ipns/"+matching.first().publicKey,this,
                [guard](bool ok,const QJsonObject &json,const QString &error) {
            if (!guard || guard->finished) return;
            if (!ok) { guard->fail(503,error); return; }
            guard->address=boardAddress(json,guard->address);
            guard->scanPosts(FivechanLive::firstPostPage(json));
        });
    }
private:
    void scanPosts(const QJsonObject &page) {
        if (++pagesRead>35) { fail(404,"Thread not found in live board"); return; }
        for (const QJsonValue &v : page.value("comments").toArray()) {
            const QJsonObject record=v.toObject();
            const QJsonObject update=record.value("commentUpdate").toObject();
            if (update.value("cid").toString()==cid) {
                root=FivechanLive::normalizePost(record,address);
                if (root.isEmpty() || root.value("removed").toInt() || root.value("deleted").toInt() ||
                        root.value("archived").toInt()) {
                    fail(404,"Thread is not live or is removed"); return;
                }
                collectReplies(update.value("replies").toObject());
                return;
            }
        }
        const QString next=replyNextCid(page);
        if (next.isEmpty()) { fail(404,"Thread not found on live board"); return; }
        const QPointer<LiveThreadScan> guard(this);
        gateway->fetchJson("/ipfs/"+next,this,
                [guard](bool ok,const QJsonObject &json,const QString &error) {
            if (!guard || guard->finished) return;
            if (!ok) { guard->fail(503,error); return; }
            guard->scanPosts(json);
        });
    }
    void queuePages(const QJsonObject &pages) {
        const QString cid=firstPageCid(pages);
        if (!cid.isEmpty() && !pagesSeen.contains(cid)) {
            pagesSeen.insert(cid);
            remaining.enqueue(cid);
        }
        const QJsonObject preloaded=pageFromPages(pages.value("pages").toObject());
        if (!preloaded.isEmpty()) collectPage(preloaded,0);
    }
    void collectEntries(const QJsonArray &arr,int depth) {
        if (depth>10) return;
        for (const QJsonValue &v : arr) {
            const QJsonObject record=v.toObject();
            const QJsonObject mapped=FivechanLive::normalizePost(record,address);
            const QString itemCid=mapped.value("cid").toString();
            if (!mapped.isEmpty() && itemCid!=cid && !replySeen.contains(itemCid)) {
                replySeen.insert(itemCid);
                if (replySeen.size()<3000) replies.append(mapped);
            }
            const QJsonObject update=record.value("commentUpdate").toObject();
            const QJsonObject nested=update.value("replies").toObject();
            if (!nested.isEmpty()) {
                const QJsonObject preload=pageFromPages(nested.value("pages").toObject());
                if (!preload.isEmpty()) collectEntries(preload.value("comments").toArray(),depth+1);
                const QString nextCid=firstPageCid(nested);
                if (!nextCid.isEmpty() && !pagesSeen.contains(nextCid) && remaining.size()<120) {
                    pagesSeen.insert(nextCid);
                    remaining.enqueue(nextCid);
                }
            }
        }
    }
    void collectPage(const QJsonObject &page,int depth) {
        collectEntries(page.value("comments").toArray(),depth);
        const QString next=replyNextCid(page);
        if (!next.isEmpty() && !pagesSeen.contains(next) && remaining.size()<120) {
            pagesSeen.insert(next);
            remaining.enqueue(next);
        }
    }
    void collectReplies(const QJsonObject &repliesObject) {
        queuePages(repliesObject);
        nextReplyPage();
    }
    void nextReplyPage() {
        if (remaining.isEmpty() || ++replyPagesRead>80 || replySeen.size()>=3000) {
            done();return;
        }
        const QString pageCid=remaining.dequeue();
        const QPointer<LiveThreadScan> guard(this);
        gateway->fetchJson("/ipfs/"+pageCid,this,
                [guard](bool ok,const QJsonObject &json,const QString &) {
            if (!guard || guard->finished) return;
            if (ok) guard->collectPage(json,0);
            guard->nextReplyPage();
        });
    }
    void done() {
        if (finished) return;
        finished=true;
        QJsonObject output;
        output.insert("post",root);
        output.insert("replies",replies);
        output.insert("source","bitsocial-live");
        output.insert("reply_count",replies.size());
        gateway->respond(client,200,output);
        deleteLater();
    }
    void fail(int status,const QString &message) {
        if (finished) return;
        finished=true;
        gateway->respond(client,status,QJsonObject{{"error",message}});
        deleteLater();
    }
    Live5chanGateway *gateway;
    QPointer<QTcpSocket> client;
    QString board,cid,address;
    int pagesRead,replyPagesRead;
    bool finished;
    QJsonObject root;
    QJsonArray replies;
    QQueue<QString> remaining;
    QSet<QString> pagesSeen,replySeen;
};

Live5chanGateway *Live5chanGateway::instance() {
    static Live5chanGateway *service=new Live5chanGateway(QCoreApplication::instance());
    return service;
}
Live5chanGateway::Live5chanGateway(QObject *parent)
    : QObject(parent),activeNetworkRequests(0),network(this),
      token(QUuid::createUuid().toString(QUuid::WithoutBraces)) {
    QFile resource(":/fivechan/boards-live.json");
    if (resource.open(QIODevice::ReadOnly)) {
        const QJsonArray directories=QJsonDocument::fromJson(resource.readAll()).object()
                .value("directories").toArray();
        for (const QJsonValue &value : directories) {
            const QJsonObject dir=value.toObject();
            const QString code=dir.value("code").toString();
            for (const QJsonValue &b : dir.value("boards").toArray()) {
                const QJsonObject item=b.toObject();
                FivechanLive::Board board;
                board.code=code; board.address=item.value("address").toString().toLower();
                board.publicKey=item.value("publicKey").toString();
                if (!board.code.isEmpty() && !board.address.isEmpty() && validKey(board.publicKey))
                    boards.append(board);
            }
        }
    }
    server.listen(QHostAddress::LocalHost,0);
    connect(&server,&QTcpServer::newConnection,this,[this]() { incoming(); });
}
bool Live5chanGateway::ready() const { return server.isListening() && !boards.isEmpty(); }
QString Live5chanGateway::codeForBoard(const QString &codeOrAddress) const {
    const QString key = codeOrAddress.trimmed().toLower();
    for (const auto &board : boards)
        if (board.address == key || board.code == key)
            return board.code;
    return QString();
}
QStringList Live5chanGateway::boardCodes() const {
    QStringList found;
    for (const auto &b : boards) if (!found.contains(b.code)) found.append(b.code);
    return found;
}
QVector<FivechanLive::Board> Live5chanGateway::boardsFor(const QString &codeOrAddress) const {
    QVector<FivechanLive::Board> list;
    const QString key=codeOrAddress.toLower();
    for (const auto &b : boards)
        if (b.code==key || b.address==key) list.append(b);
    return list;
}
QUrl Live5chanGateway::urlFor(const QString &kind,const QString &value,
                             const QString &board,bool catalog) const {
    if (!ready()) return QUrl();
    QUrl url;
    url.setScheme("http");
    url.setHost("127.0.0.1");
    url.setPort(server.serverPort());
    url.setPath("/"+token+"/"+kind);
    QUrlQuery query;
    if (!value.isEmpty()) query.addQueryItem(kind=="board" ? "code" : "cid",value);
    if (!board.isEmpty()) query.addQueryItem("board",board);
    if (catalog) query.addQueryItem("catalog","1");
    url.setQuery(query);
    return url;
}
void Live5chanGateway::fetchJson(const QString &relativePath, QObject *owner,
                                 const Reply &callback) {
    if (!owner) return;
    if (!QRegExp("^/(ipns|ipfs)/[A-Za-z0-9]+$").exactMatch(relativePath)) {
        callback(false,QJsonObject(),"Invalid Bitsocial content address");
        return;
    }
    NetworkJob job;
    job.path=relativePath;
    job.owner=owner;
    job.callback=callback;
    job.gatewayIndex=0;
    pendingRequests.enqueue(job);
    pumpRequests();
}

void Live5chanGateway::pumpRequests() {
    // Bound the plugin's separate live connections; the application's normal
    // download manager already limits actual attachment transfers.
    static const int maxLiveRequests=6;
    while (activeNetworkRequests<maxLiveRequests && !pendingRequests.isEmpty()) {
        const NetworkJob job=pendingRequests.dequeue();
        if (!job.owner) continue;
        ++activeNetworkRequests;
        startNetworkAttempt(job);
    }
}

void Live5chanGateway::networkJobFinished() {
    activeNetworkRequests=qMax(0,activeNetworkRequests-1);
    pumpRequests();
}

void Live5chanGateway::startNetworkAttempt(const NetworkJob &job) {
    if (!job.owner) { networkJobFinished(); return; }
    if (job.gatewayIndex>=gateways.size()) {
        if (job.owner) job.callback(false,QJsonObject(),"Live Bitsocial gateways unavailable");
        networkJobFinished();
        return;
    }

    QNetworkRequest req(QUrl(gateways.at(job.gatewayIndex)+job.path));
    req.setRawHeader("Accept","application/json");
    req.setRawHeader("Cache-Control","no-cache");
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(8);
    QNetworkReply *reply=network.get(req);
    QTimer::singleShot(15000,reply,[reply]() {
        if (reply->isRunning()) reply->abort();
    });
    // Reborn may close a tab while an IPNS/IPFS request is still active.
    QObject::connect(job.owner.data(), &QObject::destroyed, reply, [reply]() {
        if (reply->isRunning()) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,job]() {
        const QByteArray data=reply->readAll();
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool transport=reply->error()==QNetworkReply::NoError
                && status>=200 && status<300;
        QJsonParseError error;
        const QJsonDocument json=QJsonDocument::fromJson(data,&error);
        const bool valid=transport && error.error==QJsonParseError::NoError
                && json.isObject();
        reply->deleteLater();

        // Never call a scanner or socket that has been destroyed.
        if (!job.owner) { networkJobFinished(); return; }
        if (!valid && job.gatewayIndex+1<gateways.size()) {
            NetworkJob retry=job;
            ++retry.gatewayIndex;
            startNetworkAttempt(retry);
            return;
        }
        // Free the slot before the callback: it may enqueue another page,
        // close the socket or schedule the scanner for destruction.
        activeNetworkRequests=qMax(0,activeNetworkRequests-1);
        if (job.owner) {
            if (valid) job.callback(true,json.object(),QString());
            else job.callback(false,QJsonObject(),
                    QString("Live gateway request failed: %1 (%2)")
                    .arg(job.path).arg(status));
        }
        pumpRequests();
    });
}

void Live5chanGateway::respond(const QPointer<QTcpSocket> &socket,int code,
                               const QJsonObject &json) {
    if (!socket) return;
    const QByteArray data=QJsonDocument(json).toJson(QJsonDocument::Compact);
    const QByteArray reason=code==200 ? "OK" : code==404 ? "Not Found" : "Service Unavailable";
    QByteArray head="HTTP/1.1 "+QByteArray::number(code)+" "+reason+"\r\n"
            "Content-Type: application/json\r\n"
            "Cache-Control: no-store\r\n"
            "Connection: close\r\n"
            "Content-Length: "+QByteArray::number(data.size())+"\r\n\r\n";
    socket->write(head);
    socket->write(data);
    socket->disconnectFromHost();
}
void Live5chanGateway::incoming() {
    while (server.hasPendingConnections()) {
        QTcpSocket *socket=server.nextPendingConnection();
        connect(socket,&QTcpSocket::disconnected,socket,&QTcpSocket::deleteLater);
        connect(socket,&QTcpSocket::readyRead,this,[this,socket]() {
            if (socket->property("handled").toBool()) { socket->readAll();return; }
            QByteArray raw=socket->property("requestBuffer").toByteArray()+socket->readAll();
            if (raw.size()>8192) { socket->disconnectFromHost();return; }
            if (!raw.contains("\r\n\r\n")) { socket->setProperty("requestBuffer",raw);return; }
            socket->setProperty("handled",true);
            const QList<QByteArray> parts=raw.left(raw.indexOf("\r\n")).split(' ');
            if (parts.size()!=3 || parts.at(0)!="GET") {
                respond(socket,503,QJsonObject{{"error","Invalid local request"}});return;
            }
            QUrl url("http://127.0.0.1"+QString::fromUtf8(parts.at(1)));
            dispatch(socket,url);
        });
    }
}
void Live5chanGateway::dispatch(const QPointer<QTcpSocket> &socket,const QUrl &url) {
    const QStringList segments=url.path().split('/',QString::SkipEmptyParts);
    if (segments.size()!=2 || segments.first()!=token) {
        respond(socket,404,QJsonObject{{"error","Unknown local service endpoint"}});return;
    }
    const QString kind=segments.at(1);
    const QUrlQuery q(url);
    if (kind=="board") {
        const QString code=q.queryItemValue("code").toLower();
        const QVector<FivechanLive::Board> matches=boardsFor(code);
        if (matches.isEmpty()) { respond(socket,404,QJsonObject{{"error","Unknown live 5chan board"}});return; }
        const FivechanLive::Board board=matches.first();
        fetchJson("/ipns/"+board.publicKey,socket.data(),
                [this,socket,board](bool ok,const QJsonObject &json,const QString &error) {
            if (!socket) return;
            if (!ok || !json.value("posts").isObject()) {
                respond(socket,503,QJsonObject{{"error",error}}); return;
            }
            const QJsonArray list=FivechanLive::boardPosts(json,boardAddress(json,board.address));
            respond(socket,200,QJsonObject{{"posts",list},{"source","bitsocial-live"},{"total",list.size()}});
        });
        return;
    }
    if (kind=="all") {
        // Optional limited selection is used by the live Windows smoke test.
        // Ordinary /all URLs omit it and scan every currently published code.
        const QStringList selection=q.queryItemValue("boards").toLower()
                .split(',',QString::SkipEmptyParts);
        (new LiveAllScan(this,socket,selection))->start();
        return;
    }
    if (kind=="thread") {
        const QString cid=q.queryItemValue("cid");
        const QString board=q.queryItemValue("board").toLower();
        if (!validCid(cid) || boardsFor(board).isEmpty()) {
            respond(socket,404,QJsonObject{{"error","Invalid thread or board"}});return;
        }
        (new LiveThreadScan(this,socket,board,cid))->start();
        return;
    }
    respond(socket,404,QJsonObject{{"error","No such live service method"}});
}
