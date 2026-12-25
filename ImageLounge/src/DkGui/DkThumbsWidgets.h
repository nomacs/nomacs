/*******************************************************************************************************
 DkThumbsWidgets.h
 Created on:	18.09.2014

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

#pragma once

#include "DkQt5Compat.h"

#include <QGraphicsObject>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QPen>
#include <QPixmapCache>
#include <QSharedPointer>

#include <optional>
#include <vector>

#include "DkBaseWidgets.h"
#include "DkImageContainer.h"
#include "DkThumbs.h"

class QMenu;
class QMimeData;
class QToolBar;
class QLineEdit;
class QPushButton;

namespace nmc
{
class DkImageLoader;

class DkFilePreview : public DkFadeWidget
{
    Q_OBJECT

public:
    enum {
        cm_pos_west,
        cm_pos_north,
        cm_pos_east,
        cm_pos_south,
        cm_pos_dock_hor,
        cm_pos_dock_ver,

        cm_end,
    };

    explicit DkFilePreview(DkThumbLoader *loader, QWidget *parent = nullptr, Qt::WindowFlags flags = Qt::WindowFlags());

    ~DkFilePreview() override
    {
        saveSettings();
    }

    void setVisible(bool visible, bool saveSettings = true) override;

    void setWindowPosition(int position)
    {
        windowPosition = position;
        initOrientations();
    }

    int getWindowPosition()
    {
        return windowPosition;
    }

    void cancelLoading();

public slots:
    void moveImages();
    void updateThumbs(QVector<QSharedPointer<DkImageContainerT>> images);
    void setFileIndex(int fileIdx);
    void newPosition();

signals:
    void loadFileSignal(const QString &filePath) const;
    void changeFileSignal(int idx) const;
    void positionChangeSignal(int pos) const;
    void showThumbsDockSignal(bool show) const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void loadSettings();
    void saveSettings();
    void resetThumbs();

private:
    QTransform worldMatrix;

    QPoint lastMousePos;
    QPoint enterPos;
    Qt::Orientation orientation;
    QTimer *moveImageTimer;

    QRectF bufferDim; // dimensions of virtual film strip
    QVector<QRectF> thumbRects; // thumb rects within bufferDim

    QLinearGradient leftGradient;
    QLinearGradient rightGradient;

    int mouseTrace;
    int currentFileIdx;
    int oldFileIdx;
    float currentDx;
    QLabel *wheelButton;

    int selected;
    float winPercent;
    float borderTrigger;

    int xOffset;
    int yOffset;
    int minHeight;

    int windowPosition;

    QRectF newFileRect;
    bool scrollToCurrentImage;
    bool isPainted;

    QMenu *contextMenu;
    QVector<QAction *> contextMenuActions;

    std::vector<DkFileInfo> mFiles{};

    struct Thumb {
        LoadThumbnailRequest request{};
        QImage image{};
        bool notExist{};
        bool fromExif{};
        bool loading{};
    };

    QHash<QString, Thumb> mThumbs;
    DkThumbLoader *mThumbLoader;
    QHash<ThumbnailId, QString> mThumbRequests;

    void init();
    void initOrientations();
    void drawThumbs(QPainter *painter);
    QImage applyFadeOut(const QLinearGradient &gradient, const QRectF &imgRect, const QImage &img);
    void drawSelectedEffect(QPainter *painter, const QRectF &r);
    void drawCurrentImgEffect(QPainter *painter, const QRectF &r);
    void drawNoImgEffect(QPainter *painter, const QRectF &r);
    void createContextMenu();
};

class DkThumbLabel : public QGraphicsObject
{
    Q_OBJECT

public:
    DkThumbLabel(DkThumbLoader *thumbLoader,
                 const DkFileInfo &fileInfo,
                 bool fillSquare,
                 QGraphicsItem *parent = nullptr);
    ~DkThumbLabel() override;

    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void cancelLoading();
    QString filePath() const;
    QImage image() const;
    void setFillSquare(bool value);
    void setFileInfo(const DkFileInfo &info);

    int index() const
    {
        return mIndex;
    }

    int row() const
    {
        return mRow;
    }

    int col() const
    {
        return mCol;
    }

    void setGridPos(int index, int row, int col)
    {
        mIndex = index;
        mRow = row;
        mCol = col;
    }

    void fetchThumb(float devicePixelRatio);

signals:
    void loadFileSignal(const QString &filePath, bool newTab) const;
    void showFileSignal(const QString &filePath = QString()) const;

private:
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget = nullptr) override;
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
    void updateTooltip(const QImage &thumb, bool fromExif);
    void generatePixmap(const QImage &thumb);
    void onThumbnailLoaded(ThumbnailId id, const QString &filePath, const QImage &thumb, bool fromExif);
    void onThumbnailLoadFailed(ThumbnailId id, const QString &filePath);
    std::optional<QPixmap> pixmap() const;

    QGraphicsTextItem mText;
    QString mFilePath;
    QString mTooltip;
    std::optional<QPixmapCache::Key> mPixmapKey = std::nullopt;
    QPen mSelectPen;
    QBrush mSelectBrush;
    DkThumbLoader *mThumbLoader = nullptr;
    LoadThumbnailRequest mThumbRequest{};
    bool mThumbNotExist = false;
    bool mFetchingThumb = false;
    qreal mDevicePixelRatio = 1.0;
    LoadThumbnailOption mThumbOption = LoadThumbnailOption::none;
    bool mIsHovered = false;
    bool mFillSquare = false;
    int mIndex{}, mRow{}, mCol{};

    static constexpr QColor sNoImagePen = QColor(150, 150, 150);
    static constexpr QColor sNoImageBrush = QColor(100, 100, 100, 50);
};

class DllCoreExport DkThumbScene : public QGraphicsScene
{
    Q_OBJECT

public:
    explicit DkThumbScene(DkThumbLoader *thumbLoader, QWidget *parent = nullptr);

    void updateLayout();
    QStringList getSelectedFiles() const;
    QVector<DkThumbLabel *> getSelectedThumbs() const;
    void thumbClicked(DkThumbLabel *thumb, QMouseEvent *event);
    void setImageLoader(QSharedPointer<DkImageLoader> loader);
    void copyImages(const QMimeData *mimeData, const Qt::DropAction &da = Qt::CopyAction) const;
    bool allThumbsSelected() const;
    void ensureVisible(const QString &path) const;
    void viewportChanged(const QRectF &portRect);
    /**
     * @brief minimal set of rectangles that cover all opaque areas (for frameless window mask)
     */
    QVector<QRect> getOpaqueArea() const;

