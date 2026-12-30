/*******************************************************************************************************
 DkBaseViewPort.cpp
 Created on:	03.07.2013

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

#include "DkBaseViewPort.h"

#include "DkActionManager.h"
#include "DkSettings.h"
#include "DkShortcuts.h"
#include "DkStatusBar.h"
#include "DkUtils.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QDebug>
#include <QMainWindow>
#include <QMovie>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QShortcut>
#include <QSvgRenderer>
#include <QSwipeGesture>
#include <QTimer>
#include <QtGlobal>

#include <algorithm>
#include <cfloat>

namespace nmc
{
// DkBaseViewport --------------------------------------------------------------------
DkBaseViewPort::DkBaseViewPort(bool inDialog, QWidget *parent)
    : QGraphicsView(parent)
    , mForceFastRendering{inDialog}
    , mZeroPanControl{inDialog}
{
    grabGesture(Qt::PanGesture);
    grabGesture(Qt::PinchGesture);
    grabGesture(Qt::SwipeGesture);
    setAttribute(Qt::WA_AcceptTouchEvents);

    mViewportRect = QRect(0, 0, width(), height());

    mAltMod = DkSettingsManager::param().global().altMod;
    mCtrlMod = DkSettingsManager::param().global().ctrlMod;

    mZoomTimer = new QTimer(this);
    mZoomTimer->setSingleShot(true);
    connect(mZoomTimer, &QTimer::timeout, this, &DkBaseViewPort::stopBlockZooming);
    connect(&mImgStorage, &DkImageStorage::imageUpdated, this, QOverload<>::of(&DkBaseViewPort::update));

    if (DkSettingsManager::param().display().defaultBackgroundColor)
        setObjectName("DkBaseViewPortDefaultColor");
    else
        setObjectName("DkBaseViewPort");

    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    setMouseTracking(true);

    setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
    setMinimumSize(10, 10);

    // disable Qt default keys, prevent keyPressEvent() keys from being broken by shortcuts
    DkShortcutEventFilter::reserveKeys(this,
                                       {
                                           DkActionManager::shortcut_zoom_in,
                                           DkActionManager::shortcut_zoom_out,
                                           DkActionManager::shortcut_zoom_in_alt,
                                           DkActionManager::shortcut_zoom_out_alt,
                                       });

    // connect pan actions
    const DkActionManager &am = DkActionManager::instance();
    connect(am.action(DkActionManager::view_pan_left), &QAction::triggered, this, &DkBaseViewPort::panLeft);
    connect(am.action(DkActionManager::view_pan_right), &QAction::triggered, this, &DkBaseViewPort::panRight);
    connect(am.action(DkActionManager::view_pan_up), &QAction::triggered, this, &DkBaseViewPort::panUp);
    connect(am.action(DkActionManager::view_pan_down), &QAction::triggered, this, &DkBaseViewPort::panDown);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &DkBaseViewPort::scrollVertically);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, &DkBaseViewPort::scrollHorizontally);

    mHideCursorTimer = new QTimer(this);
    mHideCursorTimer->setInterval(3000);
    connect(mHideCursorTimer, &QTimer::timeout, this, &DkBaseViewPort::hideCursor);
}

DkBaseViewPort::~DkBaseViewPort() = default;

void DkBaseViewPort::setMinZoomLevelTo1()
{
    updateImageMatrix();
    mMinZoom = 1 / mImgMatrix.m11();
    emit zoomLevelRangeChanged();
}

// zoom - pan --------------------------------------------------------------------
void DkBaseViewPort::resetView()
{
    mWorldMatrix.reset();
    changeCursor();

    update();
}

void DkBaseViewPort::fullView()
{
    mWorldMatrix.reset();
    zoom(1.0 / mImgMatrix.m11());
    changeCursor();

    update();
}

void DkBaseViewPort::togglePattern(bool show)
{
    DkSettingsManager::param().display().tpPattern = show;
    update();
}

void DkBaseViewPort::panLeft()
{
    const qreal delta = -sPanFraction * static_cast<qreal>(width());
    moveViewInWidgetCoords(QPointF(delta, 0));
}

void DkBaseViewPort::panRight()
{
    const qreal delta = sPanFraction * static_cast<qreal>(width());
    moveViewInWidgetCoords(QPointF(delta, 0));
}

void DkBaseViewPort::panUp()
{
    const qreal delta = -sPanFraction * static_cast<qreal>(height());
    moveViewInWidgetCoords(QPointF(0, delta));
}

void DkBaseViewPort::panDown()
{
    const qreal delta = sPanFraction * static_cast<qreal>(height());
    moveViewInWidgetCoords(QPointF(0, delta));
}

void DkBaseViewPort::moveViewInImageCoords(const QPointF &delta)
{
    // Reuse the logic
    moveViewInWidgetCoords(delta * zoomLevel());
}

void DkBaseViewPort::moveViewInWidgetCoords(const QPointF &delta)
{
    QPointF lDelta = delta;
    const QSizeF imgWorldRect = imageViewSize();
    if (imgWorldRect.width() < width())
        lDelta.setX(0);
    if (imgWorldRect.height() < height())
        lDelta.setY(0);

    translateViewInWidgetCoords(lDelta.x(), lDelta.y());
    controlImagePosition();
    update();
}

void DkBaseViewPort::translateViewInWidgetCoords(qreal x, qreal y)
{
    mWorldMatrix.translate(x / mWorldMatrix.m11(), y / mWorldMatrix.m22());
}

void DkBaseViewPort::zoomIn()
{
    zoomLeveled(1.5);
}

void DkBaseViewPort::zoomOut()
{
    zoomLeveled(0.5);
}

void DkBaseViewPort::zoomLeveled(double factor, const QPointF &center)
{
    const DkZoomConfig &config = DkZoomConfig::instance();
    zoom(config.nextFactor(zoomLevel(), factor), center, config.useLevels());
}

void DkBaseViewPort::zoom(double factor, const QPointF &center, bool force)
{
    if (mImgStorage.isEmpty()) {
        return;
    }

    // limit zoom out ---
    if (mWorldMatrix.m11() * factor < mMinZoom && factor < 1) {
        // clamp to minimum, if we are close do nothing to prevent updates
        if (qFuzzyCompare(mWorldMatrix.m11(), mMinZoom)) {
            return;
        }

        factor = mMinZoom / mWorldMatrix.m11();
    }

    // reset view & block if we pass the 'image fit to screen' on zoom out
    if (mWorldMatrix.m11() > 1 && mWorldMatrix.m11() * factor < 1 && !force) {
        mBlockZooming = true;
        mZoomTimer->start(500);
        if (mResetWhenZoomPastFit) {
            resetView();
            return;
        }
    }

    // reset view if we pass the 'image fit to screen' on zoom in
    if (mResetWhenZoomPastFit && mWorldMatrix.m11() < 1 && mWorldMatrix.m11() * factor > 1 && !force) {
        resetView();
        return;
    }

    // limit zoom in ---
    if (zoomLevel() > sMaxZoomLevel && factor > 1) {
        return;
    }

    const ZoomPos pos = calcZoomCenter(center, factor);

    zoomToPoint(factor, pos.pos);

    controlImagePosition();
    if (pos.recenter) {
        centerImage();
    }
    changeCursor();

    update();
}

DkBaseViewPort::ZoomPos DkBaseViewPort::calcZoomCenter(const QPointF &center, double /* unused */) const
{
    // if no center assigned: zoom in at the image center
    if (center.x() == -1 || center.y() == -1) {
        return {mImgViewRect.center()};
    }
    return {center};
}

