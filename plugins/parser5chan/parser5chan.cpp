#include "parser5chan.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegExp>
#include <QHostAddress>
#include <QUrlQuery>

namespace {
struct BoardAddress { const char *code; const char *address; };
// Snapshot of the 5chan directory candidates from bitsocialforge/5archive.
// A DLL update can refresh these without changing Reborn. Exact .bso addresses
// may also be pasted directly in the 5chan URL fragment.
const BoardAddress kBoards[] = {
    { "3", "3dcg-posting.bso" },
    { "a", "anime-and-manga.bso" },
    { "adv", "advice-posting.bso" },
    { "an", "animals-and-nature.bso" },
    { "b", "random-nsfw.bso" },
    { "bant", "international-nsfw.bso" },
    { "biz", "bizraelis.bso" },
    { "c", "anime-cute.bso" },
    { "ck", "food-and-cooking.bso" },
    { "co", "comics-and-cartoons.bso" },
    { "diy", "do-it-yourself.bso" },
    { "f", "flash-posting.bso" },
    { "fa", "fashion-posting.bso" },
    { "fit", "fitness-posting.bso" },
    { "g", "technology-posting.bso" },
    { "gd", "graphic-design.bso" },
    { "gif", "adult-gif.bso" },
    { "his", "history-posting.bso" },
    { "i", "oekaki-posting.bso" },
    { "ic", "artwork-critique.bso" },
    { "int", "international-sfw.bso" },
    { "jp", "otaku-culture.bso" },
    { "k", "weapons-posting.bso" },
    { "lit", "literature-posting.bso" },
    { "m", "mecha-posting.bso" },
    { "mlp", "pony-posting.bso" },
    { "mu", "music-posting.bso" },
    { "n", "transportation-posting.bso" },
    { "news", "current-news.bso" },
    { "o", "auto-posting.bso" },
    { "out", "outdoors-posting.bso" },
    { "p", "photography-posting.bso" },
    { "po", "papercraft-and-origami.bso" },
    { "pol", "nothing-is-beyond-our-reach.bso" },
    { "pw", "professional-wrestling.bso" },
    { "q", "5chan-feedback.bso" },
    { "qst", "quests-posting.bso" },
    { "r", "adult-requests.bso" },
    { "r9k", "robot9002.bso" },
    { "s5s", "shit-5chan-says.bso" },
    { "sci", "science-and-math.bso" },
    { "soc", "cams-and-meetups.bso" },
    { "sp", "sports-posting.bso" },
    { "t", "torrentz.bso" },
    { "tg", "traditional-games.bso" },
    { "toy", "toys-posting.bso" },
    { "trash", "off-topic.bso" },
    { "trv", "travel-posting.bso" },
    { "tv", "television-and-film.bso" },
    { "v", "videogames-posting.bso" },
    { "vg", "videogame-generals.bso" },
    { "vip", "very-important-posts.bso" },
    { "vm", "videogames-multiplayer.bso" },
    { "vmg", "videogames-mobile.bso" },
    { "vp", "pokemon-posting.bso" },
    { "vr", "retro-games.bso" },
    { "vrpg", "videogames-rpg.bso" },
    { "vst", "videogames-strategy.bso" },
    { "vt", "virtual-youtubers.bso" },
    { "w", "anime-wallpapers.bso" },
    { "wg", "wallpapers-general.bso" },
    { "wsg", "worksafe-gif.bso" },
    { "wsr", "worksafe-requests.bso" },
    { "x", "paranormal-posting.bso" },
    { "xs", "extreme-sports.bso" }
};
QString addressFor(const QString &board) {
    if (board.endsWith(".bso", Qt::CaseInsensitive) &&
            QRegExp("^[a-zA-Z0-9.-]+\\.bso$").exactMatch(board))
        return board;
    for (const BoardAddress &candidate : kBoards) {
        if (board == QLatin1String(candidate.code))
            return QLatin1String(candidate.address);
    }
    return QString();
}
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
QUrl apiUrlFor(const QString &path) {
    QUrl url;
    url.setScheme("https");
    url.setHost("api.5archive.org");
    url.setPath(path);
    return url;
}
}

