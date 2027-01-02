#include "parser5chan.h"
#include "live5chan_gateway.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegExp>
#include <QHostAddress>

namespace {
QString extensionFor(const QUrl &url) {
    const QString suffix = QFileInfo(url.path()).suffix().toLower();
    static const QStringList supported = QStringList()
            << "jpg" << "jpeg" << "png" << "gif" << "webp"
            << "bmp" << "mp4" << "webm";
    return supported.contains(suffix) ? suffix : QString();
}
bool isCid(const QString &value) {
    return QRegExp("^(Qm[1-9A-HJ-NP-Za-km-z]{44}|bafy[a-z2-7]{20,110})$")
            .exactMatch(value);
}
bool isSafePublicMediaUrl(const QUrl &url) {
    if (!url.isValid() || (url.scheme() != "https" && url.scheme() != "http") ||
            url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment())
        return false;
    const QString host = url.host().toLower();
    return host != "localhost" && !host.endsWith(".localhost") &&
            !host.endsWith(".local") && !host.endsWith(".lan") &&
            !host.endsWith(".internal") && QHostAddress(host).isNull() &&
            !host.contains(':');
}
QString safeFilename(const QString &cid, const QUrl &url, const QString &suffix) {
    QString basename = QFileInfo(url.path()).completeBaseName();
    basename.replace(QRegExp("[^A-Za-z0-9_-]"), "_");
    if (basename.isEmpty()) basename = "attachment";
    basename = basename.left(65);
    return QString("%1-%2.%3").arg(cid.left(14), basename, suffix);
}
}

Parser5chan::Parser5chan() { resetResult(); }
QString Parser5chan::getAuthor() { return "4Chan Downloader Reborn contributors"; }
QString Parser5chan::getPluginName() { return "5chan.app Live Bitsocial Parser"; }
QString Parser5chan::getVersion() { return _LIB_VERSION; }
QString Parser5chan::getDomain() { return "5chan.app"; }

void Parser5chan::resetResult() {
    images.clear();
    threads.clear();
    title.clear();
    errorCode = 0;
    status.hasImages = false;
    status.hasTitle = false;
    status.isFrontpage = false;
    status.hasErrors = false;
    status.hasRedirect = false;
    status.threadFragmented = false;
}

void Parser5chan::setURL(QUrl url) {
    // Live localhost gateway responses must not overwrite the 5chan URL route.
    if (url.host().compare("5chan.app", Qt::CaseInsensitive) != 0) return;
    const QStringList route = url.fragment().split('/', QString::SkipEmptyParts);
    if (route.isEmpty()) return;
    boardCode = route.at(0).toLower();
    // Old .bso URLs still load, but %b always resolves to a board letter.
    const QString code = Live5chanGateway::instance()->codeForBoard(boardCode);
    if (!code.isEmpty()) boardCode = code;
    threadCid = route.size() >= 3 && route.at(1) == "thread" ? route.at(2) : QString();
}

QUrl Parser5chan::alterUrl(QUrl source) {
    if (source.host().compare("5chan.app", Qt::CaseInsensitive) != 0)
        return source;
    const QStringList route = source.fragment().split('/', QString::SkipEmptyParts);
    if (route.isEmpty()) return source;
    const QString board = route.at(0).toLower();
    Live5chanGateway *gateway = Live5chanGateway::instance();
    if (!gateway->ready()) return source;
    if (route.size() >= 3 && route.at(1) == "thread") {
        if (!isCid(route.at(2)) || gateway->boardsFor(board).isEmpty())
            return source;
        return gateway->urlFor("thread", route.at(2), board);
    }
    const bool catalog = route.size() >= 2 && route.at(1) == "catalog";
    if (board == QLatin1String("all"))
        return gateway->urlFor("all", QString(), QString(), catalog);
    if (gateway->boardsFor(board).isEmpty())
        return source;
    return gateway->urlFor("board", board, QString(), catalog);
}