namespace
{
void applyZoomAroundPos(double factor, const QPointF &pos, QTransform &matrix)
{
    // inverse the transform
    double a, b;
    matrix.inverted().map(pos.x(), pos.y(), &a, &b);

    matrix.translate(a - factor * a, b - factor * b);
    matrix.scale(factor, factor);
}
}

void DkBaseViewPort::zoomToPoint(double factor, const QPointF &pos)
{
    applyZoomAroundPos(factor, pos, mWorldMatrix);
}

void DkBaseViewPort::stopBlockZooming()
{
    mBlockZooming = false;
}

// set image --------------------------------------------------------------------
void DkBaseViewPort::setImage(const QImage &newImg)
{
    mImgStorage.setImage(newImg);
    // mImgRect = QRectF(QPointF(), getImageSize());
    const bool kz = DkSettingsManager::param().display().keepZoom;
    updateImageMatrix(kz ? DkSettings::zoom_keep_same_size : DkSettings::zoom_never_keep);
    update();
}

void DkBaseViewPort::hideCursor()
{
    if (window()->isFullScreen())
        setCursor(Qt::BlankCursor);
}

QImage DkBaseViewPort::getImage() const
{
    QImage img;
    if (mMovie && mMovie->isValid()) {
        img = mMovie->currentImage();
    } else if (mSvg && mSvg->isValid() && !mImgViewRect.isEmpty()) {
        img = QImage(mImgViewRect.size().toSize(), QImage::Format_ARGB32);
        img.fill(QColor(0, 0, 0, 0));

        QPainter p(&img);
        if (mSvg && mSvg->isValid()) {
            mSvg->render(&p, mImgViewRect);
        }
    } else {
        img = mImgStorage.image();
    }

    if (!img.colorSpace().isValid()) {
        QColorSpace srgb{QColorSpace::SRgb};
        srgb.setDescription(tr("sRGB (Unspecified)"));
        img.setColorSpace(srgb);
    }

    return img;
}

