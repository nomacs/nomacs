/*******************************************************************************************************
 DkImageLoader.h
 Created on:	21.04.2011

 nomacs is a fast and small image viewer with the capability of synchronizing multiple instances

 Copyright (C) 2011-2013 Markus Diem <markus@nomacs.org>
 Copyright (C) 2011-2013 Stefan Fiel <stefan@nomacs.org>
 Copyright (C) 2011-2013 Florian Kleber <florian@nomacs.org>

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

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>

#include "DkImageContainer.h"

#ifdef Q_OS_LINUX
typedef unsigned char byte;
#endif

// Qt defines
class QFileSystemWatcher;
class QUrl;

namespace nmc
{

/**
 * This class is a basic image loader class.
 * It takes care of the file watches for the current folder,
 * holds the currently displayed image,
 * calls the load routines
 * and saves the image or the image metadata.
 **/
class DllCoreExport DkImageLoader : public QObject
{
    Q_OBJECT

public:
    DkImageLoader();
    ~DkImageLoader() override;

    DkFileInfoList updateSubFolders(const QString &rootDirPath);

    void rotateImage(double angle);
    QSharedPointer<DkImageContainerT> getCurrentImage() const;
    QString filePath() const;

    QVector<QSharedPointer<DkImageContainerT>> getImages();
    void setImage(const QImage &img, const QString &editName);
    void setImage(QSharedPointer<DkImageContainerT> img);
    void setCurrentImage(QSharedPointer<DkImageContainerT> newImg);
    void sort();

    // file selection
    void firstFile();
    void lastFile();
    QSharedPointer<DkImageContainerT> getSkippedImage(int skipIdx, bool recursive = false, int currFileIdx = 0);

    QString getDirPath() const;
    /**
     * @brief set current dir and file but don't load any image
     * @param info directory
     * @note reads dir contents and emits updateDirSignal()
     */
    void setCurrentDir(const DkFileInfo &info);
    bool hasMovie() const;
    bool hasSvg() const;

    void activate(bool isActive = true);
    bool hasImage() const;
    bool isEdited() const;
    int numFiles() const;
    QImage getPixmap();

    /**
     * @brief update state on external file change
     * @param filePath file path of the changed file
     * @note DkImageLoader only tracks dir changes (file added/removed) or
     *       changes to the current file. This function is called when there
     *       is known to be a change to some other file it isn't tracking.
     */
    void fileUpdated(const QString &filePath) const;

    enum class SaveReason {
        user, // normal save/save-as menu action
        forced, // save forced by closing a modified file
        paste, // save forced by pasting or dropping image buffer
        temporary, // saving temporary file
    };

signals:
    void updateSpinnerSignalDelayed(bool start = false, int timeDelayed = 700) const;
    void setPlayer(bool play) const;

    // new signals
    void imageUpdatedSignal(QSharedPointer<DkImageContainerT> image) const;
    void imageUpdatedSignal(int idx) const; // folder scrollbar needs that
    void imageLoadedSignal(QSharedPointer<DkImageContainerT> image, bool loaded = true) const;
    void showInfoSignal(const QString &msg, int time = 3000, int position = 0) const;
    void updateDirSignal(QVector<QSharedPointer<DkImageContainerT>> images) const;
    void imageHasGPSSignal(bool hasGPS) const;
    void saveStartedSignal(QSharedPointer<nmc::DkImageContainerT> imgC, nmc::DkImageLoader::SaveReason reason) const;
    void filterChangedSignal(const QString &filter) const;

public slots:
    void undo();
    void redo();
    void changeFile(int skipIdx);
    void directoryChanged(const QString &path = QString());
    void saveFileWeb(const QImage &saveImg);
    /**
     * @brief Save/SaveAs dialogs
     * @param saveImg image to save
     * @param silent if true, the user wants "Save" and not "Save As"
     * @note "Save" falls back to "Save As" if it is not supported
     */
    bool saveUserFile(const QImage &saveImg, bool silent, SaveReason reason);
    bool copyUserFile();
    /**
     * @brief Saves a file without dialog prompts, potentially overwriting, in a background thread
     * @param filename file path
     * @param saveImg image to be saved, or use the current image
     * @param fallbackFilter filedialog filter if file path has no extension ("JPEG (*.jpg *.jpeg)")
     * @param compression the compression method/level, -1 for default
     * @param reason the reason for saving which can change the flow
     * @warning if the file already exists, it will be replaced.
     * @note if there is no current image, it is set to the save file path
     **/
    bool saveFile(const QString &filename,
                  const QImage &saveImg,
                  const QString &fallbackFilter,
                  int compression,
                  SaveReason reason);
    bool isSaving() const;
    void load(QSharedPointer<DkImageContainerT> image = QSharedPointer<DkImageContainerT>());
    void load(const DkFileInfo &filePath);
    void downloadFile(const QUrl &url);
    bool deleteFile();
    /**
     * @brief Save image to unique filename in temporary directory
     * @param img the image to save
     * @param baseName prefix of temporary file
     * @param suffix file format ("png")
     * @note if there is no current image, it is set to the temporary file
     **/
    bool saveTempFile(const QImage &img, const QString &baseName, const QString &suffix, SaveReason reason);

