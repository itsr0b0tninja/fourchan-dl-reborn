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
    qInfo() << "PASS 5chan board, thread, media, CID and local-host guards";
    return 0;
}
