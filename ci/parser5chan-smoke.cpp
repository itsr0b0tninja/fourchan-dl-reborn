#include <QCoreApplication>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "parser5chan.h"

static bool check(bool condition, const char *message) {
    if (!condition) qCritical() << "FAIL" << message;
    return condition;
}
static QJsonObject post(const QString &cid, const QString &link = QString()) {
    QJsonObject p;
    p.insert("cid", cid);
    p.insert("link", link);
    return p;
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QString cid = "QmZZWPcRrFaq1UafAMUJXFbk2s7xMWUnYWzRGmN4pUwiYE";
    Parser5chan parser;
    const QUrl board("https://5chan.app/#/b");
    parser.setURL(board);
    const QUrl api = parser.alterUrl(board);
    if (!check(api.host() == "api.5archive.org" &&
               api.path() == "/api/posts" && api.toString().contains("random-nsfw.bso"),
               "board maps to 5archive JSON API")) return 1;
    const QUrl thread("https://5chan.app/#/b/thread/" + cid);
    if (!check(parser.alterUrl(thread).toString() ==
                   "https://api.5archive.org/api/posts/" + cid,
               "thread maps to CID endpoint")) return 2;
    QJsonArray posts;
    posts.append(post(cid));
    const QString oldCid = "QmQ5G3oPPaLZEEFCtt4z3E2x8h81e9DfKEsGjPZoxm1odM";
    QJsonObject archived = post(oldCid);
    archived.insert("archived", 1);
    posts.append(archived);
    QJsonObject listing;
    listing.insert("posts", posts);
    parser.setURL(board);
    ParsingStatus st = parser.parseHTML(QString::fromUtf8(QJsonDocument(listing).toJson()));
    if (!check(st.isFrontpage && parser.getUrlList().count() == 1 &&
               parser.getUrlList().first().toString() == thread.toString(),
               "board only opens active CID threads")) return 3;

    QJsonObject reply = post(oldCid, "https://media.example.org/gallery/foo-bar.webp?x=1");
    QJsonObject threadJson;
    threadJson.insert("post", post(cid, "https://media.example.org/image/post.jpg"));
    QJsonArray replies; replies.append(reply);
    threadJson.insert("replies", replies);
    parser.setURL(thread);
    st = parser.parseHTML(QString::fromUtf8(QJsonDocument(threadJson).toJson()));
    if (!check(st.hasImages && parser.getImageList().count() == 2 &&
               parser.getImageList()[1].originalFilename.endsWith(".webp"),
               "thread collects original and reply media")) return 4;
    if (!check(parser.getImageList()[1].originalFilename.contains(oldCid.left(14)),
               "media name includes post CID")) return 5;
    QJsonObject malicious = post(oldCid, "http://127.0.0.1/private.jpg");
    QJsonArray blocked; blocked.append(malicious);
    threadJson.insert("replies", blocked);
    parser.parseHTML(QString::fromUtf8(QJsonDocument(threadJson).toJson()));
    if (!check(parser.getImageList().size() == 1, "never fetch a local media URL")) return 6;
    // /all maps to an unfiltered, bounded global 5archive query.
    const QUrl all("https://5chan.app/#/all");
    parser.setURL(all);
    const QUrl globalApi = parser.alterUrl(all);
    if (!check(globalApi.host() == "api.5archive.org" &&
               globalApi.path() == "/api/posts" &&
               !globalApi.toString().contains("community=") &&
               globalApi.toString().contains("limit=100"), "global all feed request"))
        return 7;

    QJsonObject bPost = post(cid, "https://media.example.org/image/post.jpg");
    bPost.insert("community_address", "random-nsfw.bso");
    QJsonObject gPost = post(oldCid, "https://media.example.org/image/other.png");
    gPost.insert("community_address", "technology-posting.bso");
    QJsonObject skipped = post("QmepMLpRDtsqEgUYLmcNDVvi7BF6uch5JJCbmmuK1yGntf");
    skipped.insert("community_address", "not-a-board");
    QJsonObject deleted = post("QmRmqEfyahetTjj1NPjagzdkFeMQVhPfwXjEBZaNxyMuEV");
    deleted.insert("community_address", "random-nsfw.bso");
    deleted.insert("deleted", 1);
    QJsonArray globalPosts;
    globalPosts.append(bPost);
    globalPosts.append(gPost);
    globalPosts.append(skipped);
    globalPosts.append(deleted);
    QJsonObject globalListing;
    globalListing.insert("posts", globalPosts);
    st = parser.parseHTML(QString::fromUtf8(QJsonDocument(globalListing).toJson()));
    if (!check(st.isFrontpage && parser.getUrlList().size() == 2 &&
               parser.getUrlList()[0].toString() ==
                   "https://5chan.app/#/random-nsfw.bso/thread/" + cid &&
               parser.getUrlList()[1].toString() ==
                   "https://5chan.app/#/technology-posting.bso/thread/" + oldCid,
               "global feed preserves each thread's real board and excludes invalid/deleted"))
        return 8;
    parser.setURL(parser.getUrlList()[0]);
    if (!check(parser.alterUrl(parser.getUrlList()[0]).toString() ==
               "https://api.5archive.org/api/posts/" + cid, "global thread resolves by CID"))
        return 9;

    const QUrl catalog("https://5chan.app/#/all/catalog");
    parser.setURL(catalog);
    if (!check(parser.alterUrl(catalog).host() == "api.5archive.org" &&
               parser.alterUrl(catalog).toString().contains("limit=100"),
               "global catalog route"))
        return 10;

    qInfo() << "PASS 5chan board, global /all feed, thread routes, media and CID guards";
    return 0;
}