    QString folderFilter() const
    {
        return mFolderFilterString;
    }
    void setFolderFilter(const QString &filter);

    // load or update dir; emit updateDirSignal if there is a change
    bool loadDir(const QString &newDirPath, bool scanRecursive = true);
    void loadDirRecursive(const QString &newDirPath);
    void errorDialog(const QString &msg) const;
    void loadFileAt(int idx);

    // new slots
    void currentImageUpdated() const;
    void imageLoaded(bool loaded = false);
    void imagesSorted();

    /**
     * promptSaveBeforeUnload checks whether the image has been edited,
     * and asks whether the user want to save or discard the changes.
     * Returns true if succeeded.
     * Returns false if the user canceled the operation.
     * */
    bool promptSaveBeforeUnload();
    /**
     * @brief release memory and reload the current image and directory
     */
    void reloadImage();
    /**
     * @brief release memory and drop the current image
     */
    void unload();
    void showOnMap();

protected:
    // functions
    void connectActions(bool activate);
    void updateCacher(QSharedPointer<DkImageContainerT> imgC);
    int getSubFolderIdx(int fromIdx, bool forward) const;
    void updateHistory();
    void sortImages();
    void sortImagesThreaded(QVector<QSharedPointer<DkImageContainerT>> images);
    void createImages(const DkFileInfoList &files, bool sort = true);
    QVector<QSharedPointer<DkImageContainerT>> sortImages(QVector<QSharedPointer<DkImageContainerT>> images) const;
    void receiveUpdates(bool connectSignals);

    static QStringList getFoldersRecursive(const QString &dirPath);

    QString getCopyPath() const;

    QSharedPointer<DkImageContainerT> findOrCreateFile(const QString &filePath) const;
    QSharedPointer<DkImageContainerT> findFile(const QString &filePath) const;
    int findFileIdx(const QString &filePath, const QVector<QSharedPointer<DkImageContainerT>> &images) const;

    bool hasFile() const;
    QString fileName() const;

    void updateDirWatcher();

    /**
     * @brief emit signals for current dir updated, even if the contents are the same
     */
    void emitDirUpdated() const;

    /**
     * @brief track dir contents to ignore unecesssary updates
     * @return true if files were added or removed
     */
    bool updateDirContents(const DkFileInfoList &files);

    /**
     * @brief warn user about data loss or other caveats when overwriting
     * @return true if OK to proceed to overwrite
     */
    bool acceptOverwriteWarnings() const;

    QString mFolderFilterString; // are deleted if a new folder is opened

    bool mDirUpdated = false; // true to force reload of current dir
    QTimer mLoadDirTimer; // active when dir update is deferred
    QElapsedTimer mLastLoadDirTimer; // time since last dir update

    QString mCurrentDir;
    QString mCopyDir;
    QFileSystemWatcher *mDirWatcher = nullptr;
    QStringList mSubFolders;
    QVector<QSharedPointer<DkImageContainerT>> mImages;
    QSharedPointer<DkImageContainerT> mCurrentImage;
    bool mSortingImages = false;
    bool mSortingIsDirty = false;
    bool mOrientationWarningShown = false;
    bool mSaveOrientationWarningShown = false;
    QFutureWatcher<QVector<QSharedPointer<DkImageContainerT>>> mCreateImageWatcher;
    QVector<QMetaObject::Connection> mActionConns;
    QSet<QString> mFileSet{};
};
}
