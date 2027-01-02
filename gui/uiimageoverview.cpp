#include "uiimageoverview.h"
#include "ui_uiimageoverview.h"
#include "thumbnailmetadata.h"
#include "mediafilepolicy.h"
#include <QHBoxLayout>
#include <QFrame>
#include <QDir>
#include <QPainter>
#include <QFileInfo>

UIImageOverview::UIImageOverview(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::UIImageOverview)
{
    QClipboard *clipboard = QApplication::clipboard();
    QTime time;

    requestHandler = new RequestHandler(this);
    iParser = 0;
    oParser = 0;
    parserThread = new QThread();
    _cachedResult = false;
    _threadBlocked = false;
    fresh_thread = true;
    follow_redirects = true;

    pendingThumbnails.clear();

    ui->setupUi(this);

    // Folder-and-arrow toolbar button; image preview remains available via
    // double click and the existing thumbnail context menu.
    QPixmap moveIcon(20, 20);
    moveIcon.fill(Qt::transparent);
    {
        QPainter painter(&moveIcon);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(90, 73, 33), 1));
        painter.setBrush(QColor(238, 184, 69));
        painter.drawRoundedRect(QRectF(1.5, 5.5, 14, 11), 2, 2);
        painter.drawRect(QRectF(2.5, 3.5, 6, 3));
        painter.setPen(QPen(QColor(37, 105, 160), 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(QPointF(10, 11), QPointF(18, 11));
        painter.drawLine(QPointF(14.5, 7.5), QPointF(18, 11));
        painter.drawLine(QPointF(14.5, 14.5), QPointF(18, 11));
    }
    ui->btnMoveThread->setIcon(QIcon(moveIcon));

    // These controls live beside the thread rescan settings, above thumbnails.
    videoOverrideCombo = new QComboBox(this);
    videoOverrideCombo->addItem(tr("Use global setting"), 0);
    videoOverrideCombo->addItem(tr("Download videos"), 1);
    videoOverrideCombo->addItem(tr("Skip videos"), 2);
    videoOverrideCombo->setToolTip(tr("Override the global MP4/WebM download setting for this thread."));
    ui->horizontalLayout_2->insertWidget(2, new QLabel(tr("Videos:"), this));
    ui->horizontalLayout_2->insertWidget(3, videoOverrideCombo);

    QFrame* infoBox = new QFrame(this);
    infoBox->setFrameShape(QFrame::StyledPanel);
    QHBoxLayout* infoLayout = new QHBoxLayout(infoBox);
    infoLayout->setContentsMargins(8, 3, 8, 3);
    attachmentInfoLabel = new QLabel(tr("Images 0/0   Videos 0/0   |   Total 0/0"), infoBox);
    attachmentInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoLayout->addWidget(attachmentInfoLabel);
    ui->gridLayout_3->addWidget(infoBox, 3, 0);

    retryFailedButton = new QPushButton(tr("Retry Failed"), this);
    retryFailedButton->setToolTip(tr("Retry failed or missing attachments without re-downloading successful files"));
    ui->horizontalLayout_3->insertWidget(2, retryFailedButton);
    retryFailedButton->hide();
    connect(retryFailedButton, SIGNAL(clicked()), this, SLOT(retryFailedDownloads()));

#ifndef __DEBUG__
    ui->btnDebug->hide();
#endif

    timer = new QTimer(this);
    settings = new QSettings("settings.ini", QSettings::IniFormat);

    thumbnailCheckTimer = new QTimer(this);
    thumbnailCheckTimer->setInterval(5000+time.msec());
    thumbnailCheckTimer->setSingleShot(true);

    showThumbnailExtension = true;
    showThumbnailPath = true;
    closeWhenFinished = false;
    downloading = false;
    running = false;
    moveInProgress = false;
    nextImageSearchIndex = 0;

    deleteFileAction = new QAction(QString("Delete File"), this);
    deleteFileAction->setIcon(QIcon(":/icons/resources/remove.png"));
    reloadFileAction = new QAction("Reload File", this);
    reloadFileAction->setIcon(QIcon(":/icons/resources/reload.png"));
    openFileAction = new QAction("Open File", this);
    openFileAction->setIcon(QIcon(":/icons/resources/open.png"));

    ui->progressBar->setMinimum(1);
    ui->progressBar->setMaximum(-1);
    ui->progressBar->setValue(0);
    ui->progressBar->setEnabled(true);
    ui->progressBar->setVisible(false);
    ui->progressBar->setFormat("%p%");

    if (QUrl(clipboard->text()).isValid() && pluginManager->isSupported(clipboard->text())) {
        ui->leURI->setText(clipboard->text());
    }

    connect(videoOverrideCombo, SIGNAL(currentIndexChanged(int)),
            this, SLOT(videoOverrideChanged(int)));
    connect(requestHandler, SIGNAL(responseError(QUrl, int)), this, SLOT(errorHandler(QUrl, int)));
    connect(requestHandler, SIGNAL(response(QUrl, QByteArray, bool)), this, SLOT(processRequestResponse(QUrl, QByteArray, bool)));
    connect(requestHandler, SIGNAL(responseFile(QUrl, QString)), this, SLOT(processDownloadedFile(QUrl, QString)));

    connect(ui->leSavepath, SIGNAL(textChanged(QString)), this, SIGNAL(directoryChanged(QString)));
    connect(ui->listWidget, SIGNAL(itemDoubleClicked(QListWidgetItem*)), this, SLOT(openFile()));

    connect(deleteFileAction, SIGNAL(triggered()), this, SLOT(deleteFile()));
    connect(reloadFileAction, SIGNAL(triggered()), this, SLOT(reloadFile()));
    connect(openFileAction, SIGNAL(triggered()), this, SLOT(openFile()));

    connect(timer, SIGNAL(timeout()), this, SLOT(triggerRescan()));
    connect(folderShortcuts, SIGNAL(shortcutsChanged()), this, SLOT(fillShortcutComboBox()));
    connect(ui->cbFolderShortcuts, SIGNAL(currentIndexChanged(QString)), this, SLOT(selectShortcut(QString)));
    connect(ui->leSavepath, SIGNAL(textChanged(QString)), this, SLOT(checkForFolderShortcut(QString)));
    connect(ui->btnAddShortcut, SIGNAL(clicked()), this, SLOT(addShortcut()));

    // Connections for key bindings
    connect(ui->listWidget, SIGNAL(openItem()), this, SLOT(openFile()));
    connect(ui->listWidget, SIGNAL(deleteItem()), this, SLOT(deleteFile()));
    connect(ui->listWidget, SIGNAL(reloadItem()), this, SLOT(reloadFile()));


    connect(thumbnailCheckTimer, SIGNAL(timeout()), this, SLOT(checkForMissingThumbnails()));

    setTabTitle("idle");

    loadSettings();
    fillShortcutComboBox();
    expectedThumbnailCount = 0;
    thumbnailCount = 0;
    thumbnailCountLastViewed = 0;
    updateAttachmentInfo();
    updateMoveThreadButton();
}