QSizeF DkBaseViewPort::getImageSize() const
{
    if (mSvg) {
        // qDebug() << "win: " << size() << "svg:" << mSvg->defaultSize() << "scaled:" <<
        // mSvg->defaultSize().scaled(size(), Qt::KeepAspectRatio);
        return mSvg->defaultSize().scaled(size(), Qt::KeepAspectRatio);
    }

    // HiDPI: Pretend the image is smaller and avoid rewriting scaling/translating logic
    // At 100%, this gives mImgViewRect.size()*dpr == img.rect().size(), so QPainter skips device scaling
    // - this must be reversed only when reaching into the image pixels (extract subimage, eyedropper tool, etc)
    // - we must take care to avoid rounding as this creates a fraction

    return QSizeF(mImgStorage.size()) / devicePixelRatioF();
}

QRectF DkBaseViewPort::getImageViewRect() const
{
    return mWorldMatrix.mapRect(mImgViewRect);
}

QSizeF DkBaseViewPort::imageViewSize() const
{
    return mWorldMatrix.m11() * mImgViewRect.size();
}

QImage DkBaseViewPort::getCurrentImageRegion()
{
    QRectF viewRect = QRectF(QPointF(), size());

    viewRect = mWorldMatrix.inverted().mapRect(viewRect);
    viewRect = (mImgMatrix.inverted() * devicePixelRatioF()).mapRect(viewRect);

    // Rect is now in image coordinates so just copy it.
    // If there is any oob condition it gets default fill
    return mImgStorage.image().copy(viewRect.toRect());
}

// events --------------------------------------------------------------------
void DkBaseViewPort::paintEvent(QPaintEvent *event)
{
    QPainter painter(viewport());

    if (!mImgStorage.isEmpty()) {
        painter.setWorldTransform(mWorldMatrix);

        // don't interpolate - we have a sophisticated anti-aliasing methods
        //// don't interpolate if we are forced to, at 100% or we exceed the maximal interpolation level
        const qreal zl = zoomLevel();
        if (!mForceFastRendering && zl - DBL_EPSILON > 1.0
            && zl <= DkSettingsManager::param().display().interpolateZoomLevel / 100.0) { // > max zoom level
            painter.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
        }

        draw(painter);
    }

    // propagate
    QGraphicsView::paintEvent(event);
}

void DkBaseViewPort::resizeEvent(QResizeEvent *event)
{
    if (event->oldSize() == event->size())
        return;

    mViewportRect = QRect(0, 0, event->size().width(), event->size().height());

    updateImageMatrix();
    centerImage();
    changeCursor();

    QGraphicsView::resizeEvent(event);
}