public slots:
    void updateThumbLabels();
    void cancelLoading();
    void increaseThumbs();
    void decreaseThumbs();
    void toggleSquaredThumbs(bool squares);
    void toggleThumbLabels(bool show);
    void resizeThumbs(float dx);
    void showFile(const QString &filePath = QString());
    void selectAllThumbs(bool select = true);
    void updateThumbs(QVector<QSharedPointer<DkImageContainerT>> thumbs);
    void deleteSelected();
    void copySelected() const;
    void pasteImages() const;
    void renameSelected() const;

signals:
    void loadFileSignal(const QString &filePath, bool newTab) const;

private:
    // return thumb in the middle of the (visible) view
    DkThumbLabel *getCenterThumb() const;

    void selectThumbs(bool select, int from, int to, bool extend);
    void connectLoader(QSharedPointer<DkImageLoader> loader, bool connectSignals = true);
    void keyPressEvent(QKeyEvent *event) override;
    QString currentDir() const;
    QGraphicsView *getView() const;

    int mXOffset = 0;
    int mNumRows = 0;
    int mNumCols = 0;
    int mSelectionAnchor = -1; // where to start range selection from (shift+click, shift+keypress)
    int mSelectionCursor = -1; // last visited item with keyboard or mouse click

    QVector<DkThumbLabel *> mThumbLabels;
    QSharedPointer<DkImageLoader> mLoader;
    QVector<DkFileInfo> mThumbs;
    DkThumbLoader *mThumbLoader;
    QRectF mLastViewPortRect{};
};

class DkThumbsView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit DkThumbsView(DkThumbScene *scene, QWidget *parent = nullptr);

signals:
    void updateDirSignal(const QString &dir) const;

protected:
    DkThumbScene *thumbsScene() const;

    void wheelEvent(QWheelEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

    QPointF mMouseDownPos;
};

class DllCoreExport DkThumbScrollWidget : public DkWidget
{
    Q_OBJECT

public:
    explicit DkThumbScrollWidget(DkThumbLoader *thumbLoader,
                                 QWidget *parent = nullptr,
                                 Qt::WindowFlags flags = Qt::WindowFlags());
    ~DkThumbScrollWidget() override;

    DkThumbScene *getThumbWidget()
    {
        return mThumbsScene;
    };

    void clear();
    void registerAction(QAction *action)
    {
        mAction = action;
    }

    QRegion getFramelessMask() const;