UIImageOverview::~UIImageOverview()
{
    delete ui;
}

bool UIImageOverview::setThumbnailSize(QSize s) {
    // Thumbnail dimensions are user settings, not a one-time value.
    // In v1.1.0 this was locked after the first item was created.
    const QSize bounded(qBound(10, s.width(), 500), qBound(10, s.height(), 500));
    const bool changed = iconSize != bounded;
    iconSize = bounded;
    ui->listWidget->setIconSize(iconSize);
    return changed;
}

void UIImageOverview::start(void) {
    if (moveInProgress)
        return;
    QDir dir;
    QString savepath;

    if (_threadBlocked) {
        setStatus("Blocked");
    }
    else {
        running = true;
        setStatus("Running");

        if (ui->leURI->text() != "") {
            ui->leURI->setReadOnly(true);

            if (!ui->leURI->text().startsWith("http")) {
                QString s;
                s = ui->leURI->text();
                s.prepend("http://");
                ui->leURI->setText(s);
            }

            // Check if we can parse this URI
            if (selectParser()) {
                savepath = getSavepath();

                if (savepath.endsWith("\\")) {
                    savepath.chop(1);
                    //ui->leSavepath->setText(savepath);
                }
                QLOG_TRACE() << "UIImageOverview :: Setting save path to " << savepath;
                dir.setPath(savepath);

                if (!dir.exists()) {
                    QDir d;

                    d.mkpath(savepath);
                    QLOG_INFO() << "UIImageOverview :: Directory" << savepath << " does not exist. Creating...";
                }

                if (dir.exists()) {
                    ui->leSavepath->setEnabled(false);
                    startDownload();

                    ui->btnStart->setEnabled(false);
                    ui->btnStop->setEnabled(true);
                    ui->cbRescan->setEnabled(false);
                    ui->comboBox->setEnabled(false);
                    //                ui->progressBar->setEnabled(true);
                    ui->cbOriginalFilename->setEnabled(false);
                    ui->btnChoosePath->setEnabled(false);
                    ui->cbFolderShortcuts->setEnabled(false);

                    if (ui->cbRescan->isChecked()) {
                        timer->setInterval(timeoutValues.at(ui->comboBox->currentIndex())*1000);

                        timer->start();
                    }
                    // Hide thread settings
                    if ((ui->btnToggleView->isChecked()))
                        ui->btnToggleView->setChecked(false);
                }
                else
                {
                    stop();
                    emit errorMessage("Directory does not exist / Could not be created");
                    setStatus("Directory does not exist / Could not be created");
                    QLOG_ERROR() << "UIImageOverview :: Directory" << savepath << " does not exist and I couldn't create it.";
                }
            }
            else {
                stop();
                emit errorMessage("Could not find a parser for this URL (" + ui->leURI->text() + ")");
                setStatus("No parser available");
                QLOG_WARN() << "UIImageOverview :: I couldn't find a parser for uri " << ui->leURI->text();
            }
        }
    }
}

void UIImageOverview::stop(void) {
    running = false;
    stopDownload();
    timer->stop();
    ui->btnStart->setEnabled(true);
    ui->btnStop->setEnabled(false);
    ui->leURI->setReadOnly(false);
    ui->leSavepath->setEnabled(true);
    ui->cbRescan->setEnabled(true);
    ui->comboBox->setEnabled(true);
    ui->progressBar->setVisible(false);
    ui->cbOriginalFilename->setEnabled(true);
    ui->btnChoosePath->setEnabled(true);
    ui->cbFolderShortcuts->setEnabled(true);

    // Bring up thread settings
    if (!(ui->btnToggleView->isChecked()))
        ui->btnToggleView->setChecked(true);

    if (oParser != 0) {
        oParser->deleteLater();
        oParser = 0;
        iParser = 0;
    }

    setStatus("Stopped");
}

void UIImageOverview::chooseLocation(void) {
    QString loc;

    loc = QFileDialog::getExistingDirectory(this, "Choose storage directory", ui->leSavepath->text());

    if (loc != "") {
        if (loc.endsWith("\\"))
            loc.chop(1);
        ui->leSavepath->setText(loc);
        emit directoryChanged(loc);
    }
}

void UIImageOverview::triggerRescan(void) {
    if (!_threadBlocked) {
        startDownload();
        timer->start();

        setStatus("rescanning");
    }
}

void UIImageOverview::createThumbnail(QString s, QString sourceUri) {
    QString thumbnail_location;
    if (!_threadBlocked) {
        QString previewUri;
        if (!sourceUri.isEmpty()) {
            const int index = imageIndexByUrl.value(sourceUri, -1);
            if (index >= 0 && ThumbnailMetadata::isVideo(s))
                previewUri = images.at(index).thumbURI;
        }
        if (previewUri.isEmpty() && ThumbnailMetadata::isVideo(s)) {
            for (const _IMAGE &image : images) {
                if (image.savedAs == s) {
                    previewUri = image.thumbURI;
                    break;
                }
            }
        }
        thumbnail_location = tnt->addToList(s, previewUri);
        QLOG_TRACE() << Q_FUNC_INFO << ":: Adding thumbnail for" << s;
        pendingThumbnails.append(s);

        missingThumbs.insert(s, thumbnail_location);
        if (!thumbnailCheckTimer->isActive()) {
            thumbnailCheckTimer->start();
        }
        expectedThumbnailCount++;
    }
}

void UIImageOverview::addThumbnail(QString filename, QString tnFilename) {
    QLOG_TRACE() << Q_FUNC_INFO << "::" << filename << "," << tnFilename;
    if (!missingThumbs.contains(filename) || tnFilename.isEmpty()
            || !QFile::exists(tnFilename))
        return;

    // Remove the outstanding entry immediately when the thumbnail is ready.
    missingThumbs.remove(filename);
    pendingThumbnails.removeAll(filename);

    QListWidgetItem* item = new QListWidgetItem(
                QIcon(tnFilename),
                ThumbnailMetadata::label(filename, showThumbnailExtension, showThumbnailPath),
                ui->listWidget);
    item->setData(Qt::UserRole, filename);
    item->setToolTip(filename);
    ui->listWidget->addItem(item);
    ++thumbnailCount;

    if (this->isVisible())
        thumbnailCountLastViewed = thumbnailCount;
    updateDownloadStatus();
}

void UIImageOverview::checkForMissingThumbnails() {
    // Collect first: addThumbnail() erases entries from missingThumbs.
    QList<QPair<QString, QString> > ready;
    QMap<QString, QString>::const_iterator it = missingThumbs.constBegin();
    for (; it != missingThumbs.constEnd(); ++it) {
        if (!it.value().isEmpty() && QFile::exists(it.value()))
            ready.append(qMakePair(it.key(), it.value()));
    }
    for (int i=0; i<ready.count(); ++i)
        addThumbnail(ready.at(i).first, ready.at(i).second);

    if (!missingThumbs.isEmpty())
        thumbnailCheckTimer->start();
    else
        updateDownloadStatus();
}