bool DkBaseViewPort::event(QEvent *event)
{
    // TODO: check if we still need this
    if (event->type() == QEvent::Gesture)
        return gestureEvent(static_cast<QGestureEvent *>(event));

    return QGraphicsView::event(event);
}

bool DkBaseViewPort::gestureEvent(QGestureEvent *event)
{
    if (const QGesture *swipeG = event->gesture(Qt::SwipeGesture)) {
        const auto *swipe = static_cast<const QSwipeGesture *>(swipeG);

        // thanks qt documentation : )
        if (swipe->state() == Qt::GestureFinished) {
            if (swipe->horizontalDirection() == QSwipeGesture::Left || swipe->verticalDirection() == QSwipeGesture::Up)
                qDebug() << "here comes the previous image function...";
            else
                qDebug() << "here comes the next image function...";
        }
        qDebug() << "swiping...";
    } else if (const auto *pinch = static_cast<QPinchGesture *>(event->gesture(Qt::PinchGesture))) {
        double scale = pinch->lastScaleFactor();

        if (fabs(scale - 1.0) > FLT_EPSILON) {
            zoom(scale, mapFromGlobal(pinch->centerPoint().toPoint()));
        }

        qDebug() << "[Qt] pinching...";
    } else if (/*QGesture *pan = */ event->gesture(Qt::PanGesture)) {
        qDebug() << "panning...";
    } else
        return false;

    return true;
}

// key events --------------------------------------------------------------------
void DkBaseViewPort::keyPressEvent(QKeyEvent *event)
{
    QKeyCombination kc = event->keyCombination();
    // we want to change the behaviour on auto-repeat - so we cannot use QShortcuts here...
    if (kc == DkActionManager::shortcut_zoom_in || kc == DkActionManager::shortcut_zoom_in_alt) {
        zoomLeveled(event->isAutoRepeat() ? 1.1f : 1.5f);
    }
    if (kc == DkActionManager::shortcut_zoom_out || kc == DkActionManager::shortcut_zoom_out_alt) {
        zoomLeveled(event->isAutoRepeat() ? 0.9f : 0.5f);
    }

    QWidget::keyPressEvent(event);
}

void DkBaseViewPort::keyReleaseEvent(QKeyEvent *event)
{
    // NOTE: This bypasses QGraphicsView::keyReleaseEvent,
    // which might accept and stop propagating.
    QWidget::keyReleaseEvent(event);
}

// mouse events --------------------------------------------------------------------
void DkBaseViewPort::mousePressEvent(QMouseEvent *event)
{
    // ok, start panning
    if (mWorldMatrix.m11() > 1 && !imageInside() && event->buttons() == Qt::LeftButton) {
        setCursor(Qt::ClosedHandCursor);
    }

    mPosGrab = event->pos();

    QWidget::mousePressEvent(event);
}

void DkBaseViewPort::mouseReleaseEvent(QMouseEvent *event)
{
    if (mWorldMatrix.m11() > 1 && !imageInside())
        setCursor(Qt::OpenHandCursor);

    QWidget::mouseReleaseEvent(event);
}

void DkBaseViewPort::mouseDoubleClickEvent(QMouseEvent *event)
{
    QCoreApplication::sendEvent(parentWidget(), event);
}

void DkBaseViewPort::mouseMoveEvent(QMouseEvent *event)
{
    if (mWorldMatrix.m11() > 1 && event->buttons() == Qt::LeftButton) {
        QPointF cPos = event->pos();
        QPointF dxy = (cPos - mPosGrab);
        mPosGrab = cPos;
        moveViewInWidgetCoords(dxy);
    }
    if (event->buttons() != Qt::LeftButton && event->buttons() != Qt::RightButton) {
        if (event->modifiers() == mCtrlMod && event->modifiers() != mAltMod) {
            setCursor(Qt::CrossCursor);
            // DkStatusBarManager::instance().show(true, false);
        } else if (mWorldMatrix.m11() > 1 && !imageInside()) {
            setCursor(Qt::OpenHandCursor);
        } else {
            if (!DkSettingsManager::param().app().showStatusBar) {
                DkStatusBarManager::instance().show(false, false);
            }

            if (cursor().shape() != Qt::ArrowCursor)
                unsetCursor();
        }

        if (window()->isFullScreen()) {
            mHideCursorTimer->start();
        }
    }

    QWidget::mouseMoveEvent(event);
}

