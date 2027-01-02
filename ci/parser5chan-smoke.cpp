#include <QCoreApplication>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "parser5chan.h"
#include "live5chan_gateway.h"
#include "cidpolicy.h"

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
    if (!check(api.host() == "127.0.0.1" && api.port() > 0 &&
               api.path().endsWith("/board") && api.toString().contains("code=b"),
               "board maps to local live Bitsocial gateway")) return 1;
    const QUrl thread("https://5chan.app/#/b/thread/" + cid);
    if (!check(parser.alterUrl(thread).host() == "127.0.0.1" &&
               parser.alterUrl(thread).path().endsWith("/thread") &&
               parser.alterUrl(thread).toString().contains(cid),
               "thread maps to live CID request")) return 2;
    QJsonArray posts;
    posts.append(post(cid));
    const QString oldCid = "QmQ5G3oPPaLZEEFCtt4z3E2x8h81e9DfKEsGjPZoxm1odM";
    QJsonObject archived = post(oldCid);
    archived.insert("archived", 1);
    posts.append(archived);
    QJsonObject listing;
    listing.insert("posts", posts);
    listing.insert("source", "bitsocial-live");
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
    threadJson.insert("source", "bitsocial-live");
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
    // /all scans first-party community keys, not a third-party archive.
    const QUrl all("https://5chan.app/#/all");
    parser.setURL(all);
    const QUrl globalApi = parser.alterUrl(all);
    if (!check(globalApi.host() == "127.0.0.1" &&
               globalApi.path().endsWith("/all"), "global all feed request"))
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
    globalListing.insert("source", "bitsocial-live");
    st = parser.parseHTML(QString::fromUtf8(QJsonDocument(globalListing).toJson()));
    if (!check(st.isFrontpage && parser.getUrlList().size() == 2 &&
               parser.getUrlList()[0].toString() ==
                   "https://5chan.app/#/b/thread/" + cid &&
               parser.getUrlList()[1].toString() ==
                   "https://5chan.app/#/g/thread/" + oldCid,
               "global feed emits canonical board codes and excludes invalid/deleted"))
        return 8;
    parser.setURL(parser.getUrlList()[0]);
    if (!check(parser.alterUrl(parser.getUrlList()[0]).host() == "127.0.0.1" &&
               parser.alterUrl(parser.getUrlList()[0]).toString().contains(cid),
               "global thread resolves by live CID"))
        return 9;

    const QUrl catalog("https://5chan.app/#/all/catalog");
    parser.setURL(catalog);
    if (!check(parser.alterUrl(catalog).host() == "127.0.0.1" &&
               parser.alterUrl(catalog).toString().contains("catalog=1"),
               "global catalog route"))
        return 10;

    // Live gateway must refuse the old archive schema.
    QJsonObject archiveFixture=listing;
    archiveFixture.remove("source");
    st=parser.parseHTML(QString::fromUtf8(QJsonDocument(archiveFixture).toJson()));
    if (!check(st.hasErrors, "archive data is not accepted by live parser")) return 11;
    if (!check(Live5chanGateway::instance()->boardCodes().size() >= 70,
               "first-party directory map covers /all")) return 12;

    QJsonObject signedPost;
    signedPost.insert("title", "Example live post");
    signedPost.insert("link", "https://images.example.org/photo.jpg");
    signedPost.insert("timestamp", 1798901500);
    QJsonObject update;
    update.insert("cid", cid);
    QJsonObject wrapped;
    wrapped.insert("comment", signedPost);
    wrapped.insert("commentUpdate", update);
    const QJsonObject normalized=FivechanLive::normalizePost(wrapped,"random-nsfw.bso");
    if (!check(normalized.value("cid").toString()==cid &&
               normalized.value("link").toString().endsWith("photo.jpg"),
               "live signed record maps to downloader media")) return 13;

    // %b must always follow Reborn's short board conventions.
    if (!check(Live5chanGateway::instance()->codeForBoard("random-nsfw.bso")=="b" &&
               Live5chanGateway::instance()->codeForBoard("technology-posting.bso")=="g" &&
               Live5chanGateway::instance()->codeForBoard("b")=="b",
               "Bitsocial addresses map back to canonical short board codes")) return 14;
    parser.setURL(QUrl("https://5chan.app/#/random-nsfw.bso/thread/" + cid));
    if (!check(parser.parseSavepath("D:/5/%b/%n") ==
               "D:/5/b/" + cid,"legacy .bso thread path canonicalizes to /b")) return 15;
    parser.setURL(all);
    if (!check(parser.parseSavepath("D:/5/%b/%n")==QString("D:/5//"),
               "global overview does not create an all directory")) return 16;
    parser.setURL(QUrl("https://5chan.app/#/vmg"));
    if (!check(parser.parseSavepath("D:/5/%b/%n")==QString("D:/5/vmg/"),
               "individual board short-code path")) return 17;

    // An overview that contains more than a page must return ONLY 15 URLs.
    QJsonArray many;
    for (int i=0;i<25;++i) {
        // Test same page size with unique valid CIDs from fixture and skip
        // duplicates separately; generated base58 IDs remain correctly shaped.
        const QString uniqueCid = "Qm" + QString(43,'a') +
                QString("123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz").at(i);
        many.append(post(uniqueCid));
    }
    QJsonObject manyListing;
    manyListing.insert("posts",many);
    manyListing.insert("source","bitsocial-live");
    parser.setURL(board);
    st=parser.parseHTML(QString::fromUtf8(QJsonDocument(manyListing).toJson()));
    if (!check(st.isFrontpage && parser.getUrlList().size()==15,
               "single board limited to one first page")) return 18;
    parser.setURL(all);
    for (int i=0;i<many.size();++i) {
        QJsonObject item=many.at(i).toObject();
        item.insert("community_address","random-nsfw.bso");
        many.replace(i,item);
    }
    manyListing.insert("posts",many);
    st=parser.parseHTML(QString::fromUtf8(QJsonDocument(manyListing).toJson()));
    if (!check(st.isFrontpage && parser.getUrlList().size()==15,
               "combined all overview limited to one first page")) return 19;
    // CID validation used to create a temporary Qt regexp for every post.
    // Repeatedly exercise the exact /all rescan path with valid, truncated,
    // non-ASCII and malformed identifiers before interacting with the network.
    const QString validV0=cid;
    const QString validV1="bafy" + QString(55,QLatin1Char('a'));
    if (!check(FivechanCidPolicy::cid(validV0) &&
               FivechanCidPolicy::cid(validV1) &&
               !FivechanCidPolicy::cid(validV0.left(45)) &&
               !FivechanCidPolicy::cid("Qm" + QString(44,QLatin1Char('0'))) &&
               !FivechanCidPolicy::cid("bafy" + QString(20,QLatin1Char('8'))) &&
               !FivechanCidPolicy::cid(validV0+QString(QChar(0x2603))) &&
               !FivechanCidPolicy::cid(QString()),
               "CID character validators reject malformed identifiers")) return 20;
    if (!check(FivechanCidPolicy::contentPath("/ipfs/"+cid) &&
               FivechanCidPolicy::contentPath("/ipns/12D3KooWJkJYkuVbJQhapcVGpo8oNmsXsKmFRrFqc1SHezZW9fX8") &&
               !FivechanCidPolicy::contentPath("/ipfs/../abc") &&
               !FivechanCidPolicy::contentPath("/ipfs/"+cid+"?x=1") &&
               !FivechanCidPolicy::contentPath("/ipns/"),
               "live content paths remain confined to safe identifiers")) return 21;
    if (!check(FivechanCidPolicy::safeMediaStem("abc.jpg-foo").startsWith("abc_jpg-foo"),
               "media stem characters are sanitised")) return 22;

    QJsonArray repeated;
    for (int i=0;i<22;++i) {
        const QString unique="Qm"+QString(43,QLatin1Char('a'))+
                QString("123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz").at(i);
        QJsonObject item=post(unique);
        item.insert("community_address",i%2 ? "technology-posting.bso" : "random-nsfw.bso");
        repeated.append(item);
    }
    QJsonObject rescanListing;
    rescanListing.insert("source","bitsocial-live");
    rescanListing.insert("posts",repeated);
    parser.setURL(all);
    QStringList initial;
    for (int iteration=0;iteration<5000;++iteration) {
        // Alternate malformed data with the valid first-page response.
        if (iteration%11==0) {
            QJsonArray invalid=repeated;
            QJsonObject first=invalid.at(0).toObject();
            first.insert("cid","Qm" + QString(44,'0'));
            invalid.replace(0,first);
            rescanListing.insert("posts",invalid);
        } else rescanListing.insert("posts",repeated);
        st=parser.parseHTML(QString::fromUtf8(QJsonDocument(rescanListing).toJson()));
        if (!st.isFrontpage || parser.getUrlList().size()>15 ||
                parser.getUrlList().isEmpty()) {
            qCritical() << "FAIL repeated /all first-page rescan" << iteration;
            return 23;
        }
        const QStringList urls=[&parser]() {
            QStringList names;
            for (const QUrl &url : parser.getUrlList()) names << url.toString();
            return names;
        }();
        if (iteration==1) initial=urls;
        if (iteration%11!=0 && urls!=initial) {
            qCritical() << "FAIL duplicate thread identities changed between rescans";
            return 24;
        }
    }
    qInfo() << "PASS 5000 repeated 5chan /all rescans and CID validation";
    qInfo() << "PASS 5chan parser parity: first page, short board folders, live source, media";
    return 0;
}