void UIImageOverview::on_listWidget_customContextMenuRequested(QPoint pos)
{
    QMenu contextMenu(tr("Context menu"), this);

    contextMenu.addAction(openFileAction);
    contextMenu.addAction(deleteFileAction);
    contextMenu.addAction(reloadFileAction);
    contextMenu.exec(ui->listWidget->mapTo(this, mapToGlobal(pos)));
}

void UIImageOverview::deleteFile(void) {
    QFile f;
    QString filename;
    QString uri;
    QString cacheFile;

    filename = ThumbnailMetadata::filePath(ui->listWidget->currentItem());
    if (filename != "") {
        f.setFileName(filename);

        if (f.exists()) {
            f.remove();

            ui->listWidget->takeItem(ui->listWidget->currentRow());
        }

        if (getUrlOfFilename(filename, &uri))
            blackList->add(uri);
    }

    cacheFile = tnt->getCacheFile(filename);

    emit removeFiles(QStringList(cacheFile));
}

void UIImageOverview::reloadFile(void) {
    QString filename;
    QFile f;
    int i;
    _IMAGE tmp;
    bool checkOrgFilename;
    bool checkLargeURI;

    filename = ThumbnailMetadata::filePath(ui->listWidget->currentItem());
    if (filename != "") {
        f.setFileName(filename);

        if (f.exists()) {
            f.remove();

            ui->listWidget->takeItem(ui->listWidget->currentRow());

            filename = filename.right(filename.count()-filename.lastIndexOf("/")-1);

            for (i=0; i<images.count(); i++) {
                checkOrgFilename = images.at(i).originalFilename.endsWith(filename);
                checkLargeURI = images.at(i).largeURI.endsWith(filename);
                if ((ui->cbOriginalFilename->isChecked() && checkOrgFilename)
                        || (!ui->cbOriginalFilename->isChecked() && checkLargeURI)) {
                    tmp = images.at(i);

                    tmp.downloaded = false;
                    tmp.requested = false;

                    images.replace(i, tmp);

                    break;
                }
            }

            download(true);
        }
    }
}

void UIImageOverview::openFile(void) {
    QString filename;
    QStringList slImageList;

    filename = ThumbnailMetadata::filePath(ui->listWidget->currentItem());
    if (filename != "") {
        if (settings->value("options/use_internal_viewer", false).toBool() &&
                !ThumbnailMetadata::isVideo(filename)) {
            for (int i=0; i<images.length(); i++) {
                if (images.at(i).downloaded &&
                        !ThumbnailMetadata::isVideo(images.at(i).savedAs) &&
                        !blackList->contains(images.at(i).largeURI))
                    slImageList << images.at(i).savedAs;
            }
            imageViewer->setImageList(slImageList);
            imageViewer->setCurrentImage(filename);
        }
        else {
            // The internal viewer handles still images; videos open in the
            // system's configured media player instead.
            QDesktopServices::openUrl(QUrl::fromLocalFile(filename));
        }
    }
}

void UIImageOverview::errorHandler(QUrl url, int err) {
    const QString uri = url.toString();
    if (isImage(url)) {
        const int imageIndex = imageIndexByUrl.value(uri, -1);
        if (imageIndex < 0) {
            QLOG_WARN() << "UIImageOverview :: Ignoring untracked attachment error" << uri << err;
            return;
        }
        if (err == 404 || err == 202) {
            // Server confirmed the attachment is gone. Keep a separate count:
            // a missing attachment must never be reported as downloaded.
            missingImageUrls.insert(uri);
            failedImageUrls.remove(uri);
        } else {
            // Timeouts, truncated replies and transient HTTP/network errors
            // should remain retryable, never automatically blacklisted.
            failedImageUrls.insert(uri);
            missingImageUrls.remove(uri);
        }
        _IMAGE image = images.at(imageIndex);
        image.requested = false;
        image.downloaded = false;
        images.replace(imageIndex, image);
        QLOG_WARN() << "UIImageOverview :: Attachment failed" << uri << err;
        updateDownloadStatus();
        emit errorMessage(QString("Attachment %1: %2").arg(
            err == 404 ? "missing" : "failed", uri));
        return;
    }

    switch (err) {
    case 404:
        // Keep the tab available when failed/missing attachments need attention.
        if (isDownloadFinished() && failedImageUrls.isEmpty()
                && missingImageUrls.isEmpty()) {
            stop();
            // Keep ended threads filterable when automatic close is disabled.
            // stop() otherwise leaves the visible Status as merely "Stopped".
            setStatus("Thread removed");
            setTabTitle("Thread 404'ed");
            emit errorMessage("404 - Thread not found");
            emit closeRequest(this, 404);
        } else {
            closeWhenFinished = true;
            setStatus("Thread removed; pending attachments may still finish");
        }
        break;
    case 503:
        setStatus("Thread request failed; retry with rescan");
        emit errorMessage("Thread request failed after retries: " + uri);
        break;
    case 999:
        // Preserve this error state in Status as well as the tab title.
        setStatus("Banned");
        setTabTitle("Banned");
        emit errorMessage("You are banned");
        break;
    default:
        QLOG_WARN() << "UIImageOverview :: Thread request error" << uri << err;
        emit errorMessage("Thread request error: " + uri);
        break;
    }
}

void UIImageOverview::messageHandler(QString m) {
    emit errorMessage(m);
}

void UIImageOverview::setTabTitle(QString s) {
    emit tabTitleChanged(this, s);
}


QSet<QString> UIImageOverview::knownDownloadedFilePaths() const {
    QSet<QString> found;
    for (const _IMAGE &image : images) {
        if (!image.downloaded || image.savedAs.isEmpty())
            continue;
        const QString path = QDir::cleanPath(QDir::fromNativeSeparators(
                QFileInfo(image.savedAs).absoluteFilePath()));
        if (!QFileInfo::exists(path))
            continue;
#ifdef Q_OS_WIN
        found.insert(path.toCaseFolded());
#else
        found.insert(path);
#endif
    }
    return found;
}

void UIImageOverview::updateMoveThreadButton() {
    const QString destination = settings->value("options/move_thread_directory").toString().trimmed();
    const bool configured = !destination.isEmpty() && QDir::isAbsolutePath(
                QDir::fromNativeSeparators(destination));
    ui->btnMoveThread->setEnabled(configured && !moveInProgress);
    ui->btnMoveThread->setToolTip(configured
        ? tr("Move this thread's files to %1 and close it").arg(QDir::toNativeSeparators(destination))
        : tr("Set 'Move threads to' in Settings before moving a thread"));
}

void UIImageOverview::refreshMoveThreadButton() {
    updateMoveThreadButton();
}

void UIImageOverview::requestMoveThread() {
    if (!moveInProgress)
        emit moveThreadRequested(this);
}