void DkBaseViewPort::wheelEvent(QWheelEvent *event)
{
    double factor = -event->angleDelta().y();
    if (DkSettingsManager::param().display().invertZoom)
        factor *= -1.0;

    factor /= -1200.0;
    factor += 1.0;

    // qDebug() << "zoom factor..." << factor;
    zoomLeveled(factor, event->position());
}

void DkBaseViewPort::contextMenuEvent(QContextMenuEvent *event)
{
    // send this event to my parent...
    QWidget::contextMenuEvent(event);
}

// protected functions --------------------------------------------------------------------

DkBaseViewPort::RenderParams DkBaseViewPort::getRenderParams(double devicePixelRatio,
                                                             const QTransform &worldMatrix,
                                                             const QRectF &imgViewRect)
{
    QRectF viewRect = worldMatrix.mapRect(imgViewRect);

    auto tx = QTransform::fromScale(devicePixelRatio, devicePixelRatio);

    // Rect in device coordinates, rounded to pixels
    QRect deviceRect = tx.mapRect(viewRect).toRect();

    // Rect to draw image, with world matrix disabled
    viewRect = tx.inverted().mapRect(QRectF{deviceRect});

    // Rect to draw image, with world matrix enabled
    QRectF dstRect = worldMatrix.inverted().mapRect(viewRect);

    return {devicePixelRatio, imgViewRect, worldMatrix, dstRect, viewRect, deviceRect, deviceRect.size()};
}

void DkBaseViewPort::renderImage(QPainter &painter, const QImage &img, const RenderParams &params)
{
    // use bilinear interpolation for upsampling, to a point. QPainter doesn't offer anything else
    qreal scaleFactor = double(params.imageSize.width()) / img.size().width();
    bool bilinear = img.size() != params.imageSize && scaleFactor > 1.0 && scaleFactor < 2.0; // TODO: prefs

    painter.setRenderHint(QPainter::SmoothPixmapTransform, bilinear);
    painter.drawImage(params.dstRect, img);
}

QImage DkBaseViewPort::renderBuffer(QImage::Format format) const
{
    double dpr = devicePixelRatio();
    QImage buffer = QImage(size() * dpr, format);
    buffer.setDevicePixelRatio(dpr);
    return buffer;
}

void DkBaseViewPort::renderComposite(QPainter &painter, const QImage &img, const RenderParams &params, int flags) const
{
    painter.setWorldTransform(params.worldMatrix);
    if (flags & draw_background) {
        eraseBackground(painter);
    }
    if (flags & draw_pattern) {
        renderPattern(painter, params);
    }
    if (flags & draw_image) {
        renderImage(painter, img, params);
    }
}

