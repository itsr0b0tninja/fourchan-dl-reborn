#ifndef PARSER5CHAN_H
#define PARSER5CHAN_H

#include <QObject>
#include <QList>
#include <QMap>
#include <QJsonObject>
#include <QUrl>
#include "../../gui/ParserPluginInterface.h"

class Parser5chan : public QObject, public ParserPluginInterface {
    Q_OBJECT
    Q_INTERFACES(ParserPluginInterface)
    Q_PLUGIN_METADATA(IID "Parser5chan" FILE "Parser5chan.json")

public:
    Parser5chan();
    QString getAuthor() override;
    QString getPluginName() override;
    QString getVersion() override;
    QString getDomain() override;
    QString getInterfaceRevision() override { return _PARSER_PLUGIN_INTERFACE_REVISION; }
    QString parseSavepath(QString path) override;
    QMap<QString, QString> getSupportedReplaceCharacters() override;
    ParsingStatus parseHTML(QString json) override;
    void setURL(QUrl url) override;
    QList<_IMAGE> getImageList() override;
    QList<QUrl> getUrlList() override;
    QUrl getRedirectURL() override;
    int getErrorCode() override;
    ParsingStatus getStatusCode() override;
    QString getThreadTitle() override;
    void initPlugin() override;
    QList<QUrl> initialRequests() override;
    QUrl alterUrl(QUrl url) override;
    QObject *createInstance() override { return new Parser5chan; }

private:
    void resetResult();
    void parseMedia(const QJsonObject &post);
    QString boardCode;
    QString threadCid;
    bool catalogMode;
    QList<_IMAGE> images;
    QList<QUrl> threads;
    ParsingStatus status;
    QString title;
    int errorCode;
};
#endif