bool UIImageOverview::prepareMoveThread(const QString &destinationRoot,
                                        QList<ThreadMoveFile> *moves, QString *error) {
    if (!moves || !error)
        return false;
    moves->clear();
    error->clear();

    if (moveInProgress || ui->leURI->text().trimmed().isEmpty()) {
        *error = tr("This thread is not ready to move.");
        return false;
    }

    // A 404/stopped thread may no longer hold a parser, but its in-session
    // completed-file records still provide its resolved physical folder.
    QString sourcePath;
    if (iParser) {
        sourcePath = getSavepath();
    } else {
        for (const _IMAGE &image : images) {
            if (!image.savedAs.isEmpty() && QFileInfo::exists(image.savedAs)) {
                sourcePath = QFileInfo(image.savedAs).absolutePath();
                break;
            }
        }
    }
    if (sourcePath.isEmpty()) {
        *error = tr("No known files or active parser to identify the thread's folder.");
        return false;
    }
    const QString sourceDir = QDir::cleanPath(QDir::fromNativeSeparators(sourcePath));
    const QString destinationDir = ThreadFileMover::mappedDirectory(
                ui->leSavepath->text(), sourceDir, destinationRoot, error);
    if (destinationDir.isEmpty())
        return false;
    if (!QDir(sourceDir).exists()) {
        *error = tr("The thread's source folder no longer exists: %1").arg(sourceDir);
        return false;
    }

#ifdef Q_OS_WIN
    const Qt::CaseSensitivity comparison = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity comparison = Qt::CaseSensitive;
#endif
    QSet<QString> handled;
    QSet<QString> destinations;
    for (const _IMAGE &image : images) {
        if (!image.downloaded || image.savedAs.isEmpty())
            continue;
        const QString source = QDir::cleanPath(QDir::fromNativeSeparators(
                    QFileInfo(image.savedAs).absoluteFilePath()));
        const QFileInfo sourceInfo(source);
        // Previously deleted attachments are intentionally not resurrected.
        if (!sourceInfo.exists())
            continue;
        if (!sourceInfo.isFile() || sourceInfo.isSymLink()) {
            *error = tr("This attachment is not a regular file: %1").arg(source);
            return false;
        }
        const QString relative = QDir::cleanPath(QDir(sourceDir).relativeFilePath(source));
        if (relative.isEmpty() || relative == "." || relative == ".."
                || relative.startsWith("../") || QDir::isAbsolutePath(relative)) {
            *error = tr("Attachment is outside this thread's download folder: %1").arg(source);
            return false;
        }
        if (handled.contains(source))
            continue;
        handled.insert(source);
        const QString target = QDir::cleanPath(QDir(destinationDir).filePath(relative));
        if (source.compare(target, comparison) == 0 || destinations.contains(target)) {
            *error = tr("Destination conflicts with a source file: %1").arg(target);
            return false;
        }
        destinations.insert(target);
        ThreadMoveFile move;
        move.source = source;
        move.destination = target;
        moves->append(move);
    }

    if (images.isEmpty()) {
        *error = tr("Thread attachments have not been loaded yet.");
        return false;
    }
    return true;
}

void UIImageOverview::setMoveInProgress(bool moving) {
    moveInProgress = moving;
    setEnabled(!moving);
    if (moving)
        setStatus(tr("Moving files..."));
    updateMoveThreadButton();
}

void UIImageOverview::showMoveError(const QString &detail) {
    setStatus(tr("Move failed"));
    emit errorMessage(tr("Move Thread failed: %1").arg(detail));
}

void UIImageOverview::setDirectory(QString d) {
    ui->leSavepath->setText(d);
}

int UIImageOverview::getDownloadedImagesCount() {
    int ret;

    ret = 0;

    for (int i=0; i<images.count(); i++) {
        if (images.at(i).downloaded)
            ret++;
    }

    return ret;
}

QString UIImageOverview::getStatus() {
    if (!running || _threadBlocked)
        return _status;

    if (_status.compare("downloading", Qt::CaseInsensitive) == 0) {
        // Only show Finished (retry ...) if *all* outstanding attachments
        // in this thread are waiting. Active images keep it Downloading.
        const QDateTime retry = downloadManager->nextRetryForAttachments(imageIndexByUrl);
        if (retry.isValid() && retry > QDateTime::currentDateTimeUtc())
            return QString("Finished (retry %1)")
                    .arg(retry.toLocalTime().toString("HH:mm:ss"));
        return "Downloading";
    }
    // Finished means complete and still monitoring; periodic rescans are
    // not download retries and must not be shown as such.
    return _status;
}

QString UIImageOverview::getTitle() {
    return ui->lTitle->text();
}

QString UIImageOverview::getURI() {
    return ui->leURI->text();
}

QString UIImageOverview::getValues(void) {
    QString ret;
    QStringList list;

    list << ui->leURI->text();
    list << ui->leSavepath->text();
    list << QString("%1").arg(ui->cbRescan->isChecked());
    list << QString("%1").arg(ui->comboBox->itemData(ui->comboBox->currentIndex()).toInt());
    list << QString("%1").arg(ui->cbOriginalFilename->isChecked());
    list << QString("%1").arg(running);
    list << QString("%1").arg(_threadBlocked);
    list << QString("%1").arg(videoOverrideCombo->currentIndex());

    ret = list.join(";;");

    return ret;
}

void UIImageOverview::setValues(QString s) {
    QStringList list;
    int cbIndex;

    list = s.split(";;");

    ui->leURI->setText(list.at(0));
    ui->leSavepath->setText(list.at(1));

    cbIndex = ui->comboBox->findData(list.at(3));
    if (cbIndex != -1)
        ui->comboBox->setCurrentIndex(cbIndex);
    else
        ui->comboBox->setCurrentIndex(0);

    if (list.value(2).toInt() == 0) {
        ui->cbRescan->setChecked(false);
        ui->comboBox->setEnabled(false);
    } else {
        ui->cbRescan->setChecked(true);
        ui->comboBox->setEnabled(true);
    }

    ui->cbOriginalFilename->setChecked((bool)list.value(4).toInt());
    // Older saved sessions have seven fields, so inherit global by default.
    videoOverrideCombo->setCurrentIndex(qBound(0, list.value(7, "0").toInt(), 2));

    if (list.value(6).toInt() == 1) {
        ui->btnBlockThread->setChecked(true);
    }

    if (list.value(5) == "1") {
        start();
    }
}

void UIImageOverview::debugButton(void) {
    QLOG_ALWAYS() << Q_FUNC_INFO << ":: " << QString("%1/%2").arg(getDownloadedImagesCount()).arg(getTotalImagesCount());
}

void UIImageOverview::closeEvent(QCloseEvent *event)
{
    if (running)
        stop();

    // Delete all thumbnails
    QStringList fileList;
    for (int i=0; i<ui->listWidget->count(); i++) {
        fileList.append(tnt->getCacheFile(
                            ThumbnailMetadata::filePath(ui->listWidget->item(i))
                            )
                    );
    }
    emit removeFiles(fileList);

    event->accept();
}