    void setFolderFilter(const QString &filter);
public slots:
    void setVisible(bool visible) override;
    void updateThumbs(QVector<QSharedPointer<DkImageContainerT>> thumbs);
    void setDir(const QString &dirPath);
    void enableSelectionActions();
    void setFilterFocus() const;
    void batchProcessFiles() const;
    void batchPrint() const;
    void onLoadFileTriggered();

signals:
    void updateDirSignal(const QString &dir);
    void filterChangedSignal(const QString &filters);
    void batchProcessFilesSignal(const QStringList &fileList) const;

protected:
    void createActions();
    void createToolbar();
    void resizeEvent(QResizeEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void connectToActions(bool activate = true);

    DkThumbScene *mThumbsScene = nullptr;
    DkThumbsView *mView = nullptr;

    QMenu *mContextMenu = nullptr;
    QToolBar *mToolbar = nullptr;
    QLineEdit *mFilterEdit = nullptr;
    QTimer *mFilterTimer = nullptr;
    QAction *mAction = nullptr;
    qreal mPrevDevicePixelRatio = 1.0;
    bool mActive{};
};

class DkRecentDir
{
public:
    explicit DkRecentDir(const DkFileInfo &dir, const DkFileInfoList &files = {}, bool pinned = false);

    // copy file paths from another dir
    void update(const DkRecentDir &dir);

    // add file to list of recents
    void append(const DkFileInfo &file);

    // remove paths from recent files/pinned files settings
    void removeFromHistory() const;

    bool operator==(const DkRecentDir &dir) const
    {
        return mDir == dir.mDir;
    }

    bool isEmpty() const
    {
        return mFiles.isEmpty();
    }

    bool isPinned() const
    {
        return mIsPinned;
    }

    QString dirName() const;
    QString dirPath() const;

    DkFileInfo firstFile() const
    {
        return mFiles.value(0);
    }

    QString firstFilePath() const
    {
        return mFiles.value(0).path();
    }

    // get up to max most-recent files
    DkFileInfoList files(int max = -1) const;

    // get up to max most-recent paths
    QStringList filePaths(int max = -1) const;

private:
    DkFileInfo mDir;
    DkFileInfoList mFiles;
    bool mIsPinned = false;
};

class DkRecentDirManager
{
public:
    DkRecentDirManager();

    QList<DkRecentDir> recentDirs() const
    {
        return mDirs;
    }

    DllCoreExport static bool isEmpty();

private:
    QList<DkRecentDir> genFileLists(const QStringList &filePaths, bool pinned = false);

    QList<DkRecentDir> mDirs;
};

class DkThumbPreviewLabel : public QLabel
{
    Q_OBJECT

public:
    DkThumbPreviewLabel(const QString &filePath,
                        DkThumbLoader *thumbLoader,
                        int thumbSize = 100,
                        QWidget *parent = nullptr,
                        Qt::WindowFlags f = Qt::WindowFlags());

signals:
    void loadFileSignal(const QString &filePath, bool newTab);

public slots:
    void thumbLoaded(ThumbnailId id, const QString &filePath, const QImage &img);

protected:
    void mousePressEvent(QMouseEvent *ev) override;

    int mThumbSize = 100;
    DkThumbLoader *mLoader{};
    QString mFilePath;
    ThumbnailId mThumbId{};
};

class DllCoreExport DkRecentDirWidget : public DkWidget
{
    Q_OBJECT

public:
    DkRecentDirWidget(const DkRecentDir &rde, DkThumbLoader *thumbLoader, QWidget *parent = nullptr);

signals:
    void loadFileSignal(const QString &filePath, bool newTab);
    void loadDirSignal(const QString &filePath);
    void removeSignal();

public slots:
    void onPinClicked(bool checked);
    void onRemoveClicked();
    void onLoadDirClicked();

protected:
    DkRecentDir mRecentDir;
    QVector<DkThumbLabel> mThumbs;

    enum {
        button_load_dir = 0,
        button_pin,
        button_remove,

        button_end
    };

    QVector<QPushButton *> mButtons;

    void createLayout(DkThumbLoader *);
    void mousePressEvent(QMouseEvent *event) override;
    void enterEvent(DkEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
};

class DllCoreExport DkRecentFilesWidget : public DkWidget
{
    Q_OBJECT

public:
    explicit DkRecentFilesWidget(DkThumbLoader *thumbLoader, QWidget *parent = nullptr);

    void registerAction(QAction *action)
    {
        mAction = action;
    }

    QRegion getFramelessMask() const;

signals:
    void loadFileSignal(const QString &filePath, bool newTab);
    void loadDirSignal(const QString &filePath);
    void emptySignal();

public slots:
    void entryRemoved();
    void setVisible(bool visible) override;

protected:
    void createLayout();
    void updateList();

    QScrollArea *mScrollArea = nullptr;

private:
    QAction *mAction = nullptr;
    DkThumbLoader *mThumbLoader;
    bool mEmpty{true};
};
}
