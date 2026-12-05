/*******************************************************************************************************
 DkImageContainer.cpp
 Created on:	21.02.2014

 nomacs is a fast and small image viewer with the capability of synchronizing multiple instances

 Copyright (C) 2011-2014 Markus Diem <markus@nomacs.org>
 Copyright (C) 2011-2014 Stefan Fiel <stefan@nomacs.org>
 Copyright (C) 2011-2014 Florian Kleber <florian@nomacs.org>

 This file is part of nomacs.

 nomacs is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 nomacs is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.

 *******************************************************************************************************/

#include "DkImageContainer.h"

#include "DkBasicLoader.h"
#include "DkImageStorage.h"
#include "DkMessageBox.h"
#include "DkMetaData.h"
#include "DkSettings.h"
#include "DkTimer.h"
#include "DkUtils.h"

#include <QDir>
#include <QImage>
#include <QObject>
#include <QRegularExpression>
#include <QtConcurrentRun>

namespace nmc
{
// DkImageContainer --------------------------------------------------------------------
/**
 * Creates a DkImageContainer.
 * This class is the basic image management class.
 * @param fileInfo the file of the given
 **/
DkImageContainer::DkImageContainer(const DkFileInfo &fileInfo)
    : mOriginalFileInfo{fileInfo}
{
    setFile(fileInfo);
    init();
}

DkImageContainer::~DkImageContainer() = default;

void DkImageContainer::init()
{
    mEdited = false;
    mSelected = false;

    // always keep in mind that a file does not exist
    if (!mEdited && mLoadState != exists_not)
        mLoadState = not_loaded;
}

void DkImageContainer::clear()
{
    if (mLoader)
        mLoader->release();
    if (mFileBuffer)
        mFileBuffer->clear();
    init();
}

void DkImageContainer::undo()
{
    DkImageContainer::setHistoryIndex(getLoader()->historyIndex() - 1);
}

void DkImageContainer::redo()
{
    DkImageContainer::setHistoryIndex(getLoader()->historyIndex() + 1);
}

void DkImageContainer::setHistoryIndex(int idx)
{
    const QSharedPointer<DkBasicLoader> loader = getLoader();
    const int previousIndex = loader->historyIndex();
    loader->setHistoryIndex(idx);
    const int currentIndex = loader->historyIndex();
    if (!loader->hasOriginalSavePoint() || currentIndex == previousIndex) {
        return;
    }

    // The source can disappear before the file watcher gets a chance to report it.
    if (currentIndex == 0 && DkSettingsManager::param().global().askToSaveDeletedFiles
        && !DkFileInfo(filePath()).exists()) {
        loader->invalidateOriginalSavePoint();
        mEdited = true;
    } else {
        mEdited = currentIndex > 0;
    }
}

void DkImageContainer::cropImage(const DkRotatingRect &rect, const QColor &col, bool cropToMetadata)
{
    if (!cropToMetadata) {
        QImage cropped = DkImage::cropToImage(image(), rect, col);
        setImage(cropped, QObject::tr("Cropped"));
        getMetaData()->clearXMPRect();
    } else
        getMetaData()->saveRectToXMP(rect, image().size());
}

DkFileInfo DkImageContainer::fileInfo() const
{
    return mFileInfo;
}

QString DkImageContainer::filePath() const
{
    return mFileInfo.path();
}

QString DkImageContainer::dirPath() const
{
    if (!mFileInfo.isFile())
        return "";

    return mFileInfo.dirPath();
}

QString DkImageContainer::fileName() const
{
    return mFileInfo.fileName();
}

bool DkImageContainer::exists()
{
    return mFileInfo.exists();
}

QString DkImageContainer::getTitleAttribute() const
{
    if (!mLoader || mLoader->getNumPages() <= 1)
        return QString();

    QString attr = "[" + QString::number(mLoader->getPageIdx()) + "/" + QString::number(mLoader->getNumPages()) + "]";

    return attr;
}

QSharedPointer<DkBasicLoader> DkImageContainer::getLoader()
{
    if (!mLoader) {
        mLoader = QSharedPointer<DkBasicLoader>(new DkBasicLoader());
    }

    return mLoader;
}

/**
 * @brief Returns the pointer to the current metadata object, see DkBasicLoader::getMetaData().
 *
 * @return QSharedPointer<DkMetaDataT>
 */
QSharedPointer<DkMetaDataT> DkImageContainer::getMetaData()
{
    return getLoader()->getMetaData();
}

QSharedPointer<DkImageContainerT> DkImageContainerT::fromImageContainer(QSharedPointer<DkImageContainer> imgC)
{
    if (!imgC)
        return QSharedPointer<DkImageContainerT>();

    QSharedPointer<DkImageContainerT> imgCT = QSharedPointer<DkImageContainerT>(
        new DkImageContainerT(imgC->fileInfo()));

    imgCT->mLoader = imgC->getLoader();
    imgCT->mEdited = imgC->isEdited();
    imgCT->mSelected = imgC->isSelected();
    imgCT->mLoadState = imgC->getLoadState();
    imgCT->mFileBuffer = imgC->getFileBuffer();

    return imgCT;
}

QSharedPointer<QByteArray> DkImageContainer::getFileBuffer()
{
    if (!mFileBuffer) {
        mFileBuffer = QSharedPointer<QByteArray>(new QByteArray());
    }

    return mFileBuffer;
}

float DkImageContainer::getMemoryUsage() const
{
    if (!mLoader)
        return 0;

    float memSize = mFileBuffer ? mFileBuffer->size() / (1024.0f * 1024.0f) : 0;
    memSize += DkImage::getBufferSizeFloat(mLoader->image().size(), mLoader->image().depth());

    return memSize;
}

float DkImageContainer::getFileSize() const
{
    return mFileInfo.size() / (1024.0f * 1024.0f);
}

DkRotatingRect DkImageContainer::cropRect()
{
    QSharedPointer<DkMetaDataT> metaData = getMetaData();

    if (metaData) {
        return metaData->getXMPRect(image().size());
    } else
        qWarning() << "empty crop rect because there are no metadata...";

    return DkRotatingRect();
}

std::function<bool(const QSharedPointer<DkImageContainer> &, const QSharedPointer<DkImageContainer> &)>
DkImageContainer::compareFunc()
{
    // select from the assortment of QFileInfo functions; if there isn't one use this one
    // future: exif, custom sorting, etc can all be tied in here, need not be QFileInfo
    std::function<bool(const DkFileInfo &, const DkFileInfo &FileInfo)> cmp;

    int mode = DkSettingsManager::param().global().sortMode;

    switch ((DkSettings::sortMode)mode) {
    case DkSettings::sort_filename:
        cmp = &DkUtils::compFilename;
        break;
    case DkSettings::sort_date_created:
        cmp = &DkUtils::compDateCreated;
        break;
    case DkSettings::sort_file_size:
        cmp = &DkUtils::compFileSize;
        break;
    case DkSettings::sort_date_modified:
        cmp = &DkUtils::compDateModified;
        break;
    case DkSettings::sort_random:
        cmp = &DkUtils::compRandom;
        break;
    default:
        qWarning() << "[compareFunc] bogus sort mode ignored" << mode;
        cmp = &DkUtils::compFilename;
    }

    return [cmp](const QSharedPointer<DkImageContainer> &lhs, const QSharedPointer<DkImageContainer> &rhs) {
        return cmp(lhs->fileInfo(), rhs->fileInfo());
    };
}

QImage DkImageContainer::image()
{
    if (getLoader()->image().isNull() && getLoadState() == not_loaded)
        loadImage();

    return mLoader->pixmap(); // current pixmap (rotated pixmap after exif rotation)
}

QImage DkImageContainer::pixmap()
{
    return mLoader->pixmap();
}

QImage DkImageContainer::imageScaledToHeight(int height)
{
    // check cash first
    for (const QImage &img : scaledImages) {
        if (img.height() == height)
            return img;
    }

    // Guard against null image to prevent Qt warnings
    QImage img = image();
    if (img.isNull())
        return img;

    // cache it
    QImage sImg = img.scaledToHeight(height, Qt::SmoothTransformation);
    scaledImages << sImg;

    // clean up
    if (scaledImages.size() > 10)
        scaledImages.pop_front();

    return sImg;
}

void DkImageContainer::setImage(const QImage &img, const QString &editName)
{
    scaledImages.clear();
    getLoader()->setEditImage(img, editName);
    mEdited = true;
}

void DkImageContainer::setFile(const DkFileInfo &fileInfo)
{
    mFileInfo = fileInfo;

#ifdef Q_OS_WIN
    mFileNameStr = DkUtils::qStringToStdWString(fileName());
#endif
}

bool DkImageContainer::hasImage() const
{
    if (!mLoader)
        return false;

    return mLoader->hasImage();
}

bool DkImageContainer::hasMovie() const
{
    // TODO: these could just be flag on the container established when changing the file path
    DkFileInfo info = mFileInfo;
    if (info.isSymLink() && !info.resolveSymLink()) {
        return false;
    }
    const auto suffix = info.suffix();

    static constexpr std::array<QStringView, 7> suffixes = {u"ani", u"apng", u"avif", u"gif", u"jxl", u"mng", u"webp"};

    return std::any_of(suffixes.begin(), suffixes.end(), [&](QStringView s) {
        return suffix.compare(s, Qt::CaseInsensitive) == 0;
    });
}

bool DkImageContainer::hasSvg() const
{
    DkFileInfo info = mFileInfo;
    if (info.isSymLink() && !info.resolveSymLink()) {
        return false;
    }
    const auto suffix = info.suffix();

    return suffix.compare(u"svg", Qt::CaseInsensitive) == 0;
}

int DkImageContainer::getLoadState() const
{
    return mLoadState;
}

bool DkImageContainer::loadImage()
{
    if (!mFileInfo.exists())
        return false;

    if (getFileBuffer()->isEmpty())
        mFileBuffer = loadFileToBuffer(fileInfo());

    mLoader = loadImageIntern(filePath(), getLoader(), mFileBuffer);

    return mLoader->hasImage();
}

bool DkImageContainer::saveImage(const QString &filePath, int compression)
{
    return DkBasicLoader::save(filePath, getLoader()->lastImage(), getLoader()->getMetaData(), compression);
}

QSharedPointer<QByteArray> DkImageContainer::loadFileToBuffer(const DkFileInfo &fileInfo)
{
    DkFileInfo fInfo = fileInfo;

    if (fInfo.isSymLink() && !fInfo.resolveSymLink()) { // .lnk or macOS alias
        qWarning() << "broken link:" << fileInfo.path();
        return {};
    }

    if (fInfo.suffix().contains("psd")) // for now just psd's are not cached because their file might be way larger than
                                        // the part we need to read
        return {};

    //
    // We support loading files with unknown extensions, this is a problem
    // because someone could mistakenly open a large video file (maybe from drag-drop),
    // and exhaust all memory on the system.
    //
    // DkUtils::isValid can do a quick check on the file extension/header, but this check
    // does not involve the image loader codecs so it could accept otherwise unloadable files.
    //
    // FIXME: the proper fix here is to check if the file is actually loadable before caching, OR
    //        do not use a file cache at all and leave that up to the OS.
    //
    if (fInfo.size() > 100 * 1024 * 1024 && !DkUtils::isLoadable(fInfo)) {
        qWarning() << "refusing to cache large file:" << fInfo.fileName();
        return {};
    }

    std::unique_ptr<QIODevice> io = fInfo.getIODevice();
    if (!io)
        return {};

    QSharedPointer<QByteArray> ba(new QByteArray(io->readAll()));

    return ba;
}

QSharedPointer<DkBasicLoader> DkImageContainer::loadImageIntern(const QString &filePath,
                                                                QSharedPointer<DkBasicLoader> loader,
                                                                const QSharedPointer<QByteArray> fileBuffer)
{
    try {
        loader->loadGeneral(filePath, fileBuffer, DkLoadOption::highquality);
    } catch (...) {
        qWarning() << "Unhandled exception in loadGeneral()";
    }

    return loader;
}

bool DkImageContainer::saveMetaData()
{
    if (!mLoader) {
        return false;
    }

    return saveMetaDataIntern(filePath(), mLoader, mFileBuffer);
}

bool DkImageContainer::saveMetaDataIntern(const QString &filePath,
                                          QSharedPointer<DkBasicLoader> loader,
                                          QSharedPointer<QByteArray> fileBuffer)
{
    return loader->saveMetaData(filePath, fileBuffer);
}

bool DkImageContainer::isEdited() const
{
    return mEdited;
}

bool DkImageContainer::isSelected() const
{
    return mSelected;
}

bool DkImageContainer::setPageIdx(int skipIdx)
{
    return getLoader()->setPageIdx(skipIdx);
}

#ifdef Q_OS_WIN
std::wstring DkImageContainer::getFileNameWStr() const
{
    return mFileNameStr;
}
#endif

// DkImageContainerT --------------------------------------------------------------------
DkImageContainerT::DkImageContainerT(const DkFileInfo &fileInfo)
    : DkImageContainer(fileInfo)
{
    // our file watcher
    mFileUpdateTimer.setSingleShot(false);
    mFileUpdateTimer.setInterval(500);

    connect(&mFileUpdateTimer, &QTimer::timeout, this, &DkImageContainerT::checkForFileUpdates, Qt::UniqueConnection);
}

DkImageContainerT::~DkImageContainerT()
{
    mBufferWatcher.blockSignals(true);
    mBufferWatcher.cancel();
    mImageWatcher.blockSignals(true);
    mImageWatcher.cancel();

    // This dtor is where saveMetaData() used to be called, which called the "dangerous" overload of saveMetaData(),
    // which is dangerous because it updates the file. We consider this to be a bug.
    // The other place where the file was silently updated in the background was the release() routine, called on
    // unload. All changes should be explicitly committed, including exif notes. See issue #799. [2022, PSE]

    // we have to wait here
    mSaveImageWatcher.blockSignals(true);
}

void DkImageContainerT::clear()
{
    cancel();

    if (mFetchingImage || mFetchingBuffer)
        return;

    DkImageContainer::clear();
}

void DkImageContainerT::checkForFileUpdates()
{
    bool modified = mFileInfo.isModified();
    bool changed = false;

    // if image exists_not don't do this
    if (!mFileInfo.exists() && mLoadState == loaded) {
        changed = true;
    }

    if (mWaitForUpdate != update_loading && modified)
        mWaitForUpdate = update_pending;

    if (changed) {
        mFileUpdateTimer.stop();
        if (DkSettingsManager::param().global().askToSaveDeletedFiles) {
            getLoader()->invalidateOriginalSavePoint();
            mEdited = true;
            emit fileLoadedSignal(true);
        }
        return;
    }

    // we use our own file watcher, since the qt watcher
    // uses locks to check for updates. this might
    // be more accurate. however, the locks are pretty nasty
    // if the user e.g. wants to delete the file while watching
    // it in nomacs
    if (mWaitForUpdate == update_pending && mFileInfo.isReadable()) {
        // Leave the update pending while the user has unsaved edits.
        if (!isEdited()) {
            mWaitForUpdate = update_loading;
            loadImageThreaded(true);
        } else {
            qInfo() << "I would update now - but the image is edited...";
        }
    }
}

bool DkImageContainerT::loadImageThreaded(bool force)
{
    // check file for updates
    // without this, checkForFileUpdates() will see the modification and
    // reload the image; all this does is prevent the old image from showing
    // for a moment before that happens
    bool modified = mFileInfo.isModified();

    if (force || (!mEdited && (modified || getLoader()->isDirty()))) {
        clear();
    }

    // null file?
    if (mFileInfo.fileName().isEmpty() || !mFileInfo.exists()) {
        QString msg = tr("Sorry, the file: %1 does not exist... ").arg(fileName());
        emit showInfoSignal(msg);
        mLoadState = exists_not;
        return false;
    } else if (!mFileInfo.permission(QFile::ReadUser)) {
        QString msg = tr("Sorry, you are not allowed to read: %1").arg(fileName());
        emit showInfoSignal(msg);
        mLoadState = exists_not;
        return false;
    }

    mLoadState = loading;
    fetchFile();
    return true;
}

void DkImageContainerT::fetchFile()
{
    if (mFetchingBuffer && getLoadState() == loading_canceled) {
        mLoadState = loading; // uncancel loading - we had another call
        return;
    }
    if (mFetchingImage)
        mImageWatcher.waitForFinished();
    // I think we missed to return here
    if (mFetchingBuffer)
        return;

    // ignore doubled calls
    if (mFileBuffer && !mFileBuffer->isEmpty()) {
        bufferLoaded();
        return;
    }

    mFetchingBuffer = true; // saves the threaded call
    connect(&mBufferWatcher,
            &QFutureWatcher<QSharedPointer<QByteArray>>::finished,
            this,
            &DkImageContainerT::bufferLoaded,
            Qt::UniqueConnection);
    mBufferWatcher.setFuture(QtConcurrent::run([file = mFileInfo] {
        return loadFileToBuffer(file);
    }));
}

void DkImageContainerT::bufferLoaded()
{
    mFetchingBuffer = false;

    if (!mBufferWatcher.isCanceled())
        mFileBuffer = mBufferWatcher.result();

    if (getLoadState() == loading)
        fetchImage();
    else if (getLoadState() == loading_canceled) {
        mLoadState = not_loaded;
        clear();
        return;
    }
}

void DkImageContainerT::fetchImage()
{
    if (mFetchingBuffer)
        mBufferWatcher.waitForFinished();

    if (mFetchingImage) {
        mLoadState = loading;
        return;
    }

    if (getLoader()->hasImage() || /*!fileBuffer || fileBuffer->isEmpty() ||*/ mLoadState == exists_not) {
        loadingFinished();
        return;
    }

    qInfoClean() << "loading " << filePath();
    mFetchingImage = true;

    connect(&mImageWatcher,
            &QFutureWatcher<QSharedPointer<DkBasicLoader>>::finished,
            this,
            &DkImageContainerT::imageLoaded,
            Qt::UniqueConnection);

    mImageWatcher.setFuture(QtConcurrent::run([&] {
        return loadImageIntern(filePath(), mLoader, mFileBuffer);
    }));
}

void DkImageContainerT::imageLoaded()
{
    mFetchingImage = false;

    if (getLoadState() == loading_canceled) {
        mLoadState = not_loaded;
        clear();
        return;
    }

    // deliver image
    mLoader = mImageWatcher.result();

    loadingFinished();
}

void DkImageContainerT::loadingFinished()
{
    DkTimer dt;

    if (getLoadState() == loading_canceled) {
        mLoadState = not_loaded;
        clear();
        return;
    }

    // fix the update states
    if (mWaitForUpdate != update_idle) {
        if (!getLoader()->hasImage()) {
            mWaitForUpdate = update_pending;
            mLoadState = not_loaded;
            qInfo() << "could not load while updating - is somebody writing to the file?";
            return;
        } else {
            emit showInfoSignal(tr("updated..."));
            mWaitForUpdate = update_idle;
        }
    }

    if (!getLoader()->hasImage()) {
        mFileUpdateTimer.stop();
        mEdited = false;
        QString msg = tr("Sorry, I could not load: %1").arg(fileName());
        emit showInfoSignal(msg);
        emit fileLoadedSignal(false);
        mLoadState = exists_not;

#ifndef Q_OS_WIN
        // common issue with nomacs is kimageformats isn't installed by distro, so provide some help
        // check extension unique to kimageformats and unlikely to be disabled
        static bool installed = QImageReader::supportedImageFormats().contains(QByteArrayView{"qoi"});
        static bool dialogShown = false;

        if (!installed && !dialogShown) {
            // all kimageformats extensions as of 7ec1170
            // generate with: jq -r '.Keys[]' src/imageformats/*.json | uniq | sort | xargs -I '{}' echo '"{}",'
            static constexpr std::array<const char *, 80> knownSuffixes{
                "3fr",  "ani", "arw",  "avci", "avif", "avifs", "bw",   "cr2",  "cr3", "crw", "dcr",  "dds",
                "dng",  "eps", "epsf", "epsi", "erf",  "exr",   "ff",   "fff",  "hdp", "hdr", "heic", "heif",
                "hej2", "hif", "iff",  "iiq",  "ilbm", "im1",   "im24", "im32", "im8", "j2k", "jp2",  "jpf",
                "jxl",  "jxr", "k25",  "kdc",  "kra",  "lbm",   "mdc",  "mef",  "mos", "mrw", "nef",  "nrw",
                "ora",  "orf", "pcx",  "pdd",  "pef",  "pfm",   "phm",  "pic",  "psb", "psd", "psdt", "pxr",
                "qoi",  "raf", "ras",  "raw",  "rgb",  "rgba",  "rw2",  "rwl",  "sct", "sgi", "sr2",  "srf",
                "srw",  "sti", "sun",  "tga",  "tim",  "wdp",   "x3f",  "xcf",
            };

            const auto fileSuffix = fileInfo().suffix().toLower().toStdString();
            bool supported = std::binary_search(knownSuffixes.begin(), knownSuffixes.end(), fileSuffix);

            if (supported) {
                dialogShown = true;

                // log something in case dialog is suppressed
                qInfo() << "kimageformats supports" << fileSuffix.c_str() << "but it does not seem to be installed";

                DkMessageBox msgBox(QMessageBox::Information,
                                    tr("Failed to load file: %1").arg(fileName()),
                                    tr("The file format may not be installed by default.\n"
                                       "\n"
                                       "Installing the kimageformats plugin package from your\n"
                                       "distribution may resolve the issue.\n"
                                       "\n"
                                       "Common package names for your distribution:\n\n%1")
                                        .arg("  - kimageformat6-plugins (Ubuntu, Mint, Debian)\n"
                                             "  - kimageformats (Arch, Gentoo, Nix)\n"
                                             "  - kf6-kimageformats (Red Hat, Fedora, openSUSE)\n"),
                                    QMessageBox::Ok);
                msgBox.setCheckBoxText(tr("Don't show this again"));
                msgBox.setDefaultButton(QMessageBox::Ok);
                msgBox.setObjectName("kimageformatsDialog");
                (void)msgBox.exec();
            }
        }
#endif
        return;
    }

    // clear file buffer if it exceeds a certain size?! e.g. psd files
    if (mFileBuffer) {
        double bs = mFileBuffer->size() / (1024.0f * 1024.0f);

        // FIXME: this makes large files unrecoverable when deleted
        // if the file buffer is more than 5MB - we check if we need to delete it
        if (bs > 5 && bs > DkSettingsManager::param().resources().cacheMemory * 0.5f)
            mFileBuffer->clear();
    }

    mLoadState = loaded;
    emit fileLoadedSignal(true);
}

void DkImageContainerT::downloadFile(const QUrl &url)
{
    if (!mFileDownloader) {
        QString saveFile = DkUtils::getTemporaryFilePath(DkUtils::fileNameFromUrl(url));
        if (saveFile.isEmpty())
            return;

        qInfo() << "Downloading " << url << "to file:" << saveFile;
        mFileDownloader = QSharedPointer<FileDownloader>(new FileDownloader(url, saveFile, this));
        connect(mFileDownloader.data(),
                &FileDownloader::downloaded,
                this,
                &DkImageContainerT::fileDownloaded,
                Qt::UniqueConnection);
    } else
        mFileDownloader->downloadFile(url);
}

void DkImageContainerT::fileDownloaded(const QString &filePath)
{
    if (!mFileDownloader) {
        qDebug() << "empty fileDownloader, where it should not be";
        emit fileLoadedSignal(false);
        return;
    }

    mFileBuffer = mFileDownloader->downloadedData();

    if (!mFileBuffer || mFileBuffer->isEmpty()) {
        qDebug() << mFileDownloader->getUrl() << " not downloaded...";
        mEdited = false;
        emit showInfoSignal(tr("Sorry, I could not download:\n%1").arg(mFileDownloader->getUrl().toString()));
        emit fileLoadedSignal(false);
        mLoadState = exists_not;
        return;
    }

    if (filePath.isEmpty()) {
        setFile(DkFileInfo(mFileDownloader->getUrl().toString().split("/").last()));
    } else {
        DkFileInfo info(filePath);
        if (info.isFile()) {
            setFile(info);
        } else if (info.isZipFile()) {
            emit fileLoadedSignal(false); // stop progress bar if no loadable content
            emit zipFileDownloadedSignal(info);
            return;
        }
    }
    fetchImage(); // load from buffer
}

void DkImageContainerT::cancel()
{
    if (mLoadState != loading)
        return;

    mLoadState = loading_canceled;
}

void DkImageContainerT::receiveUpdates(bool connectSignals)
{
    // !selected - do not connect twice
    if (connectSignals && !mSelected) {
        mFileUpdateTimer.start();
    } else if (!connectSignals) {
        mFileUpdateTimer.stop();
    }

    mSelected = connectSignals;
}

bool DkImageContainerT::saveImageThreaded(const QString &filePath, int compression /* = -1 */)
{
    return saveImageThreaded(filePath, getLoader()->lastImage(), compression);
}

bool DkImageContainerT::saveImageThreaded(const QString &filePath, const QImage saveImg, int compression /* = -1 */)
{
    if (isSaving()) {
        emit showInfoSignal(tr("Sorry, another save is in progress"));
        return false;
    }

    mSaveImageWatcher.waitForFinished();

    QFileInfo fInfo = QFileInfo(filePath);

    if (saveImg.isNull()) {
        QString msg = tr("I can't save an empty file, sorry...\n");
        emit errorDialogSignal(msg);
        return false;
    }
    if (!fInfo.absoluteDir().exists()) {
        QString msg = tr("Sorry, the directory: %1  does not exist\n").arg(filePath);
        emit errorDialogSignal(msg);
        return false;
    }
    if (fInfo.exists() && !fInfo.isWritable()) {
        QString msg = tr("Sorry, I can't write to the file: %1").arg(fInfo.fileName());
        emit errorDialogSignal(msg);
        return false;
    }

    qDebug() << "attempting to save: " << filePath;

    mFileUpdateTimer.stop();
    connect(&mSaveImageWatcher,
            &QFutureWatcher<QString>::finished,
            this,
            &DkImageContainerT::savingFinished,
            Qt::UniqueConnection);

    // We have to copy non-COW objects that might change during the save
    // NOTE: some file types metadata cannot be copied, in that case we
    // have to reload the metadata. The UI prevents changes to these types (for the moment).
    auto metaData = getLoader()->getMetaData();
    if (metaData->isEditable()) {
        metaData = metaData->copy();
    } else {
        metaData = QSharedPointer<DkMetaDataT>::create();
        metaData->readMetaData(fileInfo(), getFileBuffer());
    }

    // We are compressing image so reset orientation
    metaData->clearOrientation();

    mSaveImageWatcher.setProperty("filePath", filePath);
    mSaveImageWatcher.setFuture(QtConcurrent::run([=] {
        return DkBasicLoader::save(filePath, saveImg, metaData, compression);
    }));

    return true;
}

bool DkImageContainerT::saveMetaData()
{
    bool ok = DkImageContainer::saveMetaData();
    if (ok) {
        emit showInfoSignal(tr("Saved metadata: %1").arg(fileName()));
    } else {
        emit showInfoSignal(tr("Sorry, I could not save metadata: %1").arg(fileName()));
    }
    if (ok) {
        getLoader()->invalidateOriginalSavePoint();
        mEdited = false;
        getMetaData()->clearExifState();
        emit imageUpdatedSignal();
    }
    return ok;
}

QString DkImageContainerT::waitForSaveFinished() const
{
    Q_ASSERT(isSaving());

    QString savePath{};
    QEventLoop eventLoop;
    auto conn = connect(this,
                        &DkImageContainerT::fileSavedSignal,
                        this,
                        [&savePath, &eventLoop](const QString &filePath, bool saved) {
                            if (saved) {
                                savePath = filePath;
                            }
                            eventLoop.exit(0);
                        });
    eventLoop.exec(QEventLoop::ExcludeUserInputEvents);
    disconnect(conn);
    return savePath;
}

void DkImageContainerT::savingFinished()
{
    bool saved = mSaveImageWatcher.result();

    QString filePath = mSaveImageWatcher.property("filePath").toString();
    QFileInfo sInfo(filePath);

    if (!saved) {
        emit fileSavedSignal(filePath, false);
    } else {
        // unset edited state, but don't drop the history, since we might want to save again
        // the post-save option determines what happens next (file reload/load to tab etc)
        const QString originalPath = this->filePath();
        const bool samePath = sInfo.absoluteFilePath() == originalPath;
        const QString savedTarget = samePath ? QString() : sInfo.canonicalFilePath();
        if (samePath || (!savedTarget.isEmpty() && savedTarget == QFileInfo(originalPath).canonicalFilePath())) {
            getLoader()->invalidateOriginalSavePoint();
        }
        mEdited = false;
        getMetaData()->clearExifState();

        if (mSelected) {
            mFileUpdateTimer.start();
        }

        // NOTE: fileSaveSignal must emit last as handler could destroy this object
        emit imageUpdatedSignal();
        emit fileSavedSignal(filePath, true);
    }
}

void DkImageContainerT::undo()
{
    DkImageContainer::undo();
    emit imageUpdatedSignal();
}

void DkImageContainerT::redo()
{
    DkImageContainer::redo();
    emit imageUpdatedSignal();
}

void DkImageContainerT::setHistoryIndex(int idx)
{
    DkImageContainer::setHistoryIndex(idx);
    emit imageUpdatedSignal();
}

void DkImageContainerT::setMetaData(QSharedPointer<DkMetaDataT> editedMetaData,
                                    const QImage &img,
                                    const QString &editName)
{
    // Add edit history entry with explicitly edited metadata (hasMetaData()) and implicitly modified image
    getLoader()->setEditMetaData(editedMetaData, img, editName);
    setEdited();
}

void DkImageContainerT::setMetaData(QSharedPointer<DkMetaDataT> editedMetaData, const QString &editName)
{
    // Add edit history entry with explicitly edited metadata (hasMetaData()) and implicitly modified image
    getLoader()->setEditMetaData(editedMetaData, editName);
    setEdited();
}

void DkImageContainerT::setMetaData(const QString &editName)
{
    // Add edit history entry with explicitly edited metadata (hasMetaData()) and implicitly modified image
    getLoader()->setEditMetaData(editName);
    setEdited();
}

void DkImageContainerT::setEdited(bool edited /* = true */)
{
    mEdited = edited;
    emit imageUpdatedSignal();
}

void DkImageContainerT::markFileMissing()
{
    getLoader()->invalidateOriginalSavePoint();
    setEdited();
}

void DkImageContainerT::setRating(int rating)
{
    QSharedPointer<DkMetaDataT> metaDataInfo = getMetaData();
    bool succeeded = metaDataInfo->setRating(rating);
    if (!succeeded) {
        emit showInfoSignal(tr("Sorry, I cannot save rating on this image format."));
        return;
    }
    QString msg = (rating == 0) ? QObject::tr("Clear rating") : QObject::tr("Set rating to %1").arg(rating);
    setMetaData(metaDataInfo, msg);
}
}