void UIImageOverview::loadSettings() {
    QStringList sl;
    int index, defaultTimeout;

    sl = settings->value("options/timeout_values", (QStringList()<<"300"<<"600")).toStringList();

    ui->comboBox->clear();

    foreach (QString s, sl) {
        int i;
        bool ok;

        i = s.toInt(&ok);
        if (ok) timeoutValues<<i;
    }

    foreach (int i, timeoutValues) {
        int value;
        QString text;

        if (i > 60 && ((i%60) == 0)) {              // Display as minutes
            if (i > 3600 && ((i%3600) == 0)) {      // Display as hours
                if (i > 86400 && ((i%86400)==0)) {  // Display as days
                    value = i/86400;
                    text = "days";
                }
                else {
                    value = i/3600;
                    text = "hours";
                }
            }
            else {
                value = i/60;
                text = "minutes";
            }
        }
        else {
            value = i;
            text = "seconds";
        }

        ui->comboBox->addItem(QString("every %1 %2").arg(value).arg(text), i);
    }

    defaultTimeout = settings->value("options/default_timeout",0).toInt();
    index = ui->comboBox->findData(defaultTimeout);
    if (index != -1) ui->comboBox->setCurrentIndex(index);

    if (defaultTimeout == 0) {
        ui->comboBox->setEnabled(false);
        ui->cbRescan->setChecked(false);
    }
    else {
        ui->comboBox->setEnabled(true);
        ui->cbRescan->setChecked(true);
    }

    setDirectory(settings->value("options/default_directory","").toString());
    useOriginalFilenames(settings->value("options/default_original_filename", false).toBool());
    updateSettings();
}

void UIImageOverview::updateSettings() {
    settings->sync();
    const bool resized = setThumbnailSize(QSize(
            settings->value("options/thumbnail_width",150).toInt(),
            settings->value("options/thumbnail_height",150).toInt()));
    showThumbnailPath = settings->value("options/show_thumbnail_path", true).toBool();
    showThumbnailExtension = settings->value("options/show_thumbnail_extension", true).toBool();
    refreshThumbnailCaptions();

    if (resized && ui->listWidget->count() > 0) {
        // Recreate visible entries using the new size-specific cache keys.
        // Keep the originals on disk, and do not delete cache files from a
        // background remover while the thumbnail worker may be writing.
        ui->listWidget->clear();
        pendingThumbnails.clear();
        missingThumbs.clear();
        expectedThumbnailCount = 0;
        thumbnailCount = 0;
        for (const _IMAGE &image : images) {
            if (image.downloaded && !image.savedAs.isEmpty())
                createThumbnail(image.savedAs, image.largeURI);
        }
    }
}

void UIImageOverview::refreshThumbnailCaptions() {
    for (int i = 0; i < ui->listWidget->count(); ++i) {
        QListWidgetItem *item = ui->listWidget->item(i);
        const QString filename = ThumbnailMetadata::filePath(item);
        item->setText(ThumbnailMetadata::label(
                filename, showThumbnailExtension, showThumbnailPath));
        item->setToolTip(filename);
    }
    // Keep the image itself at the exact configured icon size. Explicit
    // newline captions get one line each; long paths are elided instead
    // of wrapping and forcing unusually tall thumbnail cells.
    ui->listWidget->setWordWrap(false);
    ui->listWidget->setTextElideMode(Qt::ElideMiddle);
    ui->listWidget->setGridSize(ThumbnailMetadata::gridCellSize(
                iconSize, showThumbnailExtension, showThumbnailPath,
                ui->listWidget->fontMetrics().lineSpacing()));
}

void UIImageOverview::useOriginalFilenames(bool b) {
    ui->cbOriginalFilename->setChecked(b);
}

void UIImageOverview::processCloseRequest() {
    stop();
    emit closeRequest(this, 0);
}

void UIImageOverview::openURI() {
    if (!ui->leURI->text().isEmpty())
        QDesktopServices::openUrl(QUrl(ui->leURI->text()));
}

void UIImageOverview::openDownloadFolder() {
    if (!ui->leSavepath->text().isEmpty())
        QDesktopServices::openUrl(QUrl(QString("file:///%1").arg(getSavepath()), QUrl::TolerantMode));
}

void UIImageOverview::setBlackList(BlackList *bl) {
    blackList = bl;
}

void UIImageOverview::selectShortcutIndex(int idx) {
    selectShortcut(ui->cbFolderShortcuts->itemText(idx));
}

void UIImageOverview::selectShortcut(QString name) {
    QString path;

    if (path != "-----") {
        path = folderShortcuts->getPath(name);

        if (!path.isEmpty())
            ui->leSavepath->setText(path);
    }
}

void UIImageOverview::fillShortcutComboBox() {
    ui->cbFolderShortcuts->clear();
    ui->cbFolderShortcuts->addItem("-----");
    ui->cbFolderShortcuts->addItems(folderShortcuts->shortcuts());
}

void UIImageOverview::checkForFolderShortcut(QString s) {
    if (folderShortcuts->shortcutExists(s)) {
        ui->btnAddShortcut->setEnabled(false);
    }
    else {
        ui->btnAddShortcut->setEnabled(true);
    }
}

void UIImageOverview::addShortcut() {
    if (!folderShortcuts->shortcutExists(ui->leSavepath->text())) {
        folderShortcuts->addShortcut(ui->leSavepath->text(), ui->leSavepath->text());
    }
}

void UIImageOverview::startDownload(void) {
    QUrl u;

    u = QUrl(ui->leURI->text().toLatin1());
    // Plausibility of leURI was checked before at function start()

    ui->btnReloadThread->setEnabled(true);

    createSupervisedDownload(u);
}

void UIImageOverview::download(bool b) {
    if (b) {
        QString imgURI;

        downloading = true;
        nextImageSearchIndex = 0;

        while (getNextImage(&imgURI) != 0)
                createSupervisedDownload(QUrl(imgURI));
    } else {
        downloading = false;
    }
}

void UIImageOverview::stopDownload(void) {
    _IMAGE tmp;

    download(false);                // Prevent new requests
    requestHandler->cancelAll();    // Cancel pending downloads

    // Reset requested, yet not finished, downloads
    for (int i=0; i<images.length(); i++) {
        if ((images.at(i).downloaded==false) && (images.at(i).requested == true)) {
            tmp = images.at(i);
            tmp.requested = false;
            images.replace(i, tmp);
        }
    }
    follow_redirects = true;
}

void UIImageOverview::createSupervisedDownload(QUrl url) {
    if (url.isValid()) {
        if (!isImage(url)) {
            QLOG_DEBUG() << Q_FUNC_INFO << "Passing url to plugin " << url.toString();
            url = iParser->alterUrl(url);
            QLOG_DEBUG() << Q_FUNC_INFO << "URL altered to " << url.toString();
        }
        qint64 expectedSize = 0;
        QString savePath;
        if (isImage(url)) {
            const int index = imageIndexByUrl.value(url.toString(), -1);
            if (index >= 0) {
                expectedSize = images.at(index).expectedSize;
                const QString fileName = MediaFilePolicy::filename(url,
                        images.at(index).originalFilename,
                        ui->cbOriginalFilename->isChecked());
                if (!fileName.isEmpty())
                    savePath = getSavepath() + "/" + fileName;
            }
        }
        requestHandler->request(url, -1, expectedSize, savePath);
    }
}