void Parser5chan::parseMedia(const QJsonObject &post) {
    if (post.value("removed").toInt() || post.value("deleted").toInt() ||
            post.value("takedown").toInt())
        return;
    const QString cid = post.value("cid").toString();
    if (!isCid(cid)) return;
    const QUrl media(post.value("link").toString());
    if (!isSafePublicMediaUrl(media)) return;
    const QString suffix = extensionFor(media);
    if (suffix.isEmpty()) return; // A webpage is not a downloadable attachment.
    const QUrl thumb(post.value("thumbnail_url").toString());
    _IMAGE image;
    image.largeURI = media.toString(QUrl::FullyEncoded);
    image.thumbURI = isSafePublicMediaUrl(thumb)
            ? thumb.toString(QUrl::FullyEncoded) : QString();
    image.originalFilename = safeFilename(cid, media, suffix);
    image.savedAs.clear();
    image.downloaded = false;
    image.requested = false;
    image.expectedSize = 0;
    images << image;
}

ParsingStatus Parser5chan::parseHTML(QString json) {
    resetResult();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        status.hasErrors = true;
        errorCode = 1;
        return status;
    }
    const QJsonObject root = doc.object();
    // Reject stale archive/indexer data: only the live P2P gateway is accepted.
    if (root.value("source").toString() != QLatin1String("bitsocial-live")) {
        status.hasErrors = true;
        errorCode = 1;
        return status;
    }
    if (root.value("posts").isArray()) {
        status.isFrontpage = true;
        status.hasTitle = true;
        title = QString("5chan /%1/").arg(boardCode);
        int count = 0;
        const QJsonArray posts = root.value("posts").toArray();
        // Each entry comes from a current signed Bitsocial community record.
        // /all combines live boards; individual board views open 15 threads.
        for (const QJsonValue &value : posts) {
            const QJsonObject post = value.toObject();
            const QString cid = post.value("cid").toString();
            if (!isCid(cid) || post.value("archived").toInt() ||
                    post.value("removed").toInt() || post.value("deleted").toInt() ||
                    post.value("takedown").toInt() || post.value("depth").toInt())
                continue;
            QString threadBoard = boardCode;
            if (boardCode == QLatin1String("all")) {
                // Give Reborn the canonical short board code, not a .bso name.
                threadBoard = Live5chanGateway::instance()->codeForBoard(
                        post.value("community_address").toString());
                if (threadBoard.isEmpty()) continue;
            }
            QUrl thread;
            thread.setScheme("https");
            thread.setHost("5chan.app");
            thread.setPath("/");
            thread.setFragment(QString("/%1/thread/%2").arg(threadBoard, cid));
            threads << thread;
            // The first overview page only, exactly as the 4chan parser.
            if (++count >= 15) break;
        }
        return status;
    }
    if (root.value("post").isObject() && root.value("replies").isArray()) {
        const QJsonObject op = root.value("post").toObject();
        const QString cid = op.value("cid").toString();
        if (!isCid(cid)) { status.hasErrors = true; errorCode = 1; return status; }
        threadCid = cid;
        title = op.value("title").toString().trimmed();
        if (title.isEmpty()) title = QString("5chan /%1/ %2").arg(boardCode, cid.left(14));
        status.hasTitle = true;
        parseMedia(op);
        for (const QJsonValue &value : root.value("replies").toArray())
            if (value.isObject()) parseMedia(value.toObject());
        status.hasImages = !images.isEmpty();
        return status;
    }
    status.hasErrors = true;
    errorCode = root.value("error").toString().contains("not found", Qt::CaseInsensitive) ? 404 : 1;
    return status;
}

QString Parser5chan::parseSavepath(QString path) {
    path.replace("%n", threadCid);
    // /all is only an overview; thread children resolve to b, g, vmg, etc.
    path.replace("%b", boardCode == QLatin1String("all") ? QString() : boardCode);
    path.replace("%h", QStringLiteral("5chan.app"));
    path.replace("%a", QString());
    return path;
}
QMap<QString, QString> Parser5chan::getSupportedReplaceCharacters() {
    QMap<QString, QString> vars;
    vars.insert("%n", "Thread CID");
    vars.insert("%b", "Board");
    vars.insert("%h", "Host");
    return vars;
}
QList<_IMAGE> Parser5chan::getImageList() { return images; }
QList<QUrl> Parser5chan::getUrlList() { return threads; }
QUrl Parser5chan::getRedirectURL() { return QUrl(); }
int Parser5chan::getErrorCode() { return errorCode; }
ParsingStatus Parser5chan::getStatusCode() { return status; }
QString Parser5chan::getThreadTitle() { return title; }
void Parser5chan::initPlugin() {}
QList<QUrl> Parser5chan::initialRequests() { return QList<QUrl>(); }
