#include <QCoreApplication>
#include <QDebug>
#include <QUrl>
#include "parserdomainpolicy.h"
#include "threadurlidentity.h"

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    const QString domain = QStringLiteral("4chan.org");

    if (!ParserDomainPolicy::supportsUrl(QUrl("https://boards.4chan.org/g/thread/1234"), domain)) return 1;
    if (!ParserDomainPolicy::supportsUrl(QUrl("https://boards.4channel.org/pol/thread/1234"), domain)) return 2;
    if (!ParserDomainPolicy::supportsUrl(QUrl("https://4chan.org/"), domain)) return 3;
    if (!ParserDomainPolicy::supportsUrl(QUrl::fromUserInput("boards.4channel.org/pol/thread/1234"), domain)) return 4;
    if (ParserDomainPolicy::supportsUrl(QUrl("https://fake4chan.org/g/thread/1234"), domain)) return 5;
    if (ParserDomainPolicy::supportsUrl(QUrl("https://boards.4chan.org.evil.example/g/thread/1234"), domain)) return 6;
    if (ParserDomainPolicy::supportsUrl(QUrl("https://other.example/?redirect=boards.4chan.org"), domain)) return 7;
    if (ParserDomainPolicy::supportsUrl(QUrl("ftp://boards.4chan.org/g/thread/1234"), domain)) return 8;
    if (ParserDomainPolicy::supportsUrl(QUrl("https://boards.4channel.org.evil.example"), domain)) return 9;
    if (!ParserDomainPolicy::supportsUrl(QUrl("https://docs.example.org/path"), QStringLiteral("example.org"))) return 10;

    // Distinct 5chan threads share the origin but have different hash routes.
    const QString board = "https://5chan.app/#/b";
    const QString threadA =
            "https://5chan.app/#/b/thread/QmZZWPcRrFaq1UafAMUJXFbk2s7xMWUnYWzRGmN4pUwiYE";
    const QString threadB =
            "https://5chan.app/#/b/thread/QmcXBqTtXHHnQERqJcyabBuxadhhtPQ2K5ha5hLwGbHiRK";
    if (ThreadUrlIdentity::key(board) == ThreadUrlIdentity::key(threadA)) return 11;
    if (ThreadUrlIdentity::key(threadA) == ThreadUrlIdentity::key(threadB)) return 12;
    if (ThreadUrlIdentity::key(threadA) != ThreadUrlIdentity::key("  " + threadA + "  ")) return 13;
    if (ThreadUrlIdentity::key("https://boards.4chan.org/b/thread/123#p456") !=
            ThreadUrlIdentity::key("https://boards.4chan.org/b/thread/123#p789")) return 14;
    if (ThreadUrlIdentity::key("https://boards.4chan.org/b/thread/123") ==
            ThreadUrlIdentity::key("https://boards.4chan.org/b/thread/124")) return 15;
    if (ThreadUrlIdentity::key("https://5chan.app.evil.example/#/b/thread/cid") ==
            ThreadUrlIdentity::key("https://5chan.app/#/b/thread/cid")) return 16;

    qInfo() << "PASS: parser host matching, 5chan hash-route identity, 4chan post-anchor identity";
    return 0;
}