void UIImageOverview::removeSupervisedDownload(QUrl url) {
    requestHandler->cancel(url);
}

bool UIImageOverview::getUrlOfFilename(QString filename, QString * url) {
    bool ret;
    int i;

    ret = false;

    for (i=0; i<images.count(); i++) {
        if (images.at(i).savedAs == filename) {
            *url = images.at(i).largeURI;
            ret = true;
            break;
        }
    }

    return ret;
}

bool UIImageOverview::isDownloadFinished() {
    // Skipped videos remain in the total without blocking the active work.
    return pendingEnabledCount() == 0;
}

void UIImageOverview::deleteAllThumbnails() {
    QStringList fileList;

    fileList.clear();

    for (int i=0; i<ui->listWidget->count(); i++) {
        fileList.append(tnt->getCacheFile(
                            ThumbnailMetadata::filePath(ui->listWidget->item(i))
                            )
                        );
    }

    emit removeFiles(fileList);
}

void UIImageOverview::deleteAllFiles() {
    QStringList files;

    for (int i=0; i<ui->listWidget->count(); i++) {
        files.append(ThumbnailMetadata::filePath(ui->listWidget->item(i)));
        files.append(tnt->getCacheFile(
                            ThumbnailMetadata::filePath(ui->listWidget->item(i))
                            )
                        );
    }

    ui->listWidget->clear();
    emit removeFiles(files);
}

void UIImageOverview::processDownloadedFile(QUrl url, QString filename) {
    if (_threadBlocked)
        return;
    createThumbnail(filename, url.toString());
    setCompleted(url.toString(), filename);
}

void UIImageOverview::processRequestResponse(QUrl url, QByteArray ba, bool cached) {
    QString requestURI;
    QList<_IMAGE>   imageList;
    QList<QUrl>     threadList;
    ParsingStatus   status;
    QString         path;
    qint64 bytesWritten;

    requestURI = url.toString();
    path = url.path();
    QLOG_TRACE() << "UIImageOverview :: Received" << ba.size() << "bytes for" << url;
    if (!_threadBlocked) {
        if (isImage(url)) {
            QString destination;
            qint64 expectedSize = 0;
            const int mediaIndex = imageIndexByUrl.value(requestURI, -1);
            if (mediaIndex >= 0) {
                const _IMAGE image = images.at(mediaIndex);
                expectedSize = image.expectedSize;
                const QString fileName = MediaFilePolicy::filename(
                        url, image.originalFilename, ui->cbOriginalFilename->isChecked());
                if (!fileName.isEmpty())
                    destination = getSavepath() + "/" + fileName;
            }
            if (destination.isEmpty()) {
                errorHandler(url, 503);
                return;
            }

            if (ba.isEmpty() || (expectedSize > 0 && ba.size() != expectedSize)) {
                QLOG_WARN() << "UIImageOverview :: Incomplete attachment" << requestURI
                            << "expected" << expectedSize << "received" << ba.size();
                errorHandler(url, 503);
                return;
            }

            // QSaveFile writes to a temporary file and atomically replaces the
            // destination on commit. No truncated attachment keeps its final name.
            QSaveFile file(destination);
            if (!file.open(QIODevice::WriteOnly)) {
                QLOG_ERROR() << "UIImageOverview :: Cannot open destination" << destination
                             << file.errorString();
                errorHandler(url, 503);
                return;
            }
            bytesWritten = file.write(ba);
            if (bytesWritten != ba.size() || !file.commit()) {
                file.cancelWriting();
                QLOG_ERROR() << "UIImageOverview :: Cannot complete attachment" << destination;
                errorHandler(url, 503);
                return;
            }
            createThumbnail(destination, requestURI);
            setCompleted(requestURI, destination);
        }
        else {
            setStatus("Parsing");
            iParser->setURL(url);
            status = iParser->parseHTML(ba);

            if (status.hasErrors) {
                QLOG_ERROR() << "ImageOverview :: Parser error " << iParser->getErrorCode();
                switch (iParser->getErrorCode()) {
                case 404:
                    stopDownload();
                    processCloseRequest();
                    break;

                default:
                    break;
                }
            }
            else {
                _cachedResult = cached;

                if (status.isFrontpage) {
                    QStringList newTab;
                    QString v;

                    v = getValues();
                    newTab = v.split(";;");
                    threadList = iParser->getUrlList();

                    foreach (QUrl u, threadList) {
                        newTab.replace(0, u.toString());
                        emit createTabRequest(newTab.join(";;"));
                    }

                    // A monitored 5chan overview must remain open so Reborn's
                    // own per-tab timer can discover new first-page threads.
                    // Preserve the existing 4chan auto-close preference.
                    const bool isMonitored5chanOverview =
                            ui->cbRescan->isChecked() &&
                            QUrl(ui->leURI->text()).host().compare(
                                    QStringLiteral("5chan.app"), Qt::CaseInsensitive) == 0;
                    if (settings->value("options/close_overview_threads", true).toBool() &&
                            !isMonitored5chanOverview) {
                        emit closeRequest(this, 0);
                    }
                    else {
                        if (status.hasTitle) {
                            ui->lTitle->setText(HTML::decode(iParser->getThreadTitle()));
                            ui->lTitle2->setText(HTML::decode(iParser->getThreadTitle()));
                        }
                        // The overview has no media itself. It is successfully
                        // monitoring its first page through the existing timer.
                        if (isMonitored5chanOverview) {
                            setTabTitle("Finished");
                            setStatus("Finished");
                        }
                    }
                }
                else if (status.threadFragmented && follow_redirects) {
                    follow_redirects = false;
                    threadList = iParser->getUrlList();
                    QLOG_INFO() << Q_FUNC_INFO << ":: redirect list " << threadList;
                    foreach (QUrl u, threadList) {
                        createSupervisedDownload(u);
                    }
                }
                else if (status.hasRedirect && follow_redirects) {
                    ui->leURI->setText(iParser->getRedirectURL().toString());
                    QLOG_INFO() << Q_FUNC_INFO << ":: redirecting to " << iParser->getRedirectURL().toString();
                    stop();
                    start();
                }
                else {
                    if (status.hasImages) {
                        imageList = iParser->getImageList();
                        mergeImageList(imageList);
                    }
                    else {
                        setStatus("idle");
                    }

                    if (status.hasTitle) {
                        ui->lTitle->setText(HTML::decode(iParser->getThreadTitle()));
                        ui->lTitle2->setText(HTML::decode(iParser->getThreadTitle()));
                    }
                }
            }

            if (cached) {
                timer->stop();
                ui->cbRescan->setChecked(false);
                setStatus("Cached");
                ui->btnReloadThread->setEnabled(false);
            }
        }
    }
}

void UIImageOverview::setCompleted(QString uri, QString filename) {
    const int index = imageIndexByUrl.value(uri, -1);
    if (index < 0)
        return;

    _IMAGE image = images.at(index);
    image.downloaded = true;
    image.savedAs = filename;
    failedImageUrls.remove(uri);
    missingImageUrls.remove(uri);
    images.replace(index, image);

    updateDownloadStatus();
    if (isDownloadFinished())
        download(false);
}