void DkBaseViewPort::draw(QPainter &frontPainter, double opacity, int flags)
{
    const qreal dpr = devicePixelRatioF();
    RenderParams params = getRenderParams(dpr, frontPainter.worldTransform(), mImgViewRect);

    // this may return the size we want or give the full size image and rescale in the background
    const QImage img = mImgStorage.downsampled(params.imageSize, this);

    // draw into an offscreen buffer for display colorspace conversion
    const QColorSpace targetColorSpace = DkImage::targetColorSpace(this);

    QColorSpace srcColorSpace;
    if (mSvg && mSvg->isValid()) {
        ; // unsupported, rarely used
    } else if (mMovie && mMovie->isValid()) {
        srcColorSpace = mMovie->currentImage().colorSpace();
    } else {
        srcColorSpace = img.colorSpace();
    }

    if (!srcColorSpace.isValid()) {
        static QColorSpace srgb{QColorSpace::SRgb};
        srcColorSpace = srgb;
    }

    // this has a slight performance hit, skip if we don't need it
    std::unique_ptr<QPainter> backPainter;
    if (targetColorSpace.isValid() && srcColorSpace != targetColorSpace) {
        QSize backingSize = this->size() * dpr;
        auto format = DkImage::renderFormat(img.format());
        if (mBackBuffer.size() != backingSize || mBackBuffer.format() != format) {
            mBackBuffer = QImage(backingSize, format);
        }
        mBackBuffer.fill(Qt::transparent); // eraseBackground() does not touch all pixels
        mBackBuffer.setDevicePixelRatio(dpr);
        mBackBuffer.setColorSpace(srcColorSpace);

        backPainter = std::make_unique<QPainter>(&mBackBuffer);
        backPainter->setWorldTransform(frontPainter.worldTransform());
    }

    if (flags & draw_background) {
        eraseBackground(frontPainter); // never with opacity (transparent when frameless)
    }

    double oldOpacity = frontPainter.opacity();
    frontPainter.setOpacity(opacity);

    if ((flags & draw_pattern) && DkSettingsManager::param().display().tpPattern && mImgStorage.alphaChannelUsed()) {
        renderPattern(frontPainter, params);
    }

    if (!(flags & draw_image)) {
        frontPainter.setOpacity(oldOpacity);
        return;
    }

    QPainter &imgPainter = backPainter ? *(backPainter.get()) : frontPainter;

    if (mSvg && mSvg->isValid()) {
        mSvg->render(&imgPainter, mImgViewRect);
    } else if (mMovie && mMovie->isValid()) {
        imgPainter.drawPixmap(mImgViewRect, mMovie->currentPixmap(), mMovie->frameRect());
    } else {
        renderImage(imgPainter, img, params);
    }

    if (backPainter) {
        backPainter->end();
        // might be in-place or not
        QImage converted = DkImage::convertToColorSpaceInPlace(this, mBackBuffer);
        frontPainter.setWorldMatrixEnabled(false);
        frontPainter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        frontPainter.drawImage(params.viewRect, converted, params.deviceRect);
        frontPainter.setWorldMatrixEnabled(true);
    }

    frontPainter.setOpacity(oldOpacity);
}

void DkBaseViewPort::renderPattern(QPainter &painter, const RenderParams &params)
{
    static const QPixmap pattern(":/nomacs/img/tp-pattern.png");

    QBrush brush(pattern);

    // if there is a transform, apply it (animations, etc)
    QRectF viewRect = painter.worldTransform().mapRect(params.dstRect);

    painter.save();

    // don't scale the pattern relative to screen
    // device scaling will still be applied for HiDPI
    painter.setWorldMatrixEnabled(false);

    // anchor the pattern/rect so it doesn't "walk" when panning/zooming
    QPointF topLeft(viewRect.center() - pattern.rect().center());
    auto brushTransform = QTransform::fromTranslate(topLeft.x(), topLeft.y());
    brush.setTransform(brushTransform);

    painter.setBrush(brush);
    painter.setPen(Qt::NoPen); // no border
    painter.drawRect(viewRect);
    painter.restore();
}

void DkBaseViewPort::eraseBackground(QPainter &painter) const
{
    QBrush bgBrush = backgroundBrush();

    if (window()->isFullScreen())
        bgBrush = DkSettingsManager::param().slideShow().backgroundColor;

    if (bgBrush != Qt::NoBrush) {
        painter.setWorldMatrixEnabled(false);
        painter.fillRect(QRect(QPoint(), size()), bgBrush);
        painter.setWorldMatrixEnabled(true);
    }
}

bool DkBaseViewPort::imageInside() const
{
    return mWorldMatrix.m11() <= 1.0f || mViewportRect.contains(getImageViewRect());
}

QPointF DkBaseViewPort::mapToImagePixel(const QPointF &p)
{
    return (mWorldMatrix.inverted() * mImgMatrix.inverted() * devicePixelRatioF()).map(p);
}

