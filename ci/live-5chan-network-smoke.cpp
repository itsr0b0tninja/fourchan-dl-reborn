#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>
#include "../plugins/parser5chan/parser5chan.h"
#include "../plugins/parser5chan/live5chan_gateway.h"

static QJsonObject liveGet(QNetworkAccessManager &network, const QUrl &url,
                           int timeoutMs, bool *ok) {
    *ok=false;
    QNetworkReply *reply=network.get(QNetworkRequest(url));
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    timeout.start(timeoutMs);
    loop.exec();
    if (!reply->isFinished()) {
        qWarning() << "LIVE TIMEOUT:" << url;
        reply->abort();
        reply->deleteLater();
        return QJsonObject();
    }
    const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data=reply->readAll();
    const QString error=reply->errorString();
    reply->deleteLater();
    const QJsonDocument parsed=QJsonDocument::fromJson(data);
    *ok=code==200 && parsed.isObject() &&
            parsed.object().value("source").toString()=="bitsocial-live";
    if (!*ok) qWarning() << "LIVE RESPONSE INVALID" << code << error << data.left(220);
    return parsed.object();
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QNetworkAccessManager network;
    Parser5chan parser;
    bool ok=false;

    const QUrl board("https://5chan.app/#/b");
    parser.setURL(board);
    const QUrl boardEndpoint=parser.alterUrl(board);
    if (boardEndpoint.host()!="127.0.0.1") {
        qCritical() << "5chan DLL not using live local gateway";return 1;
    }
    const QJsonObject listing=liveGet(network,boardEndpoint,95000,&ok);
    const QJsonArray posts=listing.value("posts").toArray();
    if (!ok || posts.isEmpty()) { qCritical() << "LIVE /b/ returned no P2P posts";return 2; }
    qInfo() << "LIVE /b/ posts" << posts.size() << "first CID"
            << posts.first().toObject().value("cid").toString();

    // Reproduce closing thread/overview tabs during active gateway work.
    // The sockets must cancel their scans without leaving a live callback
    // pointing at a destroyed LiveThreadScan/LiveAllScan QObject.
    {
        QList<QNetworkReply*> cancelled;
        const QString cid=posts.first().toObject().value("cid").toString();
        const QUrl threadRoute("https://5chan.app/#/b/thread/"+cid);
        for (int i=0; i<18; ++i) {
            QUrl endpoint;
            if (i%3==0) {
                parser.setURL(QUrl("https://5chan.app/#/all"));
                endpoint=parser.alterUrl(QUrl("https://5chan.app/#/all"));
                QUrlQuery q(endpoint);
                q.addQueryItem("boards","b,g");
                endpoint.setQuery(q);
            } else {
                parser.setURL(threadRoute);
                endpoint=parser.alterUrl(threadRoute);
            }
            cancelled << network.get(QNetworkRequest(endpoint));
        }
        QEventLoop pause;
        QTimer::singleShot(350,&pause,&QEventLoop::quit);
        pause.exec();
        if (Live5chanGateway::instance()->activeRequests()>6) {
            qCritical() << "5chan gateway exceeded its six-request cap";
            return 9;
        }
        for (QNetworkReply *reply : cancelled) {
            if (reply->isRunning()) reply->abort();
            reply->deleteLater();
        }
        QEventLoop cancellationDrain;
        QTimer::singleShot(1800,&cancellationDrain,&QEventLoop::quit);
        cancellationDrain.exec();
        if (Live5chanGateway::instance()->activeRequests()>6) {
            qCritical() << "5chan cancelled requests exceeded network cap";
            return 10;
        }
        qInfo() << "PASS cancelled 18 concurrent 5chan scans";
    }
    const ParsingStatus boardStatus=parser.parseHTML(QString::fromUtf8(
            QJsonDocument(listing).toJson()));
    if (!boardStatus.isFrontpage || parser.getUrlList().isEmpty()) {
        qCritical() << "LIVE /b/ was not parsed into thread tabs";return 3;
    }

    QUrl mediaThread;
    for (const QJsonValue &value : posts) {
        const QJsonObject entry=value.toObject();
        const QString cid=entry.value("cid").toString();
        if (entry.value("link").toString().isEmpty()) continue;
        mediaThread=QUrl("https://5chan.app/#/b/thread/"+cid);
        break;
    }
    if (mediaThread.isEmpty()) mediaThread=parser.getUrlList().first();
    parser.setURL(mediaThread);
    const QJsonObject details=liveGet(network,parser.alterUrl(mediaThread),110000,&ok);
    if (!ok || details.value("post").toObject().isEmpty()) {
        qCritical() << "LIVE thread retrieval failed";return 4;
    }
    const ParsingStatus threadStatus=parser.parseHTML(QString::fromUtf8(
            QJsonDocument(details).toJson()));
    if (threadStatus.hasErrors || !threadStatus.hasImages ||
            parser.getImageList().isEmpty()) {
        qCritical() << "LIVE thread did not parse real media";return 5;
    }
    qInfo() << "LIVE thread" << details.value("post").toObject().value("cid").toString()
            << "media attachments" << parser.getImageList().size()
            << "replies" << details.value("replies").toArray().size();

    const QUrl allRoute("https://5chan.app/#/all");
    parser.setURL(allRoute);
    QUrl allEndpoint=parser.alterUrl(allRoute);
    QUrlQuery query(allEndpoint);
    query.addQueryItem("boards","b,g");
    allEndpoint.setQuery(query);
    const QJsonObject combined=liveGet(network,allEndpoint,115000,&ok);
    if (!ok || combined.value("posts").toArray().isEmpty() ||
            combined.value("boards_checked").toInt()<1) {
        qCritical() << "LIVE /all/ combined feed failed";return 6;
    }
    const ParsingStatus allStatus=parser.parseHTML(QString::fromUtf8(
            QJsonDocument(combined).toJson()));
    if (!allStatus.isFrontpage || parser.getUrlList().isEmpty() ||
            parser.getUrlList().size()>15) {
        qCritical() << "LIVE /all/ did not produce one page of thread tabs";return 7;
    }
    for (const QUrl &uri : parser.getUrlList()) {
        const QString code=uri.fragment().split('/').value(1);
        if (code.endsWith(".bso") || code=="all" ||
                Live5chanGateway::instance()->codeForBoard(code).isEmpty()) {
            qCritical() << "LIVE /all/ leaked a noncanonical board" << uri;
            return 8;
        }
    }
    // Exercise the same endpoint repeatedly, as the user's configured
    // 30/60-second board-overview timer does. Never enumerate older pages.
    for (int iteration=0;iteration<3;++iteration) {
        bool scanOk=false;
        const QJsonObject rescanned=liveGet(network,allEndpoint,115000,&scanOk);
        if (!scanOk || !rescanned.value("posts").isArray()) {
            qCritical() << "LIVE /all/ rescan failed iteration" << iteration;
            return 11;
        }
        parser.setURL(allRoute);
        const ParsingStatus status=parser.parseHTML(QString::fromUtf8(
                QJsonDocument(rescanned).toJson()));
        if (!status.isFrontpage || parser.getUrlList().size()>15) {
            qCritical() << "LIVE /all/ duplicate rescan produced invalid thread list";
            return 12;
        }
    }
    qInfo() << "PASS three successive live /all rescans";
    qInfo() << "LIVE /all/ proved with"
            << combined.value("boards_checked").toInt()
            << "boards, discovered" << parser.getUrlList().size() << "thread tabs";
    qInfo() << "PASS LIVE BITSOCIAL BOARD + THREAD + ALL (NO ARCHIVE)";
    return 0;
}