bool UIImageOverview::isImage(QUrl url) {
    return imageIndexByUrl.contains(url.toString()) || MediaFilePolicy::isMedia(url);
}

bool UIImageOverview::getNextImage(QString* s) {
    if (!downloading)
        return false;

    for (int i = nextImageSearchIndex; i < images.count(); ++i) {
        nextImageSearchIndex = i + 1;
        _IMAGE image = images.at(i);
        if (image.downloaded || image.requested
                || (!videosAllowed() && isVideoAttachment(image.largeURI))
                || failedImageUrls.contains(image.largeURI)
                || missingImageUrls.contains(image.largeURI))
            continue;

        const QString fileName = MediaFilePolicy::filename(QUrl(image.largeURI),
                image.originalFilename, ui->cbOriginalFilename->isChecked());
        const QString destination = fileName.isEmpty()
                ? QString() : getSavepath() + "/" + fileName;

        if (!destination.isEmpty()) {
            const QFileInfo existing(destination);
            if (existing.isFile() && existing.size() > 0
                    && (image.expectedSize <= 0 || existing.size() == image.expectedSize)) {
                createThumbnail(destination, image.largeURI);
                setCompleted(image.largeURI, destination);
                continue;
            }
            // Invalid existing files are overwritten atomically only after
            // receiving the complete replacement from the server.
        }
        image.requested = true;
        images.replace(i, image);
        *s = image.largeURI;
        return true;
    }
    return false;
}

bool UIImageOverview::selectParser(QUrl url) {
    bool ret;
    ParserPluginInterface* tmp;

    if (url.isEmpty())
        url = QUrl(ui->leURI->text().toLatin1());

    tmp = pluginManager->getParser(url, &ret);
    if (ret) {
        oParser = tmp->createInstance();
        iParser = qobject_cast<ParserPluginInterface*>(oParser);
        iParser->setURL(url);
    }

    return ret;
}

void UIImageOverview::mergeImageList(QList<_IMAGE> list) {
    bool imagesAdded;

    imagesAdded = false;

    for (int i=0; i<list.count(); i++) {
        if(addImage(list.at(i)))
            imagesAdded = true;
    }

    if (imagesAdded) {
        download(true);
    }
    else if (isDownloadFinished()) {
        download(false);
        // An unchanged rescan must not leave the UI stuck on Parsing.
        updateDownloadStatus();
    }

    updateDownloadStatus();
}

bool UIImageOverview::addImage(_IMAGE img) {
    if (blackList->contains(img.largeURI))
        return false;

    const int previousIndex = imageIndexByUrl.value(img.largeURI, -1);
    if (previousIndex >= 0) {
        _IMAGE existing = images.at(previousIndex);
        if (img.expectedSize > 0)
            existing.expectedSize = img.expectedSize;
        if (existing.downloaded && !existing.savedAs.isEmpty()) {
            const QFileInfo onDisk(existing.savedAs);
            if (!onDisk.isFile() || onDisk.size() <= 0
                    || (existing.expectedSize > 0 && onDisk.size() != existing.expectedSize)) {
                existing.downloaded = false;
                existing.requested = false;
                images.replace(previousIndex, existing);
                return true;
            }
        }
        images.replace(previousIndex, existing);
        return false;
    }

    // Name collisions are resolved by indexed membership instead of scanning
    // every attachment each time a thread is rescanned.
    const QString original = img.originalFilename;
    if (originalFilenameSet.contains(img.originalFilename)) {
        const QFileInfo info(original);
        const QString base = info.completeBaseName();
        const QString suffix = info.completeSuffix().isEmpty()
                ? QString() : QString(".") + info.completeSuffix();
        int number = nextFilenameNumber.value(original, 1);
        do {
            img.originalFilename = QString("%1 (%2)%3").arg(base).arg(number++).arg(suffix);
        } while (originalFilenameSet.contains(img.originalFilename));
        nextFilenameNumber.insert(original, number);
    }
    originalFilenameSet.insert(img.originalFilename);

    bool fileExists = false;
    QFile file;
    const QString fileName = MediaFilePolicy::filename(QUrl(img.largeURI),
            img.originalFilename, ui->cbOriginalFilename->isChecked());
    if (!fileName.isEmpty())
        file.setFileName(getSavepath() + "/" + fileName);

    const QFileInfo onDisk(file.fileName());
    if (!file.fileName().isEmpty() && onDisk.isFile() && onDisk.size() > 0
            && (img.expectedSize <= 0 || onDisk.size() == img.expectedSize)) {
        img.downloaded = true;
        fileExists = true;
        img.savedAs = file.fileName();
    } else if (_cachedResult) {
        blackList->add(img.largeURI);
        img.savedAs.clear();
        img.downloaded = true;
        fileExists = true;
        QLOG_INFO() << Q_FUNC_INFO << ":: Cached result missing on disk:" << img.largeURI;
    }

    imageIndexByUrl.insert(img.largeURI, images.count());
    images.append(img);
    if (fileExists && !img.savedAs.isEmpty())
        createThumbnail(img.savedAs, img.largeURI);
    return !fileExists;
}

bool UIImageOverview::checkForExistingThread(QString s) {
    bool ret;

    ret = false;
/*
    ret = mainWindow->threadExists(ui->leURI->text());

    if (ret) {
        ui->lTitle->setText("<span style=\"font-weight:600; color:#ff0000;\">Thread does already exists!</span>");
        ui->lTitle->setTextFormat(Qt::AutoText);
        ui->btnStart->setEnabled(false);
        setStatus("Thread already exists");
        emit errorMessage("Thread already exists");
        emit tabTitleChanged(this, "Thread already exists");
    }
    else {
        ui->btnStart->setEnabled(true);
        ui->lTitle->setText("");
    }
*/
    return ret;
}

bool UIImageOverview::isVideoAttachment(const QString &uri) const {
    const QString path = QUrl(uri).path().toLower();
    return path.endsWith(".mp4") || path.endsWith(".webm");
}

bool UIImageOverview::videosAllowed() const {
    const int overrideIndex = videoOverrideCombo->currentIndex();
    if (overrideIndex == 1)
        return true;
    if (overrideIndex == 2)
        return false;
    return settings->value("download_manager/download_videos", true).toBool();
}

void UIImageOverview::updateAttachmentInfo() {
    int imageTotal = 0;
    int imageDownloaded = 0;
    int videoTotal = 0;
    int videoDownloaded = 0;
    foreach (const _IMAGE &image, images) {
        if (isVideoAttachment(image.largeURI)) {
            ++videoTotal;
            if (image.downloaded)
                ++videoDownloaded;
        } else {
            ++imageTotal;
            if (image.downloaded)
                ++imageDownloaded;
        }
    }
    const int skipped = videosAllowed() ? 0 : videoTotal - videoDownloaded;
    QString videoDetail;
    if (skipped > 0)
        videoDetail = QString(" (%1 skipped)").arg(skipped);
    attachmentInfoLabel->setText(
        QString("Images %1/%2    Videos %3/%4%5    |    Total %6/%7")
            .arg(imageDownloaded).arg(imageTotal)
            .arg(videoDownloaded).arg(videoTotal).arg(videoDetail)
            .arg(imageDownloaded + videoDownloaded).arg(imageTotal + videoTotal));
}