void DkBaseViewPort::updateImageMatrix(std::optional<DkSettings::keepZoom> keepZoom)
{
    if (mImgStorage.isEmpty()) {
        return;
    }

    const QSizeF oldSize = mImgViewRect.size() / mImgMatrix.m11();
    const QRectF oldImgRect = mImgViewRect;
    const QTransform oldImgMatrix = mImgMatrix;
    const qreal oldZoom = zoomLevel();

    mImgMatrix.reset();

    // getImageSize() is in logical pixels; it will change if dpr changes but image remains the same!
    const QSizeF imgSize = getImageSize();
    mImgRect = QRectF(QPointF(), imgSize);

    // if the image is smaller or zoom is active: paint the image as is
    if (!mViewportRect.contains(mImgRect.toRect())) {
        mImgMatrix = scaleKeepAspectRatioAndCenter(mImgRect.size(), size());
    } else {
        const QSizeF offset = (size() - imgSize) / 2;
        mImgMatrix.translate(offset.width(), offset.height());
    }

    mImgViewRect = mImgMatrix.mapRect(mImgRect);
    emit zoomLevelRangeChanged();

    if (!keepZoom) {
        // Maintain zoom level for calls that are not from setImage()
        if (qAbs(mWorldMatrix.m11() - 1.0) > 1e-4) {
            const qreal scaleFactor = oldImgMatrix.m11() / mImgMatrix.m11();
            const QPointF offset = oldImgRect.topLeft() / scaleFactor - mImgViewRect.topLeft();

            mWorldMatrix.scale(scaleFactor, scaleFactor);
            mWorldMatrix.translate(offset.x(), offset.y());
        }
        return;
    }

    constexpr qreal sizeTol = 1e-6;
    const bool isSameSize = std::abs(oldSize.width() - mImgRect.width()) < sizeTol
        && std::abs(oldSize.height() - mImgRect.height()) < sizeTol;

    // Update mWorldMatrix according to keepZoom rules.
    switch (keepZoom.value()) {
    case DkSettings::zoom_always_keep:
        if (!isSameSize) {
            mWorldMatrix.reset();
            zoomToPoint(oldZoom / zoomLevel(), mImgViewRect.center().toPoint());
        }
        break;
    case DkSettings::zoom_keep_same_size: {
        if (!isSameSize) {
            switch (static_cast<DkSettings::keepZoomKeepSameSizeFallback>(
                DkSettingsManager::param().display().keepZoomKeepSameSizeFallback)) {
            case DkSettings::kzkss_fallback_fit_bigger_or_reset:
                mWorldMatrix.reset();
                break;
            case DkSettings::kzkss_fallback_always_fit:
                zoomToFit();
                break;
            default:
                Q_UNREACHABLE();
            }
        }
        break;
    }
    case DkSettings::zoom_never_keep:
        mWorldMatrix.reset();
        break;
    case DkSettings::zoom_always_fit:
        zoomToFit();
        break;

    default:
        Q_UNREACHABLE();
    }

    // if image is not inside, we'll align it at the top left border
    if (!mViewportRect.intersects(getImageViewRect())) {
        mWorldMatrix.translate(-mWorldMatrix.dx(), -mWorldMatrix.dy());
        centerImage();
    }
}

QTransform scaleKeepAspectRatioAndCenter(const QSizeF &src, const QSizeF &tgt)
{
    qreal s = 1;
    if (src.isValid()) {
        s = std::min(tgt.width() / src.width(), tgt.height() / src.height());
    }

    const QPointF mapped = QPointF(src.width(), src.height()) * s;
    const QPointF offset = (QPointF(tgt.width(), tgt.height()) - mapped) / 2;

    // Scale first, then recenter
    return QTransform().translate(offset.x(), offset.y()).scale(s, s);
}

