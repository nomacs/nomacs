/*******************************************************************************************************
 DkViewPort.h
 Created on:	05.05.2011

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

#include "DkBaseViewPort.h"
#include "DkImageContainer.h"
#include "DkMath.h"
#include "DkTimer.h"

class QVBoxLayout;
class QMimeData;
class QTimer;

namespace nmc
{
class DkImageLoader;
class DkControlWidget;
class DkPluginContainer;
class DkBaseManipulator;
class DkResizeDialog;
class DkThumbLoader;
class DkFadeButton;

class DllCoreExport DkViewPort : public DkBaseViewPort
{
    Q_OBJECT

public:
    explicit DkViewPort(DkThumbLoader *thumbLoader, QWidget *parent = nullptr);
    ~DkViewPort() override;

    void zoom(double factor = 0.5, const QPointF &center = QPointF(-1, -1), bool force = false) override;

    void setFullScreen(bool fullScreen);

    void setPaintWidget(QWidget *widget, bool removeWidget);

    // getter
    QSharedPointer<DkImageContainerT> imageContainer() const;
    void setImageLoader(QSharedPointer<DkImageLoader> newLoader);
    DkControlWidget *getController() const;

    // map window location (cursor position) to image pixel location, return {-1,-1} if out of bounds
    // TODO: this shadows a similar method in DkBaseViewPort, need to investigate
    // whether this should be an override later.
    QPoint mapToImage(const QPoint &windowPos) const;

    virtual QRegion getFramelessMask() const;

signals:
    void sendTransformSignal(QTransform transform, QTransform imgTransform, QPointF canvasSize) const;
    void sendNewFileSignal(qint16 op, QString filename = "") const;
    void movieLoadedSignal(bool isMovie) const;
    void infoSignal(const QString &msg) const; // needed to forward signals
    void addTabSignal(const QString &filePath) const;
    void zoomSignal(double zoomLevel) const;
    void mouseClickSignal(QMouseEvent *event, QPoint imgPos) const;
    void showProgress(bool show, int time = -1) const;
    void viewImageChanged() const;

public:
    void fullView() override;

    // tcp actions
    void tcpSynchronize(QTransform relativeMatrix = QTransform(), bool force = false);

    // file actions
    void loadFile(const QString &filePath);
    void loadNextFileFast();
    void loadPrevFileFast();
    void loadFileFast(int skipIdx);
    // void loadFile(int skipIdx);
    bool unloadImage();
    virtual void deactivate(); // take viewport out of image-viewing mode (for empty mode, batch mode, etc)
    void cropImage(const DkRotatingRect &rect, const QColor &bgCol, bool cropToMetaData);

    // image saving
    bool isEdited() const;
    QImage getImage() const override;

    void updateLoadedImage();
    void setEditedImage(QSharedPointer<DkImageContainerT> img);
    void setImage(const QImage &newImg) override;

    bool isAnimationRunning() const
    {
        return mAnimationTimer->isActive();
    }

protected:
    void resetView() override;
    void togglePattern(bool show) override;
    void eraseBackground(QPainter &painter) const override;
    void getPixelInfo(const QPoint &pos);

    // events
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

    QImage mImgBg;

    DkControlWidget *mController = nullptr;

    virtual void onLoadStarted(QSharedPointer<DkImageContainerT> image);
    virtual void onImageLoaded(QSharedPointer<DkImageContainerT> image, bool loaded);

private:
    [[nodiscard]] ZoomPos calcZoomCenter(const QPointF &center, double factor) const override;
    void emitZoomSignal();
    QString getCurrentPixelHexValue();
    void connectLoader(QSharedPointer<DkImageLoader> loader, bool connectSignals = true);

    void rotateCW();
    void rotateCCW();
    void rotate180();
    void resizeImage();
    void deleteImage();

    // tcp actions
    void tcpSetTransforms(QTransform worldMatrix, QTransform imgMatrix, QPointF canvasSize);
    void tcpSetWindowRect(QRect rect);
    void tcpForceSynchronize();
    void tcpLoadFile(qint16 idx, const QString &filename);

    // file actions
    void reloadFile();
    void loadFirst();
    void loadLast();
    void loadSkipNext10();
    void loadSkipPrev10();
    void repeatZoom();

    void applyPlugin(DkPluginContainer *plugin, const QString &key);

    // File saving
    void saveFile();
    void saveFileAs(bool silent = false);
    void saveFileWeb();
    void setAsWallpaper();

    // copy & paste
    void copyPixelColorValue();
    void copyImageBuffer();
    void copyImagePath();
    QMimeData *createMimeForDrag() const;

    // image manipulators
    void applyManipulator();
    void manipulatorApplied();

    void pauseMovie(bool paused);
    bool confirmUnload(); // asks to save changes, returns false if the user cancels
    void releaseImage(); // stops animation/svg and notifies the controller
    void stopMovie();
    void loadMovie();
    void loadSvg();
    void nextMovieFrame();
    void previousMovieFrame();
    void updateMovieFrameInfo(int frameNumber);
    void animateFade();

    // functions
    int swipeRecognition(QPoint start, QPoint end);
    void swipeAction(int swipeGesture);

    void createShortcuts();
    void drawPolygon(QPainter &painter, const QPolygon &polygon);
    void showZoom();

    QTimer *mRepeatZoomTimer = nullptr;
    QPoint mRepeatZoomCenter;

    // fading stuff
    QTimer *mAnimationTimer = nullptr;
    DkTimer mAnimationTime;
    QImage mAnimationBuffer;
    RenderParams mAnimationParams;
    double mAnimationValue = 0;
    QString mPrevFilePath;

    QVBoxLayout *mPaintLayout = nullptr;
    QSharedPointer<DkImageLoader> mLoader = QSharedPointer<DkImageLoader>();
    QWeakPointer<DkImageLoader> mDisplayedLoader{}; // loader of the tab whose image is shown
    DkResizeDialog *mResizeDialog = nullptr;

    QPoint mCurrentPixelPos;

    int mWheelAccumulator = 0; // accumulates high-resolution wheel deltas for image navigation

    DkRotatingRect mCropRect;

    DkFadeButton *mNextButton = nullptr;
    DkFadeButton *mPrevButton = nullptr;

    // image manipulators
    QFutureWatcher<QImage> mManipulatorWatcher;
    QSharedPointer<DkBaseManipulator> mActiveManipulator;

    QSharedPointer<QBuffer> mMovieIo;

    bool mGestureStarted = false;

    // Fading stuff
    bool mAnimationBufferHasAlpha = false;
    bool mNextSwipe = true;
    bool mIsFirstFile = true;
};

class DllCoreExport DkViewPortFrameless : public DkViewPort
{
    Q_OBJECT

public:
    explicit DkViewPortFrameless(DkThumbLoader *thumbLoader, QWidget *parent = nullptr);
    ~DkViewPortFrameless() override = default;

    QRegion getFramelessMask() const override;

public slots:
    void moveViewInWidgetCoords(const QPointF &delta) override;

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

    void drawFrame(QPainter &painter);
    void eraseBackground(QPainter &painter) const override;

    void onLoadStarted(QSharedPointer<DkImageContainerT> image) override;
    void onImageLoaded(QSharedPointer<DkImageContainerT> image, bool loaded = true) override;

private:
    void deactivate() override;

    QVector<QAction *> mStartActions;
    QVector<QIcon> mStartIcons;
    QVector<QRectF> mStartActionsRects;
    QVector<QPixmap> mStartActionsIcons;
    QRectF mStartBgRect;
    QRegion mBgMask{};

    [[nodiscard]] ZoomPos calcZoomCenter(const QPointF &center, double factor) const override;
    void controlImagePosition() override;
    void centerImage() override;

    bool mPreventRecentering = false;
    bool mDrawFramelessUI = false;
};

class DllCoreExport DkViewPortContrast : public DkViewPort
{
    Q_OBJECT

public:
    explicit DkViewPortContrast(DkThumbLoader *thumbLoader, QWidget *parent = nullptr);
    ~DkViewPortContrast() override;

    void connectActions();
signals:
    void tFSliderAdded(qreal pos) const;
    void imageModeSet(int mode) const;
    void cancelPickColor() const;

public slots:
    void changeChannel(int channel);
    void changeColorTable(const QGradientStops &stops);
    void pickColor(bool enable);
    void updateImage(bool enable);

protected:
    QImage getImage() const override;
    void setImage(const QImage &newImg) override;

    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    bool mDrawFalseColorImg = false;
    bool mIsColorPickerActive = false;
    int mActiveChannel = 0;

    QVector<QImage> mImgs;
    QVector<QRgb> mColorTable;
};

}