int UIImageOverview::pendingEnabledCount() const {
    int remaining = 0;
    foreach (const _IMAGE &image, images) {
        if (!image.downloaded && !failedImageUrls.contains(image.largeURI)
                && !missingImageUrls.contains(image.largeURI)
                && (videosAllowed() || !isVideoAttachment(image.largeURI)))
            ++remaining;
    }
    return remaining;
}

void UIImageOverview::videoOverrideChanged(int) {
    videoSettingChanged();
}

void UIImageOverview::videoSettingChanged() {
    updateAttachmentInfo();
    if (!running || _threadBlocked || !iParser)
        return;

    if (!videosAllowed()) {
        // Cancel outstanding video work, including currently active requests.
        // This leaves downloaded files and the discovered attachment count intact.
        for (int i = 0; i < images.size(); ++i) {
            _IMAGE image = images.at(i);
            if (!image.downloaded && image.requested
                    && isVideoAttachment(image.largeURI)) {
                requestHandler->cancel(QUrl(image.largeURI));
                image.requested = false;
                images.replace(i, image);
            }
        }
    } else {
        // Previously skipped videos are in images[] and are eligible again.
        download(true);
    }
    updateDownloadStatus();
}

void UIImageOverview::updateDownloadStatus() {
    updateAttachmentInfo();
    const int downloaded = getDownloadedImagesCount();
    const int total = getTotalImagesCount();
    const int failed = failedImageUrls.size();
    const int missing = missingImageUrls.size();

    retryFailedButton->setVisible(failed + missing > 0);
    retryFailedButton->setText(QString("Retry Failed (%1)").arg(failed + missing));

    if (failed + missing > 0) {
        setTabTitle(QString("%1/%2 (%3 failed, %4 missing)")
                    .arg(downloaded).arg(total).arg(failed).arg(missing));
        setStatus(QString("Incomplete: %1 failed, %2 missing. Retry Failed to try again.")
                  .arg(failed).arg(missing));
        ui->progressBar->setVisible(true);
        ui->progressBar->setMaximum(qMax(total, 1));
        ui->progressBar->setValue(downloaded);
    } else if (!isDownloadFinished()) {
        setTabTitle(QString("%1/%2").arg(downloaded).arg(total));
        setStatus("downloading");
        ui->progressBar->setVisible(true);
        ui->progressBar->setMaximum(qMax(total, 1));
        ui->progressBar->setValue(downloaded);
    } else {
        ui->progressBar->setVisible(false);
        if (missingThumbs.isEmpty()) {
            setTabTitle(_cachedResult ? "Cached" : "Finished");
            setStatus(_cachedResult ? "Cached" : "Finished");
        } else {
            setTabTitle("Rendering");
            setStatus("Rendering");
        }
    }
    emit changed();
}

void UIImageOverview::setStatus(QString s) {
     _status = s;
     emit changed();
}

void UIImageOverview::rebuildThumbnails() {
    deleteAllThumbnails();
    ui->listWidget->clear();
    expectedThumbnailCount = 0;
    thumbnailCount = 0;

    for (int i=0; i<images.length(); i++) {
        if (images.at(i).downloaded && !images.at(i).savedAs.isEmpty()) {
            createThumbnail(images.at(i).savedAs, images.at(i).largeURI);
        }
    }
}

void UIImageOverview::retryFailedDownloads() {
    const QSet<QString> retry = failedImageUrls + missingImageUrls;
    if (retry.isEmpty())
        return;
    failedImageUrls.clear();
    missingImageUrls.clear();
    for (int i = 0; i < images.count(); ++i) {
        _IMAGE image = images.at(i);
        if (retry.contains(image.largeURI)) {
            image.downloaded = false;
            image.requested = false;
            images.replace(i, image);
        }
    }
    download(true);
    updateDownloadStatus();
}

void UIImageOverview::reloadThread() {
    _IMAGE t;
    deleteAllThumbnails();
    ui->listWidget->clear();

    for (int i=0; i<images.length(); i++) {
        if (images.at(i).downloaded) {
            t = images.at(i);
            // A reload must not delete an existing video while videos are off.
            if (!videosAllowed() && isVideoAttachment(t.largeURI))
                continue;

            t.downloaded = false;
            t.requested = false;

            images.replace(i,t);
            QFile::remove(t.savedAs);
        }
    }

    download(true);
}

QString UIImageOverview::getSavepath() {
    QString ret;

    if (iParser) {
        ret = iParser->parseSavepath(ui->leSavepath->text());
    }
    else {
        QLOG_WARN() << "UIImageOverview :: Called getSavepath() although no parser was loaded.";
        ret = ui->leSavepath->text();
    }

    return ret;
}

void UIImageOverview::updateExpectedThumbnailCount() {
    expectedThumbnailCount=0;
    for (int i=0; i<images.length(); i++) {
        if (images.at(i).downloaded &&
                images.at(i).savedAs != "") {
            expectedThumbnailCount++;
        }
    }
}

void UIImageOverview::showImagePreview() {
    QStringList slImageList;

    if (settings->value("options/use_internal_viewer", false).toBool()) {
        for (int i=0; i<images.length(); i++) {
            if ((images.at(i).downloaded) && !blackList->contains(images.at(i).largeURI)) {
                slImageList << images.at(i).savedAs;
            }
        }

        imageViewer->setImageList(slImageList);

        if (slImageList.count() > 0) {
            imageViewer->setCurrentImage(0);
        }
    }
}

void UIImageOverview::blockThread(bool b) {
    _threadBlocked = b;
    if (_threadBlocked) {
        QLOG_INFO() << "UIImageOverview :: Blocking thread";
        running = false;
        stopDownload();
        setStatus("Blocked");
    }
    else {
        QLOG_INFO() << "UIImageOverview :: Unblocking thread";

        // Make it a fresh start for this images thread
        images.clear();
        imageIndexByUrl.clear();
        originalFilenameSet.clear();
        nextFilenameNumber.clear();
        nextImageSearchIndex = 0;
        failedImageUrls.clear();
        missingImageUrls.clear();
        deleteAllThumbnails();
        ui->listWidget->clear();
        start();
    }
}

bool UIImageOverview::hasNewImages() {
    bool ret;

    ret = false;

    QLOG_DEBUG() << Q_FUNC_INFO << "tnCountLast: " << thumbnailCountLastViewed << "; tnCount: " << thumbnailCount;
    if (thumbnailCountLastViewed < thumbnailCount) {
        ret = true;
    }

    return ret;
}

void UIImageOverview::threadViewed() {
    thumbnailCountLastViewed = thumbnailCount;
    emit changed();
}