Parser5chan::Parser5chan() : catalogMode(false) { resetResult(); }
QString Parser5chan::getAuthor() { return "4Chan Downloader Reborn contributors"; }
QString Parser5chan::getPluginName() { return "5chan.app Parser (5archive backend)"; }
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
    // A response from the indexer must not discard the human board route;
    // the latter is needed when building real 5chan thread URLs.
    if (url.host().compare("api.5archive.org", Qt::CaseInsensitive) == 0) return;
    if (url.host().compare("5chan.app", Qt::CaseInsensitive) != 0) return;
    const QStringList route = url.fragment().split('/', QString::SkipEmptyParts);
    if (route.isEmpty()) return;
    boardCode = route.at(0).toLower();
    catalogMode = route.size() >= 2 && route.at(1) == "catalog";
    threadCid = route.size() >= 3 && route.at(1) == "thread" ? route.at(2) : QString();
}

QUrl Parser5chan::alterUrl(QUrl source) {
    if (source.host().compare("5chan.app", Qt::CaseInsensitive) != 0)
        return source;
    const QStringList route = source.fragment().split('/', QString::SkipEmptyParts);
    if (route.isEmpty()) return source;
    const QString board = route.at(0).toLower();
    if (route.size() >= 3 && route.at(1) == "thread") {
        if (!isCid(route.at(2))) return source;
        return apiUrlFor("/api/posts/" + route.at(2));
    }
    // /all is 5chan's combined directory feed, not a single community.
    // The 5archive list endpoint supports a global query with no community
    // argument, so reuse the same bounded HTTPS indexer request.
    const bool allBoards = board == QLatin1String("all");
    if (!allBoards && addressFor(board).isEmpty()) return source;

    // The ordinary board page discovers up to 15 current threads. Catalog
    // offers up to 100. The archive can contain more than the live board.
    const bool catalog = route.size() >= 2 && route.at(1) == "catalog";
    int page = 1;
    if (route.size() >= 2 && !catalog) {
        bool ok = false;
        page = route.at(1).toInt(&ok);
        if (!ok || page < 1 || page > 100) return source;
    }
    QUrl url = apiUrlFor("/api/posts");
    QUrlQuery query;
    if (!allBoards)
        query.addQueryItem("community", addressFor(board));
    query.addQueryItem("sort", "new");
    query.addQueryItem("time", "all");
    query.addQueryItem("limit", "100");
    query.addQueryItem("page", QString::number(page));
    url.setQuery(query);
    return url;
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
    if (root.value("posts").isArray()) {
        status.isFrontpage = true;
        status.hasTitle = true;
        title = QString("5chan /%1/").arg(boardCode);
        int count = 0;
        const QJsonArray posts = root.value("posts").toArray();
        // 5archive contains historical threads. Omit those it knows are
        // archived. /all gets up to 100 across indexed directory boards,
        // whereas an ordinary board opens up to 15 by default.
        for (const QJsonValue &value : posts) {
            const QJsonObject post = value.toObject();
            const QString cid = post.value("cid").toString();
            if (!isCid(cid) || post.value("archived").toInt() ||
                    post.value("removed").toInt() || post.value("deleted").toInt() ||
                    post.value("takedown").toInt() || post.value("depth").toInt())
                continue;
            QString threadBoard = boardCode;
            if (boardCode == QLatin1String("all")) {
                // A global result belongs to a real community, not /all/.
                // Use the actual .bso address so board-directory rotations
                // cannot silently associate a CID with a different board.
                threadBoard = post.value("community_address").toString().trimmed().toLower();
                if (addressFor(threadBoard).isEmpty())
                    continue;
            }
            QUrl thread;
            thread.setScheme("https");
            thread.setHost("5chan.app");
            thread.setPath("/");
            thread.setFragment(QString("/%1/thread/%2").arg(threadBoard, cid));
            threads << thread;
            if (++count >= (catalogMode || boardCode == QLatin1String("all") ? 100 : 15))
                break;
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
    path.replace("%b", boardCode);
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