void DkBaseViewPort::controlImagePosition()
{
    qreal lb;
    qreal ub;
    if (mZeroPanControl || DkSettingsManager::param().display().showScrollBars) {
        // we must not pan further if scrollbars are visible
        lb = 0;
        ub = 0;
    } else {
        // default behavior
        lb = mViewportRect.width() / 2;
        ub = mViewportRect.height() / 2;
    }

    const QRectF imgRectWorld = getImageViewRect();

    qreal tX = 0;
    qreal tY = 0;
    if (imgRectWorld.left() > lb && imgRectWorld.width() > width()) {
        tX = lb - imgRectWorld.left();
    }

    if (imgRectWorld.top() > ub && imgRectWorld.height() > height()) {
        tY = ub - imgRectWorld.top();
    }

    if (imgRectWorld.right() < width() - lb && imgRectWorld.width() > width()) {
        tX = width() - lb - imgRectWorld.right();
    }

    if (imgRectWorld.bottom() < height() - ub && imgRectWorld.height() > height()) {
        tY = height() - ub - imgRectWorld.bottom();
    }
    translateViewInWidgetCoords(tX, tY);

    // Update scene rect, this is needed for scrollbars to function
    if (DkSettingsManager::instance().param().display().showScrollBars) {
        QRectF sr = getImageViewRect();
        if (!sceneRect().isValid()) {
            // The first time we set scene rect it needs xy={0,0} or else
            // scrollbars aren't correctly initialized
            QScopedValueRollback rollback(mSettingSceneRect, true);
            setSceneRect(QRectF{0, 0, sr.width(), sr.height()});
        }
        QScopedValueRollback rollback(mSettingSceneRect, true);
        setSceneRect(sr);
    }

    emit imageUpdated();
}

void DkBaseViewPort::centerImage()
{
    const QRectF imgWorldRect = getImageViewRect();

    // This is not exactly centering the image.
    // In each coordinates:
    // - If the size is smaller than the viewport, translate so that the image is center.
    // - Otherwise (the size is larger), and somehow the viewport is not fully filled,
    //   translate to fill the viewport.
    qreal tX = 0;
    qreal tY = 0;
    if (imgWorldRect.width() < width()) {
        tX = (width() - imgWorldRect.width()) * 0.5f - imgWorldRect.x();
    } else if (imgWorldRect.left() > 0) {
        tX = -imgWorldRect.left();
    } else if (imgWorldRect.right() < width()) {
        tX = (width() - imgWorldRect.right());
    }

    if (imgWorldRect.height() < height()) {
        tY = (height() - imgWorldRect.height()) * 0.5f - imgWorldRect.y();
    } else if (imgWorldRect.top() > 0) {
        tY = -imgWorldRect.top();
    } else if (imgWorldRect.bottom() < height()) {
        tY = (height() - imgWorldRect.bottom());
    }

    translateViewInWidgetCoords(tX, tY);
}

void DkBaseViewPort::changeCursor()
{
    if (mWorldMatrix.m11() > 1 && !imageInside())
        setCursor(Qt::OpenHandCursor);
    else
        unsetCursor();
}

void DkBaseViewPort::scrollHorizontally(int val)
{
    if (mSettingSceneRect) { // setSceneRect() adjusts scrollbars, prevent recursion
        return;
    }
    moveViewInWidgetCoords(QPointF(-val, 0.0f));
}

void DkBaseViewPort::scrollVertically(int val)
{
    if (mSettingSceneRect) {
        return;
    }
    moveViewInWidgetCoords(QPointF(0.0f, -val));
}

qreal DkBaseViewPort::zoomLevel() const
{
    return mWorldMatrix.m11() * mImgMatrix.m11();
}

void DkBaseViewPort::zoomTo(double zoomLevel)
{
    mWorldMatrix.reset();
    zoom(zoomLevel / mImgMatrix.m11());
}

void DkBaseViewPort::zoomToFit()
{
    const QSizeF imgSize = getImageSize();
    const QSizeF winSize = size();
    const double zoomLevel = qMin(winSize.width() / imgSize.width(), winSize.height() / imgSize.height());

    if (zoomLevel > 1) {
        zoomTo(zoomLevel);
    } else if (zoomLevel < 1 || (zoomLevel == 1 && mSvg)) {
        resetView();
    }
}

DkBaseViewPort::ZoomLevelRange DkBaseViewPort::zoomLevelRange() const
{
    return {mMinZoom * mImgMatrix.m11(), sMaxZoomLevel};
}
}
