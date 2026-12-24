/*******************************************************************************************************
 DkThumbsWidgets.cpp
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

#include "DkThumbsWidgets.h"

#include "DkActionManager.h"
#include "DkDialog.h"
#include "DkImageLoader.h"
#include "DkMessageBox.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkShortcuts.h"
#include "DkStatusBar.h"
#include "DkThumbs.h"
#include "DkTimer.h"
#include "DkUtils.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDrag>
#include <QGraphicsSceneMouseEvent>
#include <QInputDialog>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPixmap>
#include <QPixmapCache>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStringBuilder>
#include <QStyleOptionGraphicsItem>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QWindow>

namespace nmc
{

// DkFilePreview --------------------------------------------------------------------
DkFilePreview::DkFilePreview(DkThumbLoader *loader, QWidget *parent, Qt::WindowFlags flags)
    : DkFadeWidget(parent, flags)
    , mThumbLoader{loader}
{
    orientation = Qt::Horizontal;
    windowPosition = pos_north;

    init();

    loadSettings();
    initOrientations();

    createContextMenu();

    connect(mThumbLoader,
            &DkThumbLoader::thumbnailLoaded,
            this,
            [this](ThumbnailId id, const QString &filePath, const QImage &img, const bool fromExif) {
                auto req = mThumbRequests.constFind(id);
                if (req == mThumbRequests.constEnd()) { // request from another widget
                    return;
                }
                Q_ASSERT(req.value() == filePath);
                mThumbRequests.remove(id);

                auto thumb = mThumbs.find(filePath);
                if (thumb == mThumbs.end()) { // may have been removed
                    return;
                }

                Thumb &th = *thumb;
                th.image = img;
                th.fromExif = fromExif;
                th.loading = false;
                update();
            });

    connect(mThumbLoader, &DkThumbLoader::thumbnailLoadFailed, this, [this](ThumbnailId id, const QString &filePath) {
        auto req = mThumbRequests.constFind(id);
        if (req == mThumbRequests.constEnd()) {
            return;
        }
        Q_ASSERT(req.value() == filePath);
        mThumbRequests.remove(id);

        auto thumb = mThumbs.find(filePath);
        if (thumb == mThumbs.end()) {
            return;
        }

        Thumb &th = *thumb;
        th.notExist = true;
        th.loading = false;
        update();
    });
}

void DkFilePreview::cancelLoading()
{
    for (auto thumb = mThumbs.begin(); thumb != mThumbs.end();) {
        if (!thumb->loading) {
            ++thumb;
            continue;
        }

        auto req = std::move(thumb->request);
        thumb = mThumbs.erase(thumb);
        mThumbLoader->cancelThumbnailRequest(req);
        mThumbRequests.remove(req.id);
    }
}

void DkFilePreview::resetThumbs()
{
    // drop our thumbnail cache
    cancelLoading();
    mThumbs.clear();
}

void DkFilePreview::init()
{
    setObjectName("DkFilePreview");
    setMouseTracking(true); // receive mouse event everytime

    xOffset = qRound(DkSettingsManager::param().effectiveThumbSize(this) * 0.1f);
    yOffset = qRound(DkSettingsManager::param().effectiveThumbSize(this) * 0.1f);

    currentDx = 0;
    currentFileIdx = -1;
    oldFileIdx = -1;
    mouseTrace = 0;
    scrollToCurrentImage = false;
    isPainted = false;

    winPercent = 0.1f;
    borderTrigger = (orientation == Qt::Horizontal) ? (float)width() * winPercent : (float)height() * winPercent;

    worldMatrix = QTransform();

    moveImageTimer = new QTimer(this);
    moveImageTimer->setInterval(5); // reduce cpu utilization
    connect(moveImageTimer, &QTimer::timeout, this, &DkFilePreview::moveImages);

    int borderTriggerI = qRound(borderTrigger);
    leftGradient = (orientation == Qt::Horizontal) ? QLinearGradient(QPoint(0, 0), QPoint(borderTriggerI, 0))
                                                   : QLinearGradient(QPoint(0, 0), QPoint(0, borderTriggerI));
    rightGradient = (orientation == Qt::Horizontal)
        ? QLinearGradient(QPoint(width() - borderTriggerI, 0), QPoint(width(), 0))
        : QLinearGradient(QPoint(0, height() - borderTriggerI), QPoint(0, height()));
    leftGradient.setColorAt(1, Qt::white);
    leftGradient.setColorAt(0, Qt::black);
    rightGradient.setColorAt(1, Qt::black);
    rightGradient.setColorAt(0, Qt::white);

    minHeight = DkSettingsManager::param().effectiveThumbSize(this) + yOffset;

    selected = -1;

    // icon for drag-to-scroll mode
    QPixmap wp = QPixmap(":/nomacs/img/thumbs-move.svg");
    wheelButton = new QLabel(this);
    wheelButton->setAttribute(Qt::WA_TransparentForMouseEvents);
    wheelButton->setPixmap(wp);
    wheelButton->hide();

    auto nomacs = dynamic_cast<DkNoMacs *>(DkUtils::getMainWindow());
    if (nomacs != nullptr) {
        connect(this, &DkFilePreview::showThumbsDockSignal, nomacs, &DkNoMacs::showThumbsDock);
    }
}

void DkFilePreview::initOrientations()
{
    if (windowPosition == pos_north || windowPosition == pos_south || windowPosition == pos_dock_hor)
        orientation = Qt::Horizontal;
    else if (windowPosition == pos_east || windowPosition == pos_west || windowPosition == pos_dock_ver)
        orientation = Qt::Vertical;

    if (windowPosition == pos_dock_ver || windowPosition == pos_dock_hor)
        minHeight = DkSettingsManager::param().resources().maxThumbSize / devicePixelRatio();
    else
        minHeight = DkSettingsManager::param().effectiveThumbSize(this);

    if (orientation == Qt::Horizontal) {
        setMinimumSize(20, 20);
        setMaximumSize(QWIDGETSIZE_MAX, minHeight);
        setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
        borderTrigger = (float)width() * winPercent;
        int borderTriggerI = qRound(borderTrigger);
        leftGradient = QLinearGradient(QPoint(0, 0), QPoint(borderTriggerI, 0));
        rightGradient = QLinearGradient(QPoint(width() - borderTriggerI, 0), QPoint(width(), 0));
    } else {
        setMinimumSize(20, 20);
        setMaximumSize(minHeight, QWIDGETSIZE_MAX);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        borderTrigger = (float)height() * winPercent;
        int borderTriggerI = qRound(borderTrigger);
        leftGradient = QLinearGradient(QPoint(0, 0), QPoint(0, borderTriggerI));
        rightGradient = QLinearGradient(QPoint(0, height() - borderTriggerI), QPoint(0, height()));
    }

    leftGradient.setColorAt(1, Qt::white);
    leftGradient.setColorAt(0, Qt::black);
    rightGradient.setColorAt(1, Qt::black);
    rightGradient.setColorAt(0, Qt::white);

    worldMatrix.reset();
    currentDx = 0;
    scrollToCurrentImage = true;
    update();
}

void DkFilePreview::loadSettings()
{
    DefaultSettings settings;
    settings.beginGroup(objectName());
    windowPosition = settings.value("windowPosition", windowPosition).toInt();
    settings.endGroup();
}

void DkFilePreview::saveSettings()
{
    DefaultSettings settings;
    settings.beginGroup(objectName());
    settings.setValue("windowPosition", windowPosition);
    settings.endGroup();
}

void DkFilePreview::createContextMenu()
{
    contextMenuActions.resize(cm_end - 1); // -1 because we just need to know of one dock widget

    contextMenuActions[cm_pos_west] = new QAction(tr("Show Left"), this);
    contextMenuActions[cm_pos_west]->setStatusTip(tr("Shows the Thumbnail Bar on the Left"));
    connect(contextMenuActions[cm_pos_west], &QAction::triggered, this, &DkFilePreview::newPosition);

    contextMenuActions[cm_pos_north] = new QAction(tr("Show Top"), this);
    contextMenuActions[cm_pos_north]->setStatusTip(tr("Shows the Thumbnail Bar at the Top"));
    connect(contextMenuActions[cm_pos_north], &QAction::triggered, this, &DkFilePreview::newPosition);

    contextMenuActions[cm_pos_east] = new QAction(tr("Show Right"), this);
    contextMenuActions[cm_pos_east]->setStatusTip(tr("Shows the Thumbnail Bar on the Right"));
    connect(contextMenuActions[cm_pos_east], &QAction::triggered, this, &DkFilePreview::newPosition);

    contextMenuActions[cm_pos_south] = new QAction(tr("Show Bottom"), this);
    contextMenuActions[cm_pos_south]->setStatusTip(tr("Shows the Thumbnail Bar at the Bottom"));
    connect(contextMenuActions[cm_pos_south], &QAction::triggered, this, &DkFilePreview::newPosition);

    contextMenuActions[cm_pos_dock_hor] = new QAction(tr("Undock"), this);
    contextMenuActions[cm_pos_dock_hor]->setStatusTip(tr("Undock the thumbnails"));
    connect(contextMenuActions[cm_pos_dock_hor], &QAction::triggered, this, &DkFilePreview::newPosition);

    contextMenu = new QMenu(tr("File Preview Menu"), this);
    contextMenu->addActions(contextMenuActions.toList());
}

void DkFilePreview::paintEvent(QPaintEvent *)
{
    // render nothing if there are no thumbs
    if (mFiles.empty())
        return;

    if (minHeight != DkSettingsManager::param().effectiveThumbSize(this) + yOffset && windowPosition != pos_dock_hor
        && windowPosition != pos_dock_ver) {
        xOffset = qCeil(DkSettingsManager::param().effectiveThumbSize(this) * 0.1f);
        yOffset = qCeil(DkSettingsManager::param().effectiveThumbSize(this) * 0.1f);

        minHeight = DkSettingsManager::param().effectiveThumbSize(this) + yOffset;

        if (orientation == Qt::Horizontal)
            setMaximumSize(QWIDGETSIZE_MAX, minHeight);
        else
            setMaximumSize(minHeight, QWIDGETSIZE_MAX);
    }

    QPainter painter(this);
    painter.setBackground(DkSettingsManager::param().display().hudBgColor);

    painter.setPen(Qt::NoPen);
    painter.setBrush(DkSettingsManager::param().display().hudBgColor);

    if (windowPosition != pos_dock_hor && windowPosition != pos_dock_ver) {
        QRect r = QRect(QPoint(), this->size());
        painter.drawRect(r);
    }

    painter.setWorldTransform(worldMatrix);
    painter.setWorldMatrixEnabled(true);

    drawThumbs(&painter);

    if (currentFileIdx != oldFileIdx && currentFileIdx >= 0) {
        oldFileIdx = currentFileIdx;
        scrollToCurrentImage = true;
        moveImageTimer->start();
    }
    isPainted = true;
}

void DkFilePreview::drawThumbs(QPainter *painter)
{
    // Recalculate geometry and hit boxes for mouse events.
    // TODO: extract this to updateLayout() or redesign as it is invariant to repaint events
    bufferDim = (orientation == Qt::Horizontal) ? QRectF(QPointF(0, yOffset / 2), QSize(xOffset, 0))
                                                : QRectF(QPointF(yOffset / 2, 0), QSize(0, xOffset));
    thumbRects.clear();

    const QPoint mousePos = worldMatrix.inverted().map(mapFromGlobal(QCursor::pos())); // for hover effect
    const int thumbSize = DkSettingsManager::param().effectiveThumbSize(this); // size when we don't have img yet

    const auto &files = mFiles;
    const int numFiles = static_cast<int>(files.size());
    for (int idx = 0; idx < numFiles; idx++) {
        const QString &filePath = files[idx].path();

        const auto thumbsIter = mThumbs.constFind(filePath);
        std::optional<Thumb> thumb = std::nullopt;
        if (thumbsIter != mThumbs.constEnd()) {
            thumb = *thumbsIter;
        }

        // If the thumbnail failed to load, don't draw anything
        if (thumb && thumb->notExist) {
            thumbRects.push_back(QRectF());
            continue;
        }

        QImage img;
        if (thumb) {
            img = thumb->image;
        }

        const QPointF anchor = orientation == Qt::Horizontal ? bufferDim.topRight() : bufferDim.bottomLeft();
        QRectF r = !img.isNull() ? QRectF(anchor, img.size() / devicePixelRatio())
                                 : QRectF(anchor, QSize{thumbSize, thumbSize});
        if (orientation == Qt::Horizontal && height() - yOffset < r.height() * 2)
            r.setSize(QSizeF(qFloor(r.width() * (float)(height() - yOffset) / r.height()), height() - yOffset));
        else if (orientation == Qt::Vertical && width() - yOffset < r.width() * 2)
            r.setSize(QSizeF(width() - yOffset, qFloor(r.height() * (float)(width() - yOffset) / r.width())));

        // check if the size is still valid
        if (r.width() < 1 || r.height() < 1)
            continue; // this brings us in serious problems with the selection

        // center vertically
        if (orientation == Qt::Horizontal)
            r.moveCenter(QPoint(qFloor(r.center().x()), height() / 2));
        else
            r.moveCenter(QPoint(width() / 2, qFloor(r.center().y())));

        thumbRects.push_back(r);

        // update the buffer dim
        if (orientation == Qt::Horizontal)
            bufferDim.setRight(qFloor(bufferDim.right() + r.width()) + qCeil(xOffset / 2.0f));
        else
            bufferDim.setBottom(qFloor(bufferDim.bottom() + r.height()) + qCeil(xOffset / 2.0f));

        QRectF imgWorldRect = worldMatrix.mapRect(r);

        // update file rect for move to current file timer
        if (scrollToCurrentImage && idx == currentFileIdx)
            newFileRect = imgWorldRect;

        // is the current image within the canvas?
        const bool oobStart = (orientation == Qt::Horizontal && imgWorldRect.right() < 0)
            || (orientation == Qt::Vertical && imgWorldRect.bottom() < 0);
        const bool oobEnd = (orientation == Qt::Horizontal && imgWorldRect.left() > width())
            || (orientation == Qt::Vertical && imgWorldRect.top() > height());

        // cancel and skip hidden thumbs
        if (oobStart || oobEnd) {
            if (thumb && thumb->loading) {
                auto req = thumb->request;
                mThumbs.remove(req.filePath);
                mThumbRequests.remove(req.id);
                mThumbLoader->cancelThumbnailRequest(req);
            }

            // abort processing further items?
            if (oobEnd && !scrollToCurrentImage) {
                break;
            }
            continue;
        }

        // we have a visible thumb, fetch it
        if (!thumb) {
            int size = DkSettingsManager::param().resources().maxThumbSize;
            ScaleConstraint constraint = orientation == Qt::Horizontal ? ScaleConstraint::height
                                                                       : ScaleConstraint::width;
            LoadThumbnailOption option = LoadThumbnailOption::none;
            if (DkSettingsManager::param().display().highQualityThumbs) {
                size = r.height() * this->devicePixelRatio();
                option = LoadThumbnailOption::force_size;
            }

            Thumb newThumb;
            newThumb.request = LoadThumbnailRequest{filePath, option, size, constraint};
            newThumb.loading = true;

            Q_ASSERT(!mThumbs.contains(filePath));
            mThumbs.insert(filePath, newThumb);

            Q_ASSERT(!mThumbRequests.contains(newThumb.request.id));
            mThumbRequests.insert(newThumb.request.id, filePath);
            mThumbLoader->requestThumbnail(newThumb.request);
        }

        bool isLeftGradient = (orientation == Qt::Horizontal && worldMatrix.dx() < 0
                               && imgWorldRect.left() < leftGradient.finalStop().x())
            || (orientation == Qt::Vertical && worldMatrix.dy() < 0
                && imgWorldRect.top() < leftGradient.finalStop().y());
        bool isRightGradient = (orientation == Qt::Horizontal && imgWorldRect.right() > rightGradient.start().x())
            || (orientation == Qt::Vertical && imgWorldRect.bottom() > rightGradient.start().y());

        // show that there are more images...
        if (isLeftGradient && !img.isNull())
            img = applyFadeOut(leftGradient, imgWorldRect, img);
        if (isRightGradient && !img.isNull())
            img = applyFadeOut(rightGradient, imgWorldRect, img);

        bool unscaled = std::abs(r.height() * devicePixelRatio() - img.height()) < 1.0;
        painter->setRenderHint(QPainter::SmoothPixmapTransform, !unscaled);
        if (unscaled) {
            qreal adj = img.height() / devicePixelRatio() - r.height();
            adj /= 2.0;
            r = r.adjusted(-adj, -adj, adj, adj);
        }

        if (!img.isNull())
            painter->drawImage(r, img);
        else
            drawNoImgEffect(painter, r);

        if (idx == currentFileIdx)
            drawCurrentImgEffect(painter, r);
        else if (idx == selected && r.contains(mousePos))
            drawSelectedEffect(painter, r);
    }
}

void DkFilePreview::drawNoImgEffect(QPainter *painter, const QRectF &r)
{
    QBrush oldBrush = painter->brush();
    QPen oldPen = painter->pen();

    QPen noImgPen(DkSettingsManager::param().display().bgColor);
    painter->setPen(noImgPen);
    painter->setBrush(QColor(0, 0, 0, 0));
    painter->drawRect(r);
    painter->setPen(oldPen);
    painter->setBrush(oldBrush);
}

void DkFilePreview::drawSelectedEffect(QPainter *painter, const QRectF &r)
{
    QBrush oldBrush = painter->brush();
    qreal oldOp = painter->opacity();

    // drawing
    painter->setOpacity(0.4);
    painter->setBrush(DkSettingsManager::param().display().highlightColor);
    painter->drawRect(r);

    // reset painter
    painter->setOpacity(oldOp);
    painter->setBrush(oldBrush);
}

void DkFilePreview::drawCurrentImgEffect(QPainter *painter, const QRectF &r)
{
    QPen oldPen = painter->pen();
    QBrush oldBrush = painter->brush();
    auto oldOp = (float)painter->opacity();

    // draw
    QRectF cr = r;
    cr.setSize(QSize((int)cr.width() + 1, (int)cr.height() + 1));
    cr.moveCenter(cr.center() + QPointF(-1, -1));

    QPen cPen(DkSettingsManager::param().display().highlightColor, 1);
    painter->setBrush(QColor(0, 0, 0, 0));
    painter->setOpacity(1.0);
    painter->setPen(cPen);
    painter->drawRect(cr);

    painter->setOpacity(0.5);
    cr.setSize(QSize((int)cr.width() + 2, (int)cr.height() + 2));
    cr.moveCenter(cr.center() + QPointF(-1, -1));
    painter->drawRect(cr);

    painter->setBrush(oldBrush);
    painter->setOpacity(oldOp);
    painter->setPen(oldPen);
}

QImage DkFilePreview::applyFadeOut(const QLinearGradient &gradient, const QRectF &imgRect, const QImage &img)
{
    if (img.format() == QImage::Format_Indexed8)
        return img;

    // compute current scaling
    QPointF scale(img.width() / imgRect.width(), img.height() / imgRect.height());
    QTransform wm;
    wm.scale(scale.x(), scale.y());

    if (orientation == Qt::Horizontal)
        wm.translate(-imgRect.left(), 0);
    else
        wm.translate(0, -imgRect.top());

    QLinearGradient imgGradient = gradient;

    if (orientation == Qt::Horizontal) {
        imgGradient.setStart(wm.map(gradient.start()).x(), 0);
        imgGradient.setFinalStop(wm.map(gradient.finalStop()).x(), 0);
    } else {
        imgGradient.setStart(0, wm.map(gradient.start()).y());
        imgGradient.setFinalStop(0, wm.map(gradient.finalStop()).y());
    }

    QImage mask = QImage(img.size(), QImage::Format_Grayscale8);
    QPainter painter(&mask);
    painter.fillRect(mask.rect(), Qt::black);
    painter.fillRect(mask.rect(), imgGradient);
    painter.end();

    QImage newImage = img;
    newImage.setAlphaChannel(mask);
    return newImage;
}

void DkFilePreview::resizeEvent(QResizeEvent *event)
{
    QWidget *pw = qobject_cast<QWidget *>(parent());

    if (event->size() == event->oldSize()
        && ((orientation == Qt::Horizontal && pw && this->width() == pw->width())
            || (orientation == Qt::Vertical && pw && this->height() == pw->height()))) {
        return;
    }

    if (currentFileIdx >= 0 && isActive()) {
        scrollToCurrentImage = true;
        moveImageTimer->start();
    }

    // refetch thumbs if sizes changed
    if (DkSettingsManager::param().display().highQualityThumbs
        && ((orientation == Qt::Horizontal && event->size().height() != event->oldSize().height())
            || (orientation == Qt::Vertical && event->size().width() != event->oldSize().width()))) {
        resetThumbs();
    }

    // now update...
    borderTrigger = (orientation == Qt::Horizontal) ? (float)width() * winPercent : (float)height() * winPercent;
    int borderTriggerI = qRound(borderTrigger);
    leftGradient.setFinalStop((orientation == Qt::Horizontal) ? QPoint(borderTriggerI, 0) : QPoint(0, borderTriggerI));
    rightGradient.setStart((orientation == Qt::Horizontal) ? QPoint(width() - borderTriggerI, 0)
                                                           : QPoint(0, height() - borderTriggerI));
    rightGradient.setFinalStop((orientation == Qt::Horizontal) ? QPoint(width(), 0) : QPoint(0, height()));

    // update();
    QWidget::resizeEvent(event);
}

void DkFilePreview::mouseMoveEvent(QMouseEvent *event)
{
    if (lastMousePos.isNull()) {
        lastMousePos = event->pos();
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (mouseTrace < 21) {
        mouseTrace += qRound(fabs(QPointF(lastMousePos - event->pos()).manhattanLength()));
        return;
    }

    float eventPos = orientation == Qt::Horizontal ? (float)event->pos().x() : (float)event->pos().y();
    float lastMousePosC = orientation == Qt::Horizontal ? (float)lastMousePos.x() : (float)lastMousePos.y();
    int limit = orientation == Qt::Horizontal ? width() : height();

    if (event->buttons() == Qt::MiddleButton) {
        float enterPosC = orientation == Qt::Horizontal ? (float)enterPos.x() : (float)enterPos.y();
        float dx = std::fabs((float)(enterPosC - eventPos)) * 0.015f;
        dx = std::exp(dx);

        if (enterPosC - eventPos < 0)
            dx = -dx;

        currentDx = dx; // update dx
        return;
    }

    int mouseDir = qRound(eventPos - lastMousePosC);

    if (event->buttons() == Qt::LeftButton) {
        currentDx = (float)mouseDir;
        lastMousePos = event->pos();
        selected = -1;
        setCursor(Qt::ClosedHandCursor);
        scrollToCurrentImage = false;
        moveImages();
        return;
    }

    if (cursor().shape() != Qt::ArrowCursor)
        setCursor(Qt::ArrowCursor);

    int ndx = limit - qRound(eventPos);
    int pdx = qRound(eventPos);

    bool left = pdx < ndx;
    float dx = (left) ? (float)pdx : (float)ndx;

    if (dx < borderTrigger && ((mouseDir < 0 && left) || (mouseDir > 0 && !left))) {
        dx = std::exp((borderTrigger - dx) / borderTrigger * 3);
        currentDx = (left) ? dx : -dx;

        scrollToCurrentImage = false;
        moveImageTimer->start();
    } else if (dx > borderTrigger && !scrollToCurrentImage)
        moveImageTimer->stop();

    // select the current thumbnail
    if (dx > borderTrigger * 0.5) {
        int oldSelection = selected;
        selected = -1;

        // find out where the mouse is
        for (int idx = 0; idx < thumbRects.size(); idx++) {
            if (worldMatrix.mapRect(thumbRects.at(idx)).contains(event->pos())) {
                selected = idx;

                // update tooltip
                if (selected >= 0 && static_cast<unsigned int>(selected) < mFiles.size()) {
                    const DkFileInfo &fileInfo = mFiles[selected];
                    auto thumb = mThumbs.constFind(fileInfo.path());

                    QString str = QObject::tr("Name: ") % fileInfo.fileName() % "\n" % QObject::tr("Size: ")
                        % DkUtils::readableByte((float)fileInfo.size()) % "\n" % QObject::tr("Created: ")
                        % fileInfo.birthTime().toString();
                    if (thumb != mThumbs.constEnd() && !thumb->notExist) {
                        const QImage &img = thumb->image;
                        str = str % "\n" % QObject::tr("Thumb: ") % QString::number(img.size().width()) % "x"
                            % QString::number(img.size().height()) % " "
                            % (thumb->fromExif ? QObject::tr("Embedded ") : "");
                    }
                    setToolTip(str);
                    setStatusTip(fileInfo.fileName());
                }
                break;
            }
        }

        if (selected != -1 || selected != oldSelection)
            update();
    } else
        selected = -1;

    if (selected == -1)
        setToolTip(tr("CTRL+Zoom resizes the thumbnails"));

    lastMousePos = event->pos();
}

void DkFilePreview::mousePressEvent(QMouseEvent *event)
{
    if (event->buttons() == Qt::LeftButton) {
        // TODO: change image on mouse down, not mouse up
        mouseTrace = 0;
    } else if (event->buttons() == Qt::MiddleButton) {
        // start drag-to-scroll mode and show indicator icon
        enterPos = event->pos();
        scrollToCurrentImage = false;
        moveImageTimer->start();
        wheelButton->move(event->pos().x() - 16, event->pos().y() - 16);
        wheelButton->show();
    }
}

void DkFilePreview::mouseReleaseEvent(QMouseEvent *event)
{
    currentDx = 0;
    moveImageTimer->stop();
    wheelButton->hide();

    if (mouseTrace < 20) {
        // find out where the mouse did click
        for (int idx = 0; idx < thumbRects.size(); idx++) {
            if (worldMatrix.mapRect(thumbRects.at(idx)).contains(event->pos())) {
                emit changeFileSignal(idx - currentFileIdx);
                return;
            }
        }
    } else
        unsetCursor();
}

void DkFilePreview::wheelEvent(QWheelEvent *event)
{
    auto delta = event->angleDelta().y();
    if (event->modifiers() == Qt::CTRL && windowPosition != pos_dock_hor && windowPosition != pos_dock_ver) {
        int newSize = DkSettingsManager::param().display().thumbSize;
        newSize += qRound(delta * 0.05f);

        // divide by dpr since larger would blur the thumbnail
        const int maxSize = DkSettingsManager::param().resources().maxThumbSize / devicePixelRatio();

        newSize = qBound(8, newSize, maxSize);

        // make sure it is even
        if (qRound(newSize * 0.5f) != newSize * 0.5f)
            newSize++;

        if (newSize != DkSettingsManager::param().display().thumbSize) {
            DkSettingsManager::param().display().thumbSize = newSize;
            update();
        }
    } else if (delta != 0) {
        int fc = (delta > 0) ? -1 : 1;

        if (!DkSettingsManager::param().resources().waitForLastImg) {
            currentFileIdx += fc;
            scrollToCurrentImage = true;
        }
        emit changeFileSignal(fc);
    }

    // accept the event here - so it won't be propagated to the viewport
    event->accept();
}

void DkFilePreview::leaveEvent(QEvent *)
{
    selected = -1;
    if (!scrollToCurrentImage) {
        moveImageTimer->stop();
    }
    update();
}

void DkFilePreview::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
    contextMenu->exec(event->globalPos());
}

void DkFilePreview::newPosition()
{
    const auto *sender = static_cast<QAction *>(QObject::sender());
    if (!sender)
        return;

    int pos = 0;
    Qt::Orientation orient = Qt::Horizontal;

    if (sender == contextMenuActions[cm_pos_west]) {
        pos = pos_west;
        orient = Qt::Vertical;
    } else if (sender == contextMenuActions[cm_pos_east]) {
        pos = pos_east;
        orient = Qt::Vertical;
    } else if (sender == contextMenuActions[cm_pos_north]) {
        pos = pos_north;
        orient = Qt::Horizontal;
    } else if (sender == contextMenuActions[cm_pos_south]) {
        pos = pos_south;
        orient = Qt::Horizontal;
    } else if (sender == contextMenuActions[cm_pos_dock_hor]) {
        pos = pos_dock_hor;
        orient = Qt::Horizontal;
    }

    // don't apply twice
    if (windowPosition == pos || (pos == pos_dock_hor && windowPosition == pos_dock_ver))
        return;

    windowPosition = pos;
    orientation = orient;
    initOrientations();
    emit positionChangeSignal(windowPosition);

    hide();
    show();

    // emit showThumbsDockSignal(true);
}

void DkFilePreview::moveImages()
{
    if (!isActive()) {
        moveImageTimer->stop();
        return;
    }

    int limit = orientation == Qt::Horizontal ? width() : height();
    float center = orientation == Qt::Horizontal ? (float)newFileRect.center().x() : (float)newFileRect.center().y();

    if (scrollToCurrentImage) {
        float cDist = limit / 2.0f - center;

        if (mFiles.size() < 2000) {
            if (fabs(cDist) < limit) {
                currentDx = sqrt(fabs(cDist)) / 1.3f;
                if (cDist < 0)
                    currentDx *= -1.0f;
            } else
                currentDx = cDist / 4.0f;
        }
        // this is not too beautiful - but fast
        else
            currentDx = cDist / 2.0f;

        if (fabs(currentDx) < 2)
            currentDx = (currentDx < 0) ? -2.0f : 2.0f;

        // end position
        if (fabs(cDist) <= 2) {
            currentDx = limit / 2.0f - center;
            moveImageTimer->stop();
            scrollToCurrentImage = false;
        } else
            isPainted = false;
    }

    float translation = orientation == Qt::Horizontal ? (float)worldMatrix.dx() : (float)worldMatrix.dy();
    float bufferPos = orientation == Qt::Horizontal ? (float)bufferDim.right() : (float)bufferDim.bottom();

    // do not scroll out of the thumbs
    if ((translation >= limit * 0.5 && currentDx > 0)
        || (translation <= -(bufferPos - limit * 0.5 + xOffset) && currentDx < 0))
        return;

    // set the last step to match the center of the screen...	(nicer if user scrolls very fast)
    if (translation < limit * 0.5 && currentDx > 0 && translation + currentDx > limit * 0.5 && currentDx > 0)
        currentDx = limit * 0.5f - translation;
    else if (translation > -(bufferPos - limit * 0.5 + xOffset)
             && translation + currentDx <= -(bufferPos - limit * 0.5 + xOffset) && currentDx < 0)
        currentDx = -(bufferPos - limit * 0.5f + xOffset + (float)worldMatrix.dx());

    if (orientation == Qt::Horizontal)
        worldMatrix.translate(currentDx, 0);
    else
        worldMatrix.translate(0, currentDx);

    update();
}

void DkFilePreview::setFileIndex(int fileIdx)
{
    currentFileIdx = fileIdx;
    if (currentFileIdx >= 0) {
        scrollToCurrentImage = true;
    }
    update();
}

void DkFilePreview::updateThumbs(QVector<QSharedPointer<DkImageContainerT>> images)
{
    resetThumbs();

    mFiles.resize(images.size());
    for (int idx = 0; idx < images.size(); idx++) {
        const auto &imgC = images[idx];
        mFiles[idx] = imgC->originalFileInfo();
        if (imgC->isSelected()) {
            currentFileIdx = idx;
        }
    }

    // do not update here; we'll wait for file index to avoid repaints
    // update();
}

void DkFilePreview::setVisible(bool visible, bool saveSettings)
{
    DkFadeWidget::setVisible(visible, saveSettings);
    if (mSetWidgetVisible) {
        if (!visible) {
            // note: must wait until actual hide or else we only restart jobs
            cancelLoading();
        }
        return; // prevent recursion via fade()
    }
    emit showThumbsDockSignal(visible);
}

// DkThumbLabel --------------------------------------------------------------------
DkThumbLabel::DkThumbLabel(DkThumbLoader *thumbLoader,
                           const DkFileInfo &fileInfo,
                           bool fillSquare,
                           QGraphicsItem *parent)
    : QGraphicsObject(parent)
    , mText(this)
    , mThumbLoader{thumbLoader}
    , mFillSquare{fillSquare}

{
    QColor col = DkSettingsManager::param().display().highlightColor;
    col.setAlpha(90);
    mSelectBrush = col;
    mSelectPen.setColor(DkSettingsManager::param().display().highlightColor);

    QFont font;
    font.setBold(false);
    font.setPointSize(9); // two sizes smaller than default font see:stylesheet.css
    mText.setFont(font);
    mText.setDefaultTextColor(QColor(255, 255, 255));
    mText.hide();

    setFlag(ItemIsSelectable, true);

    setAcceptHoverEvents(true);
    connect(mThumbLoader, &DkThumbLoader::thumbnailLoaded, this, &DkThumbLabel::onThumbnailLoaded);
    connect(mThumbLoader, &DkThumbLoader::thumbnailLoadFailed, this, &DkThumbLabel::onThumbnailLoadFailed);

    setFileInfo(fileInfo);
}

void DkThumbLabel::onThumbnailLoaded(ThumbnailId id, const QString &filePath, const QImage &thumb, bool fromExif)
{
    if (id != mThumbRequest.id) {
        return;
    }
    Q_ASSERT(mFilePath == filePath);

    mFetchingThumb = false;
    mThumbRequest = {};

    // If we are not visible to the view (prefetching or straggler), do not generate
    // a pixmap as it may kick a visible item out of the cache, forcing a refetch
    QGraphicsView *view = scene()->views().value(0);
    if (!view) {
        return;
    }

    QRectF viewRect = view->mapToScene(view->viewport()->rect()).boundingRect();
    if (!sceneBoundingRect().intersects(viewRect)) {
        return;
    }

    // update label
    mText.setPos(0.0, DkSettingsManager::param().display().thumbPreviewSize / mDevicePixelRatio);

    prepareGeometryChange();
    generatePixmap(thumb);
    updateTooltip(thumb, fromExif);
    update();
}

void DkThumbLabel::onThumbnailLoadFailed(ThumbnailId id, const QString &filePath)
{
    if (id != mThumbRequest.id) {
        return;
    }
    Q_ASSERT(mFilePath == filePath);

    mThumbNotExist = true;
    mFetchingThumb = false;
    mThumbRequest = {};
    update();
}

DkThumbLabel::~DkThumbLabel() = default;

void DkThumbLabel::updateTooltip(const QImage &thumb, bool fromExif)
{
    // clang-format off
    const QString str = mTooltip % "\n" %
            QObject::tr("Thumb: ") %
            QString::number(thumb.size().width()) % "x" % QString::number(thumb.size().height()) % " " %
            (fromExif ? QObject::tr("Embedded ") : "");
    // clang-format on

    setToolTip(str);
}

void DkThumbLabel::cancelLoading()
{
    if (!mFetchingThumb) {
        return;
    }
    mThumbLoader->cancelThumbnailRequest(mThumbRequest);
    mFetchingThumb = false;
    mThumbRequest = {};
}

QRectF DkThumbLabel::boundingRect() const
{
    qreal sz = DkSettingsManager::param().display().thumbPreviewSize / mDevicePixelRatio;
    return QRectF(QPointF{}, QSizeF{sz, sz});
}

QPainterPath DkThumbLabel::shape() const
{
    QPainterPath path;

    path.addRect(boundingRect());
    return path;
}

void DkThumbLabel::generatePixmap(const QImage &thumb)
{
    QRectF br = boundingRect();
    QSizeF imgSize = thumb.size();

    QRectF srcRect;
    QRectF targetRect;

    if (mFillSquare) {
        srcRect = QRectF(QPoint(), br.size().scaled(imgSize, Qt::KeepAspectRatio));
        targetRect = br;
        srcRect.moveCenter(thumb.rect().center());
    } else {
        srcRect = thumb.rect();
        targetRect = QRectF(QPoint(), imgSize.scaled(br.size(), Qt::KeepAspectRatio));
        targetRect.moveCenter(br.center());
    }

    bool unscaled = std::abs(targetRect.height() * mDevicePixelRatio - srcRect.height()) < 1.0;
    if (unscaled) {
        // we have a device-scaled thumbnail, but rounding will result in interpolation
        // adjust to get closer to ideal scale factor and reduce this
        qreal scaleFactor = srcRect.height() / targetRect.height();
        qreal scaleDiff = mDevicePixelRatio - scaleFactor;
        qreal dx = srcRect.width() * scaleDiff / 2.0;
        qreal dy = srcRect.height() * scaleDiff / 2.0;
        srcRect = srcRect.adjusted(-dx, -dy, dx, dy);
    }

    const QSize pixmapSize = (br.size() * mDevicePixelRatio).toSize();
    QPixmap pm(pixmapSize);
    pm.setDevicePixelRatio(mDevicePixelRatio);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);
    if (!unscaled) {
        painter.setRenderHints(QPainter::SmoothPixmapTransform);
    }
    painter.drawImage(targetRect, thumb, srcRect);

    if (mPixmapKey) {
        QPixmapCache::remove(mPixmapKey.value());
    }
    mPixmapKey = QPixmapCache::insert(pm);
}

void DkThumbLabel::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
    emit loadFileSignal(QString(mFilePath), event->modifiers() == Qt::ControlModifier);
    // FIXME: `this` could already be destroyed after this line due to the slot connected to
    // loadFileSignal updates the directory.
}

void DkThumbLabel::hoverEnterEvent(QGraphicsSceneHoverEvent *)
{
    mIsHovered = true;
    emit showFileSignal(mFilePath);
    update();
}

void DkThumbLabel::hoverLeaveEvent(QGraphicsSceneHoverEvent *)
{
    mIsHovered = false;
    emit showFileSignal();
    update();
}

std::optional<QPixmap> DkThumbLabel::pixmap() const
{
    if (!mPixmapKey) {
        return std::nullopt;
    }
    QPixmap pm;
    bool found = QPixmapCache::find(mPixmapKey.value(), &pm);
    if (!found) {
        return std::nullopt;
    }
    return pm;
}

void DkThumbLabel::fetchThumb(float devicePixelRatio)
{
    std::optional<QPixmap> pm = pixmap();
    mDevicePixelRatio = devicePixelRatio;
    mThumbOption = DkSettingsManager::param().display().highQualityThumbs ? LoadThumbnailOption::force_size
                                                                          : LoadThumbnailOption::none;
    const QSize pixmapSize = (boundingRect().size() * mDevicePixelRatio).toSize();

    if (!mFetchingThumb && (!pm || pm->size() != pixmapSize) && !mThumbNotExist) {
        // setting fetching flag first, because requestThumbnail might return thumbnail immediately
        // This avoids stucking infinitely in fetching thumb state
        const int maxThumbSize = DkSettingsManager::param().resources().maxThumbSize;
        mFetchingThumb = true;
        int maxSize = mThumbOption == LoadThumbnailOption::force_size ? pixmapSize.height() : maxThumbSize;
        auto constraint = DkSettingsManager::param().display().displaySquaredThumbs ? ScaleConstraint::shortest_side
                                                                                    : ScaleConstraint::longest_side;
        mThumbRequest = LoadThumbnailRequest{mFilePath, mThumbOption, maxSize, constraint};
        mThumbLoader->requestThumbnail(mThumbRequest);
    }
}

void DkThumbLabel::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
    fetchThumb(painter->device()->devicePixelRatio());
    std::optional<QPixmap> pm = pixmap();

    if (mThumbNotExist) {
        painter->setPen(sNoImagePen);
        painter->setBrush(sNoImageBrush);
        painter->drawRect(boundingRect());
    } else if (!pm) {
        QColor c = DkSettingsManager::param().display().highlightColor;
        c.setAlpha(30);
        painter->setPen(sNoImagePen);
        painter->setBrush(c);

        QRectF r = boundingRect();
        painter->drawRect(r);
    } else {
        painter->drawPixmap(boundingRect(), pm.value(), pm->rect());
    }

    // draw text
    if (boundingRect().width() > 50 && DkSettingsManager::param().display().showThumbLabel) {
        // this is the Qt idea of how to fix the dashed border:
        // http://www.qtcentre.org/threads/23087-How-to-hide-the-dashed-frame-outside-the-QGraphicsItem
        // I don't think it's beautiful...
        QStyleOptionGraphicsItem noSelOption;
        if (option) {
            noSelOption = *option;
            noSelOption.state &= ~QStyle::State_Selected;
        }
        painter->save();

        painter->translate(0, boundingRect().height() - mText.boundingRect().height());

        QRectF r = mText.boundingRect();
        r.setWidth(boundingRect().width());
        painter->setPen(Qt::NoPen);
        painter->setBrush(DkSettingsManager::param().display().hudBgColor);
        painter->drawRect(r);
        mText.paint(painter, &noSelOption, widget);
        painter->restore();
    }

    // render hovered
    if (mIsHovered) {
        painter->setBrush(QColor(255, 255, 255, 60));
        painter->setPen(sNoImagePen);
        // painter->setPen(Qt::NoPen);
        painter->drawRect(boundingRect());
    }

    // render selected
    if (isSelected()) {
        painter->setBrush(mSelectBrush);
        painter->setPen(mSelectPen);
        painter->drawRect(boundingRect());
    }
}

QString DkThumbLabel::filePath() const
{
    return mFilePath;
}

QImage DkThumbLabel::image() const
{
    const std::optional<QPixmap> pm = pixmap();
    if (!pm) {
        return {};
    }
    return pm->toImage();
}

void DkThumbLabel::setFillSquare(bool value)
{
    mFillSquare = value;
    // Instead of requesting thumbnail right away,
    // we reset the pixmap and let it be refetched
    // again when needed.
    if (mPixmapKey) {
        QPixmapCache::remove(mPixmapKey.value());
    }
    mPixmapKey = std::nullopt;
}

void DkThumbLabel::setFileInfo(const DkFileInfo &fileInfo)
{
    mFilePath = fileInfo.path();
    mText.setPlainText(fileInfo.fileName());
    mThumbNotExist = false;

    // TODO: we can keep pixmap if file did not change (store fileInfo as member)
    if (mPixmapKey)
        QPixmapCache::remove(mPixmapKey.value());
    mPixmapKey = std::nullopt;

    // clang-format off
    mTooltip =
        QObject::tr("Name: ") % fileInfo.fileName() % "\n" %
        QObject::tr("Size: ") % DkUtils::readableByte((float)fileInfo.size()) % "\n" %
        QObject::tr("Created: ") % fileInfo.birthTime().toString();
    // clang-format on
    setToolTip(mTooltip);
}

// DkThumbWidget --------------------------------------------------------------------
DkThumbScene::DkThumbScene(DkThumbLoader *thumbLoader, QWidget *parent /* = 0 */)
    : QGraphicsScene(parent)
    , mThumbLoader{thumbLoader}
{
    setObjectName("DkThumbWidget");

    DkShortcutEventFilter::reserveKeys(parent,
                                       {
                                           Qt::Key_Up,
                                           Qt::Key_Down,
                                           Qt::Key_Left,
                                           Qt::Key_Right,
                                           Qt::SHIFT | Qt::Key_Up,
                                           Qt::SHIFT | Qt::Key_Down,
                                           Qt::SHIFT | Qt::Key_Left,
                                           Qt::SHIFT | Qt::Key_Right,
                                           Qt::CTRL | Qt::Key_Up,
                                           Qt::CTRL | Qt::Key_Down,
                                           Qt::CTRL | Qt::Key_Left,
                                           Qt::CTRL | Qt::Key_Right,
                                           Qt::CTRL | Qt::SHIFT | Qt::Key_Up,
                                           Qt::CTRL | Qt::SHIFT | Qt::Key_Down,
                                           Qt::CTRL | Qt::SHIFT | Qt::Key_Left,
                                           Qt::CTRL | Qt::SHIFT | Qt::Key_Right,
                                       });
}

void DkThumbScene::updateLayout()
{
    if (mThumbs.empty()) {
        // a null rect would make the scene as large as the hidden thumbs
        setSceneRect(0, 0, 1, 1);
        return;
    }

    QGraphicsView *view = getView();
    if (!view) {
        return;
    }

    // leave room for the scroll bar so the layout is the same with and without it,
    // on both sides since the view centers the scene
    const int margin = view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, view);
    const int width = view->maximumViewportSize().width() - 2 * margin;

    int psz = qRound(DkSettingsManager::param().display().thumbPreviewSize / view->devicePixelRatio());
    mXOffset = 2; // qCeil(psz*0.1f);
    mNumCols = qMax(qFloor(((float)width - mXOffset) / (psz + mXOffset)), 1);
    mNumCols = qMin(mThumbs.size(), mNumCols);
    mNumRows = qCeil((float)mThumbs.size() / mNumCols);

    int tso = psz + mXOffset;
    setSceneRect(0, 0, mNumCols * tso + mXOffset, mNumRows * tso + mXOffset);

    int cYOffset = mXOffset;

    for (int rIdx = 0; rIdx < mNumRows; rIdx++) {
        int cXOffset = mXOffset;

        for (int cIdx = 0; cIdx < mNumCols; cIdx++) {
            int tIdx = rIdx * mNumCols + cIdx;

            if (tIdx < 0 || tIdx >= mThumbLabels.size())
                break;

            DkThumbLabel *cLabel = mThumbLabels.at(tIdx);
            cLabel->setPos(cXOffset, cYOffset);
            cLabel->setGridPos(tIdx, rIdx, cIdx);
            cXOffset += psz + mXOffset;
        }

        // update ypos
        cYOffset += psz + mXOffset; // 20 for label
    }

    DkThumbLabel *lastSelected = nullptr;
    for (DkThumbLabel *thumb : std::as_const(mThumbLabels)) {
        thumb->cancelLoading(); // visibility and/or required thumb size may have changed
        if (thumb->isSelected())
            lastSelected = thumb;
    }

    if (lastSelected)
        ensureVisible(lastSelected->filePath());

    // The pixmap cache must be large enough for all thumbnails that need to be painted
    // If the cache is too small, some of the paint events always cache miss and creates
    // an endless cycle: paintEvent()->(cache miss)->fetchThumbnail()->update()->paintEvent()
    int cacheKb = 9 * 1024; // +1 below puts us at 10MB, the Qt default
    const QList<QGraphicsItem *> visibleItems = view->items(view->rect());
    if (visibleItems.count() > 0) {
        QSize sz = (visibleItems.first()->boundingRect().size() * view->devicePixelRatio()).toSize();
        const int bytesPerPixel = 4;
        const int extraRows = 2;
        cacheKb += sz.width() * sz.height() * bytesPerPixel * //
            (visibleItems.count() + extraRows * mNumCols) / 1024;
    }

    cacheKb = (cacheKb / 1024 + 1) * 1024; // to nearest MB
    QPixmapCache::setCacheLimit(cacheKb);

    mLastViewPortRect = {};
}

void DkThumbScene::updateThumbs(QVector<QSharedPointer<DkImageContainerT>> thumbs)
{
    const DkThumbLabel *anchor = mThumbLabels.value(mSelectionAnchor);
    const DkThumbLabel *cursor = mThumbLabels.value(mSelectionCursor);
    const QString anchorPath = anchor ? anchor->filePath() : QString{};
    const QString cursorPath = cursor ? cursor->filePath() : QString{};
    mSelectionAnchor = -1;
    mSelectionCursor = -1;

    // use a map as we could have 10,000 thumbs or more
    const QStringList selectedFiles = getSelectedFiles();
    QSet<QString> selected;
    selected.reserve(selectedFiles.count());
    for (auto &path : selectedFiles) {
        selected.insert(path);
    }

    QSignalBlocker blocker(this);
    clearSelection();
    blocker.unblock();

    mThumbs.clear();
    mThumbs.reserve(thumbs.size());
    for (const auto &img : thumbs) {
        mThumbs.push_back(img->originalFileInfo());
    }
    updateThumbLabels();

    blocker.reblock();

    // only the thumbs in use, the hidden ones still have the path of an old file
    for (int i = 0; i < mThumbs.size(); ++i) {
        DkThumbLabel *thumb = mThumbLabels.at(i);
        const QString path = thumb->filePath();
        bool select = selected.contains(path);
        thumb->setSelected(select);
        if (select) {
            if (path == anchorPath) {
                mSelectionAnchor = thumb->index();
            }
            if (path == cursorPath) {
                mSelectionCursor = thumb->index();
            }
        }
    }

    blocker.unblock();

    emit selectionChanged();

    showFile();

    if (mSelectionCursor >= 0) {
        DkThumbLabel *thumb = mThumbLabels.value(mSelectionCursor);
        thumb->ensureVisible();
    }

    update();
}

void DkThumbScene::updateThumbLabels()
{
    // it is quite expensive to add/remove things from scene, we can
    // update them instead and use a little more memory to keep them around
    int i = 0;
    int end = std::min(mThumbLabels.size(), mThumbs.size());
    for (; i < end; ++i) {
        DkThumbLabel *thumb = mThumbLabels.at(i);
        thumb->setFileInfo(mThumbs.at(i));
        thumb->setVisible(true);
    }

    for (; i < mThumbs.size(); ++i) {
        auto *thumb = new DkThumbLabel(mThumbLoader,
                                       mThumbs.at(i),
                                       DkSettingsManager::param().display().displaySquaredThumbs);
        connect(thumb, &DkThumbLabel::loadFileSignal, this, &DkThumbScene::loadFileSignal);
        connect(thumb, &DkThumbLabel::showFileSignal, this, &DkThumbScene::showFile);

        addItem(thumb);
        mThumbLabels.append(thumb);
    }

    for (; i < mThumbLabels.size(); ++i) {
        DkThumbLabel *thumb = mThumbLabels.at(i);
        thumb->setVisible(false);
    }

    updateLayout();
}

void DkThumbScene::setImageLoader(QSharedPointer<DkImageLoader> loader)
{
    if (mLoader != loader) {
        connectLoader(mLoader, false); // disconnect
        mLoader = loader;
        connectLoader(loader);
    }
}

void DkThumbScene::connectLoader(QSharedPointer<DkImageLoader> loader, bool connectSignals)
{
    if (!loader)
        return;

    if (connectSignals) {
        connect(loader.data(),
                &DkImageLoader::updateDirSignal,
                this,
                &DkThumbScene::updateThumbs,
                Qt::UniqueConnection);
    } else {
        disconnect(loader.data(), &DkImageLoader::updateDirSignal, this, &DkThumbScene::updateThumbs);
    }
}

void DkThumbScene::keyPressEvent(QKeyEvent *event)
{
    Qt::KeyboardModifiers mods = event->modifiers();
    mods &= ~Qt::KeypadModifier; // arrow from numpad

    // range mode: extend selection from anchor to current
    bool range = mods == Qt::ShiftModifier;

    // follow mode: extend selection from last to current; current becomes anchor
    bool follow = mods == (Qt::ShiftModifier | Qt::ControlModifier);

    // teleport mode: move to another location, deselect previous, current becomes anchor
    bool teleport = mods == Qt::ControlModifier;

    auto thumb = mThumbLabels.value(mSelectionCursor);
    if (!thumb) {
        return;
    }

    int from = thumb->index();
    int to;

    switch (event->key()) {
    case Qt::Key_Left: {
        to = from - 1;
        break;
    }
    case Qt::Key_Right: {
        to = from + 1;
        break;
    }
    case Qt::Key_Up: {
        to = from - mNumCols;
        break;
    }
    case Qt::Key_Down: {
        to = from + mNumCols;
        break;
    }
    default:
        return;
    }

    to = qBound(0, to, mThumbs.size() - 1);
    bool extend = false;

    if (range) {
        // select block from anchor to current
        from = mSelectionAnchor;
        extend = true;

        // deselect block from last cursor to current cursor
        QSignalBlocker blocker(this); // prevent selectionChanged()
        int begin = mSelectionCursor;
        int end = to;
        if (end < begin) {
            int tmp = begin;
            begin = end;
            end = tmp;
        }

        selectThumbs(false, begin, end + 1, extend);

    } else if (follow) {
        from = to;
        extend = true;
        mSelectionAnchor = to;
    } else if (teleport) {
        from = to;
        extend = true;
        mSelectionAnchor = to;

        // deselect previous cursor
        QSignalBlocker blocker(this);
        selectThumbs(false, mSelectionCursor, mSelectionCursor + 1, extend);
    } else {
        from = to;
        mSelectionAnchor = to;
    }

    mSelectionCursor = to;

    if (from > to) {
        int tmp = from;
        from = to;
        to = tmp;
    }

    selectThumbs(true, from, to + 1, extend);

    thumb = mThumbLabels.value(mSelectionCursor);
    thumb->ensureVisible(QRectF{}, 5, 5);
}

void displayFileInfoInStatusbar(const QString &filePath)
{
    QFileInfo fInfo(filePath);
    DkStatusBar *bar = DkStatusBarManager::instance().statusbar();
    if (fInfo.exists()) {
        bar->setMessage(DkUtils::readableByte(fInfo.size()), DkStatusBar::status_filesize_info);
        bar->setMessage(filePath);
    } else {
        bar->setMessage("", DkStatusBar::status_filesize_info);
    }
}

void DkThumbScene::showFile(const QString &filePath)
{
    const QStringList selectedFiles = getSelectedFiles();
    int numSelected = selectedFiles.size();
    DkStatusBar *bar = DkStatusBarManager::instance().statusbar();
    if (filePath == QDir::currentPath() || filePath.isEmpty()) { // i.e. user is NO LONGER hovering over a file
        if (numSelected == 0) {
            QString info = QString::number(mThumbs.size()) + tr(" images");
            bar->setMessage(tr("%1 | %2").arg(info, currentDir()));
            bar->setMessage("", DkStatusBar::status_filesize_info);
        } else if (numSelected == 1) {
            displayFileInfoInStatusbar(selectedFiles.at(0));
        } else {
            QString info = QString::number(numSelected) + tr(" selected");
            bar->setMessage(tr("%1 | %2").arg(info, currentDir()));
            bar->setMessage("", DkStatusBar::status_filesize_info);
        }
    } else { // i.e. user STARTED hovering over a file
        displayFileInfoInStatusbar(filePath);
    }
}

void DkThumbScene::ensureVisible(const QString &path) const
{
    // it is not clear why we need this hack, but it fixes #1408
    static bool firstTime = true;
    if (firstTime) {
        firstTime = false;
        QTimer::singleShot(0, [this, path] {
            ensureVisible(path);
        });
        return;
    }

    QGraphicsView *view = getView();
    if (!view) {
        return;
    }

    for (DkThumbLabel *label : std::as_const(mThumbLabels)) {
        if (label->filePath() == path) {
            int xMargin = 50, yMargin = 50;

            QRectF br = label->boundingRect();
            xMargin = (view->width() - br.width()) / 2;
            yMargin = (view->height() - br.height()) / 2;

            // FIXME: there are rare cases where this does not work, seemingly random
            label->ensureVisible(QRect(), xMargin, yMargin);
            break;
        }
    }
}

QString DkThumbScene::currentDir() const
{
    if (mThumbs.empty()) {
        if (mLoader) {
            return mLoader->getDirPath();
        } else { // should never happen
            return "";
        }
    }

    return mThumbs[0].dirPath();
}

QGraphicsView *DkThumbScene::getView() const
{
    QList<QGraphicsView *> list = views();
    return list.value(0);
}

void DkThumbScene::toggleThumbLabels(bool show)
{
    DkSettingsManager::param().display().showThumbLabel = show;
    update();
}

void DkThumbScene::toggleSquaredThumbs(bool squares)
{
    DkSettingsManager::param().display().displaySquaredThumbs = squares;

    for (auto *t : std::as_const(mThumbLabels)) {
        t->setFillSquare(squares);
    }
    update();
}

void DkThumbScene::increaseThumbs()
{
    resizeThumbs(1.2f);
}

void DkThumbScene::decreaseThumbs()
{
    resizeThumbs(0.8f);
}

void DkThumbScene::resizeThumbs(float dx)
{
    if (dx < 0)
        dx += 2.0f;

    int newSize = qRound(DkSettingsManager::param().display().thumbPreviewSize * dx);
    int maxSize = DkSettingsManager::param().resources().maxThumbSize;

    newSize = qBound(6, newSize, maxSize);
    DkSettingsManager::param().display().thumbPreviewSize = newSize;

    // keep the selection or center thumb visible when zooming
    DkThumbLabel *centerThumb = mThumbLabels.value(mSelectionCursor);
    if (!centerThumb) {
        centerThumb = getCenterThumb();
    }

    QString centerPath{};
    if (centerThumb) {
        centerPath = centerThumb->filePath();
        centerThumb = nullptr;
    }

    updateLayout();
    // TODO: cancel anything no longer visible

    if (!centerPath.isEmpty()) {
        ensureVisible(centerPath);
    }

    update();
}

void DkThumbScene::cancelLoading()
{
    DkThumbsThreadPool::clear();

    for (auto *t : std::as_const(mThumbLabels))
        t->cancelLoading();
}

void DkThumbScene::selectAllThumbs(bool selected)
{
    selectThumbs(selected, 0, mThumbs.size(), false);
}

void DkThumbScene::selectThumbs(bool selected, int from, int to, bool extend)
{
    if (mThumbs.empty()) {
        return;
    }

    Q_ASSERT(from >= 0 && from < mThumbs.size());
    Q_ASSERT(to >= from && to <= mThumbs.size());

    {
        QSignalBlocker blocker(this); // prevent selectionChanged()

        if (!extend) {
            clearSelection();
        }

        for (int idx = from; idx < to; idx++) {
            mThumbLabels.at(idx)->setSelected(selected);
        }
    }

    emit selectionChanged();
    showFile(); // update status bar
}

void DkThumbScene::copySelected() const
{
    const QStringList fileList = getSelectedFiles();
    if (fileList.empty()) {
        return;
    }

    QList<QUrl> urls;
    for (const auto &filePath : fileList) {
        urls.append(QUrl::fromLocalFile(filePath));
    }

    auto *mimeData = new QMimeData();
    mimeData->setUrls(urls);
    mimeData->setText(fileList.join("\n"));

    QApplication::clipboard()->setMimeData(mimeData);
}

void DkThumbScene::pasteImages() const
{
    copyImages(QApplication::clipboard()->mimeData());
}

void DkThumbScene::copyImages(const QMimeData *mimeData, const Qt::DropAction &da) const
{
    if (!mimeData || !mimeData->hasUrls() || !mLoader)
        return;

    DkFileInfo dirInfo(mLoader->getDirPath());
    if (!dirInfo.isDir()) {
        QMessageBox::information(DkUtils::getMainWindow(),
                                 tr("Copy Images"),
                                 tr("The current directory is invalid or no longer exists."));
        return;
    }

    if (dirInfo.isZipFile()) {
        QMessageBox::information(DkUtils::getMainWindow(),
                                 tr("Copy Images"),
                                 tr("Copying to an archive is unsupported."));
        return;
    }

    QDir dir = dirInfo.path();

    for (const QUrl &url : mimeData->urls()) {
        QFileInfo fileInfo = DkUtils::urlToLocalFile(url);
        QFile file(fileInfo.absoluteFilePath());
        QString newFilePath = QFileInfo(dir, fileInfo.fileName()).absoluteFilePath();

        // ignore existing silently
        if (QFile::exists(newFilePath)) {
            continue;
        }

        auto askUser = [&](const QString &aMsg) {
            int answer = QMessageBox::critical(DkUtils::getMainWindow(),
                                               tr("Error"),
                                               tr("Sorry, I cannot %1 %2").arg(aMsg, newFilePath),
                                               QMessageBox::Ok | QMessageBox::Cancel);

            return answer == QMessageBox::Cancel;
        };

        bool userCanceled = false;

        switch (da) {
        // move files -> a move is actually a rename
        case Qt::MoveAction: {
            if (!file.rename(newFilePath))
                userCanceled = askUser(tr("move"));
            break;
        }
        // create links
        case Qt::LinkAction: {
#ifdef Q_OS_WIN
            newFilePath += ".lnk";
#endif

            if (!file.link(newFilePath)) {
                userCanceled = askUser(tr("create link"));
            }
            break;
        }

        default: {
            // our default action is copying (usually done without modifiers)
            if (!file.copy(newFilePath)) {
                userCanceled = askUser(tr("copy"));
            }
            break;
        }
        }

        if (userCanceled)
            break;
    }
}

void DkThumbScene::deleteSelected()
{
    const int numFiles = getSelectedThumbs().size();

    if (numFiles <= 0)
        return;

    DkMessageBox msgBox(QMessageBox::Question,
                        tr("Delete File"),
                        tr("Shall I move %1 file(s) to trash?").arg(numFiles),
                        (QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel),
                        DkUtils::getMainWindow());

    msgBox.setDefaultButton(QMessageBox::Yes);
    msgBox.setObjectName("deleteThumbFileDialog");

    int answer = msgBox.exec();

    if (answer == QMessageBox::Yes || answer == QMessageBox::Accepted) {
        (void)DkUtils::moveToTrash(getSelectedFiles());
    }
}

void DkThumbScene::renameSelected() const
{
    const QStringList fileList = getSelectedFiles();
    if (fileList.empty())
        return;

    bool ok;
    const bool oneFile = fileList.count() == 1;
    QString newFileName = QInputDialog::getText(DkUtils::getMainWindow(),
                                                oneFile ? tr("Rename File") : tr("Rename Multiple Files"),
                                                oneFile ? tr("New Filename:") : tr("Filename Prefix:"),
                                                QLineEdit::Normal,
                                                oneFile ? QFileInfo(fileList[0]).completeBaseName() : "img",
                                                &ok);

    if (!ok || newFileName.isEmpty()) {
        return;
    }

    QString pattern = oneFile ? newFileName + ".<old>"
                              : newFileName + "<d:3>.<old>"; // no index if just 1 file was added
    DkFileNameConverter converter(pattern);

    for (int idx = 0; idx < fileList.size(); idx++) {
        QFileInfo fileInfo = QFileInfo(fileList.at(idx));
        QFile file(fileInfo.absoluteFilePath());
        QFileInfo newFileInfo(fileInfo.dir(), converter.convert(fileInfo.fileName(), idx));
        if (!file.rename(newFileInfo.absoluteFilePath())) {
            int answer = QMessageBox::critical(DkUtils::getMainWindow(),
                                               tr("Error"),
                                               tr("Sorry, I cannot rename: %1 to %2")
                                                   .arg(fileInfo.fileName(), newFileInfo.fileName()),
                                               QMessageBox::Ok | QMessageBox::Cancel);

            if (answer == QMessageBox::Cancel) {
                break;
            }
        }
    }
}

void DkThumbScene::thumbClicked(DkThumbLabel *thumb, QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    // Sparse selections using anchor+range model:
    // - normal click or ctrl-click sets the anchor
    // - shift click selects range from anchor
    // - ctrl+shift click deselects from anchor
    int to = thumb->index(), from = to;
    bool select = true, extend = false;
    mSelectionCursor = to;

    if (event->modifiers() & Qt::ShiftModifier) {
        // range selection, selection extends from anchor
        DkThumbLabel *anchor = mThumbLabels.value(mSelectionAnchor);
        if (anchor) {
            from = anchor->index();
            extend = true;
            select = !(event->modifiers() & Qt::ControlModifier);
            if (!select) {
                // do not include anchor in the deselect
                from = from > to ? from - 1 : from + 1;
            }
            if (from > to) {
                int tmp = from;
                from = to;
                to = tmp;
            }
        }
    } else if (event->modifiers() & Qt::ControlModifier) {
        // toggle single item
        mSelectionAnchor = thumb->index();
        to = thumb->index();
        from = to;
        extend = true;
        select = !thumb->isSelected();
    } else {
        mSelectionAnchor = thumb->index();
    }

    selectThumbs(select, from, to + 1, extend);
}

QVector<DkThumbLabel *> DkThumbScene::getSelectedThumbs() const
{
    const QVector<QGraphicsItem *> items = selectedItems();
    QVector<DkThumbLabel *> selected;
    selected.reserve(items.count());

    for (auto *item : items) {
        selected += static_cast<DkThumbLabel *>(item);
    }

    std::sort(selected.begin(), selected.end(), [](const DkThumbLabel *a, const DkThumbLabel *b) {
        return a->index() < b->index();
    });

    return selected;
}

QStringList DkThumbScene::getSelectedFiles() const
{
    const auto selected = getSelectedThumbs();
    QStringList fileList;
    fileList.reserve(selected.count());

    for (auto *thumb : selected) {
        fileList += thumb->filePath();
    }

    return fileList;
}

DkThumbLabel *DkThumbScene::getCenterThumb() const
{
    DkThumbLabel *centerThumb = nullptr;

    QGraphicsView *view = getView();
    if (view) {
        // we can't test a point since we might hit the space between items
        QRect centerRect = QRect{view->rect().center(), QSize{1, 1}}.adjusted(-8, -8, 8, 8);
        QList<QGraphicsItem *> centerItems = view->items(centerRect, Qt::IntersectsItemBoundingRect);
        if (!centerItems.isEmpty()) {
            centerThumb = static_cast<DkThumbLabel *>(centerItems.at(0));
        }
    }

    return centerThumb;
}

bool DkThumbScene::allThumbsSelected() const
{
    return getSelectedThumbs().count() == mThumbs.count();
}

void DkThumbScene::viewportChanged(const QRectF &portRect)
{
    if (mThumbs.empty()) {
        return; // do not load hidden thumbs
    }

    // Detect the scroll direction for prefetching
    // NOTE: It will take >1 scroll to be sure user is scrolling and it wasn't a layout change
    bool scrollUp = false, scrollDown = false;

    if (mLastViewPortRect.isNull()) {
        mLastViewPortRect = portRect;
    } else {
        float dx = portRect.x() - mLastViewPortRect.x();
        float dy = portRect.y() - mLastViewPortRect.y();
        mLastViewPortRect = portRect;
        if (dx == 0) {
            if (dy < 0) {
                scrollUp = true;
            } else if (dy > 0) {
                scrollDown = true;
            }
        }
    }

    auto *view = getView();
    Q_ASSERT(view);

    // First/last visible row and prioritize visible thumbs
    QList<DkThumbLabel *> offscreen;
    offscreen.reserve(mThumbLabels.size());

    int firstRow = -1, lastRow = -1;
    for (DkThumbLabel *thumb : std::as_const(mThumbLabels)) {
        const int row = thumb->row();
        const bool intersects = portRect.intersects(thumb->sceneBoundingRect());

        if (intersects) {
            thumb->fetchThumb(view->devicePixelRatio());
            lastRow = row;
            if (firstRow < 0) {
                firstRow = row;
            }
        } else {
            offscreen.append(thumb);
        }
    }

    // Cancel offscreen thumbnails, prefetch if they are likely to be needed soon
    const bool preloadThumbs = DkSettingsManager::param().resources().preloadThumbs;
    QList<DkThumbLabel *> prefetch;
    int numRows = lastRow - firstRow + 1;
    for (DkThumbLabel *thumb : std::as_const(offscreen)) {
        const int row = thumb->row();
        bool prevPage = scrollUp && row >= firstRow - numRows && row < firstRow;
        bool nextPage = scrollDown && row <= lastRow + numRows && row > lastRow;

        if (view && preloadThumbs && (prevPage || nextPage)) {
            prefetch.append(thumb);
        } else {
            thumb->cancelLoading();
        }
    }

    // Prioritize the first thumbs that will scroll into view
    if (scrollUp) {
        std::reverse(prefetch.begin(), prefetch.end());
    }

    for (auto *thumb : std::as_const(prefetch)) {
        thumb->fetchThumb(view->devicePixelRatio());
    }
}

QVector<QRect> DkThumbScene::getOpaqueArea() const
{
    QVector<QRect> rects;

    int rows = mNumRows;
    int cols = mNumCols;
    int count = mThumbs.size();

    auto addRect = [&](int idx) {
        QRect r = mThumbLabels[idx]->sceneBoundingRect().toRect();
        rects += r;
    };
    auto addSpan = [&](int topLeftIdx, int botRightIdx) {
        QRect topLeft = mThumbLabels[topLeftIdx]->sceneBoundingRect().toRect();
        QRect botRight = mThumbLabels[botRightIdx]->sceneBoundingRect().toRect();
        QPoint padding{1, 1}; // a little padding to avoid gaps between rects
        rects += QRect{topLeft.topLeft() - padding, botRight.bottomRight() + padding};
    };

    if (count == 0) {
        return rects;
    } else if (count == 1) {
        addRect(0);
    } else {
        if (rows > 1) {
            addSpan(0, (rows - 1) * cols - 1); // all full rows
        }
        addSpan((rows - 1) * cols, count - 1); // last row (usually partial)
    }

    return rects;
}

// DkThumbView --------------------------------------------------------------------
DkThumbsView::DkThumbsView(DkThumbScene *scene, QWidget *parent /* = 0 */)
    : QGraphicsView(scene, parent)
{
    setObjectName("DkThumbsView");

    // AnchorUnderMouse would scroll to an old mouse position when the scroll bar is shown
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setAcceptDrops(true);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [&] {
        DkThumbScene *sc = thumbsScene();
        if (sc) { // valueChanged() may fire when scene is destructed
            const QRectF portRect = mapToScene(viewport()->rect()).boundingRect();
            sc->viewportChanged(portRect);
        }
    });

    auto *scrollOnePageUpAction = new QAction(this);
    scrollOnePageUpAction->setShortcuts({QKeySequence::MoveToPreviousPage, QKeySequence(Qt::SHIFT | Qt::Key_Space)});
    connect(scrollOnePageUpAction, &QAction::triggered, this, [this] {
        if (verticalScrollBar()->isVisible()) {
            verticalScrollBar()->setValue(verticalScrollBar()->value() - verticalScrollBar()->pageStep());
        }
    });

    auto *scrollOnePageDownAction = new QAction(this);
    scrollOnePageDownAction->setShortcuts({QKeySequence::MoveToNextPage, QKeySequence(Qt::Key_Space)});
    connect(scrollOnePageDownAction, &QAction::triggered, this, [this] {
        if (verticalScrollBar()->isVisible()) {
            verticalScrollBar()->setValue(verticalScrollBar()->value() + verticalScrollBar()->pageStep());
        }
    });

    auto *scrollToTopAction = new QAction(this);
    scrollToTopAction->setShortcuts({Qt::Key_Home, QKeySequence::MoveToStartOfDocument});
    connect(scrollToTopAction, &QAction::triggered, this, [this] {
        if (verticalScrollBar()->isVisible()) {
            verticalScrollBar()->setValue(verticalScrollBar()->minimum());
        }
    });

    auto *scrollToEndAction = new QAction(this);
    scrollToEndAction->setShortcuts({Qt::Key_End, QKeySequence::MoveToEndOfDocument});
    connect(scrollToEndAction, &QAction::triggered, this, [this] {
        if (verticalScrollBar()->isVisible()) {
            verticalScrollBar()->setValue(verticalScrollBar()->maximum());
        }
    });

    auto *actionFilter = new DkActionEventFilter(this);
    actionFilter->addAction(scrollOnePageUpAction);
    actionFilter->addAction(scrollOnePageDownAction);
    actionFilter->addAction(scrollToTopAction);
    actionFilter->addAction(scrollToEndAction);
    this->installEventFilter(actionFilter);
}

DkThumbScene *DkThumbsView::thumbsScene() const
{
    return dynamic_cast<DkThumbScene *>(scene());
}

void DkThumbsView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() == Qt::ControlModifier) {
        thumbsScene()->resizeThumbs(event->angleDelta().y() / 100.0f);
    } else if (event->modifiers() == Qt::NoModifier) {
        if (verticalScrollBar()->isVisible()) {
            verticalScrollBar()->setValue(verticalScrollBar()->value() - event->angleDelta().y());
        }
    }
}

void DkThumbsView::mousePressEvent(QMouseEvent *event)
{
    mMouseDownPos = event->pos();

    // No forwarding for any buttons to ignore default item selection model
    event->accept();
}

void DkThumbsView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        // Selection happens on mouse release so click to select works and drag can work without modifier key
        DkThumbScene *sc = thumbsScene();
        DkThumbLabel *itemClicked = static_cast<DkThumbLabel *>(sc->itemAt(mapToScene(event->pos()), QTransform()));

        // If no item do nothing; this prevents misclick from clearing the selection
        if (itemClicked) {
            sc->thumbClicked(itemClicked, event);
        }
    }

    // No forwarding for any buttons to ignore default item selection model
    event->accept();
}

void DkThumbsView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    QGraphicsView::mouseDoubleClickEvent(event);

    // Prevent fullscreen switch if cursor doesn't move (qt bug?) or lies between thumbs
    event->accept();
}

void DkThumbsView::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() == Qt::LeftButton) {
        DkThumbScene *sc = thumbsScene();
        int dist = qRound(QPointF(event->pos() - mMouseDownPos).manhattanLength());

        if (dist > QApplication::startDragDistance()) {
            const QStringList fileList = sc->getSelectedFiles();

            if (!fileList.empty()) {
                QList<QUrl> urls;
                for (const auto &filePath : fileList) {
                    urls.append(QUrl::fromLocalFile(filePath));
                }

                auto *mimeData = new QMimeData;
                mimeData->setUrls(urls);

                // create thumb image
                QVector<DkThumbLabel *> tl = sc->getSelectedThumbs();
                QVector<QImage> imgs;

                for (int idx = 0; idx < tl.size() && idx < 3; idx++) {
                    imgs << tl[idx]->image();
                }

                QPixmap pm = DkImage::merge(imgs).scaledToHeight(
                    73); // 73: see https://www.youtube.com/watch?v=TIYMmbHik08

                auto *drag = new QDrag(this);
                drag->setMimeData(mimeData); // noleak: takes ownership
                drag->setPixmap(pm);

                drag->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::CopyAction);
            }
        }
    }

    QGraphicsView::mouseMoveEvent(event);
}

void DkThumbsView::dragEnterEvent(QDragEnterEvent *event)
{
    QGraphicsView::dragEnterEvent(event);

    if (event->source() == this)
        event->accept();
    else if (event->mimeData()->hasUrls()) {
        QUrl url = event->mimeData()->urls().at(0);
        url = url.toLocalFile();

        DkFileInfo file(url.toString());

        // just accept image files
        if (DkUtils::isLoadable(file))
            event->acceptProposedAction();
        else if (file.isDir())
            event->acceptProposedAction();
    }
}

void DkThumbsView::dragMoveEvent(QDragMoveEvent *event)
{
    QGraphicsView::dragMoveEvent(event);

    if (event->source() == this) {
        event->accept();
    } else if (event->mimeData()->hasUrls()) {
        QUrl url = event->mimeData()->urls().at(0);
        url = url.toLocalFile();

        DkFileInfo file(url.toString());

        // just accept image files
        if (DkUtils::isLoadable(file))
            event->acceptProposedAction();
        else if (file.isDir())
            event->acceptProposedAction();
    }
}

void DkThumbsView::dropEvent(QDropEvent *event)
{
    if (event->source() == this) {
        event->accept();
        return;
    }

    if (event->mimeData()->hasUrls() && event->mimeData()->urls().size() > 0) {
        QUrl url = event->mimeData()->urls().at(0);
        url = url.toLocalFile();

        QFileInfo file = QFileInfo(url.toString());

        // if a folder is dropped -> open it
        if (file.isDir()) {
            emit updateDirSignal(file.absoluteFilePath());
        } else {
            thumbsScene()->copyImages(event->mimeData(), event->proposedAction());
        }
    }

    QGraphicsView::dropEvent(event);
}

// DkThumbScrollWidget --------------------------------------------------------------------
DkThumbScrollWidget::DkThumbScrollWidget(DkThumbLoader *thumbLoader,
                                         QWidget *parent /* = 0 */,
                                         Qt::WindowFlags flags /* = 0 */)
    : DkWidget(parent, flags)
{
    setObjectName("DkThumbScrollWidget");
    setContentsMargins(0, 0, 0, 0);

    mThumbsScene = new DkThumbScene(thumbLoader, this);

    // resizeEvent() typically fires with screen change but doesn't see new dpr (xcb)
    mPrevDevicePixelRatio = devicePixelRatio();
    QWindow *window = topLevelWidget()->windowHandle();
    connect(window, &QWindow::screenChanged, this, [this](QScreen *) {
        const qreal dpr = devicePixelRatio();
        if (dpr != mPrevDevicePixelRatio) {
            mPrevDevicePixelRatio = dpr;
            if (isVisible()) {
                mThumbsScene->updateLayout();
            }
        }
    });

    mView = new DkThumbsView(mThumbsScene, this);
    mView->setFocusPolicy(Qt::StrongFocus);

    createActions();
    createToolbar();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(mToolbar);
    layout->addWidget(mView);
    setLayout(layout);

    enableSelectionActions();
}

DkThumbScrollWidget::~DkThumbScrollWidget()
{
    // ~QGraphicsScene will emit selectionChanged() while being destructed.
    // this gives a segfault or assertion failure (debug builds) and seems
    // to be a Qt bug IMO.
    mThumbsScene->disconnect();
}

void DkThumbScrollWidget::createToolbar()
{
    mToolbar = new QToolBar(tr("Thumb Preview Toolbar"), this);
    mToolbar->setObjectName("DkThumbToolBar");

    mToolbar->setIconSize(
        QSize(DkSettingsManager::param().effectiveIconSize(this), DkSettingsManager::param().effectiveIconSize(this)));

    DkActionManager &am = DkActionManager::instance();
    mToolbar->addAction(am.action(DkActionManager::preview_zoom_in));
    mToolbar->addAction(am.action(DkActionManager::preview_zoom_out));
    mToolbar->addAction(am.action(DkActionManager::preview_display_squares));
    mToolbar->addAction(am.action(DkActionManager::preview_show_labels));
    mToolbar->addSeparator();
    mToolbar->addAction(am.action(DkActionManager::preview_copy));
    mToolbar->addAction(am.action(DkActionManager::preview_paste));
    mToolbar->addAction(am.action(DkActionManager::preview_rename));
    mToolbar->addAction(am.action(DkActionManager::preview_delete));
    mToolbar->addSeparator();
    mToolbar->addAction(am.action(DkActionManager::preview_batch));
    mToolbar->addAction(am.action(DkActionManager::preview_print));

    // add sorting
    QString menuTitle = tr("&Sort");
    QMenu *m = mContextMenu->addMenu(menuTitle);
    m->addActions(am.sortActions().toList());

    auto *toolButton = new QToolButton(this);
    toolButton->setObjectName("DkThumbToolButton");
    toolButton->setMenu(m);
    toolButton->setAccessibleName(menuTitle);
    toolButton->setText(menuTitle);
    toolButton->setIcon(DkImage::loadIcon(":/nomacs/img/sort.svg"));
    toolButton->setPopupMode(QToolButton::InstantPopup);
    mToolbar->addWidget(toolButton);

    // filter edit
    mFilterEdit = new QLineEdit("", this);
    mFilterEdit->setPlaceholderText(tr("Filter Files (Ctrl + F)"));
    mFilterEdit->setMaximumWidth(250);

    mFilterTimer = new QTimer(this);
    mFilterTimer->setInterval(250);
    mFilterTimer->setSingleShot(true);
    connect(mFilterEdit, &QLineEdit::textChanged, this, [this] {
        mFilterTimer->start();
    });
    connect(mFilterEdit, &QLineEdit::returnPressed, this, [this] {
        mFilterTimer->stop();
        emit filterChangedSignal(mFilterEdit->text());
    });

    connect(mFilterTimer, &QTimer::timeout, this, [this] {
        emit filterChangedSignal(mFilterEdit->text());
    });

    // right align search filters
    auto *spacer = new QWidget(this);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    mToolbar->addWidget(spacer);
    mToolbar->addWidget(mFilterEdit);
}

void DkThumbScrollWidget::createActions()
{
    // create context menu
    mContextMenu = new QMenu(tr("Thumb"), this);
    QVector<QAction *> actions = DkActionManager::instance().previewActions();
    for (int idx = 0; idx < actions.size(); idx++) {
        mContextMenu->addAction(actions.at(idx));

        if (idx == DkActionManager::preview_show_labels)
            mContextMenu->addSeparator();
    }

    DkActionManager &am = DkActionManager::instance();
    addActions(am.previewActions().toList());

    // add a shortcut to open the selected image
    auto *loadFile = new QAction(tr("Open Image"), this);
    loadFile->setShortcut(Qt::Key_Return);
    connect(loadFile, &QAction::triggered, this, &DkThumbScrollWidget::onLoadFileTriggered);

    addAction(loadFile);
}

void DkThumbScrollWidget::batchProcessFiles() const
{
    QStringList fileList = mThumbsScene->getSelectedFiles();
    emit batchProcessFilesSignal(fileList);
}

void DkThumbScrollWidget::batchPrint() const
{
    QVector<QImage> imgs;
    DkBasicLoader bl;

    for (const auto &filePath : mThumbsScene->getSelectedFiles()) {
        bl.loadGeneral(filePath);

        if (!bl.image().isNull())
            imgs << bl.image();
    }

    auto *printPreviewDialog = new DkPrintPreviewDialog(DkUtils::getMainWindow());

    for (const auto &img : std::as_const(imgs)) {
        printPreviewDialog->addImage(img);
    }

    printPreviewDialog->exec();
    printPreviewDialog->deleteLater();
}

void DkThumbScrollWidget::onLoadFileTriggered()
{
    auto selected = mThumbsScene->selectedItems();

    if (selected.isEmpty())
        return;

    auto thumb = dynamic_cast<DkThumbLabel *>(selected.first());

    if (thumb)
        mThumbsScene->loadFileSignal(thumb->filePath(), false);
}

void DkThumbScrollWidget::updateThumbs(QVector<QSharedPointer<DkImageContainerT>> thumbs)
{
    mThumbsScene->updateThumbs(thumbs);
}

void DkThumbScrollWidget::clear()
{
    mThumbsScene->updateThumbs(QVector<QSharedPointer<DkImageContainerT>>());
}

QRegion DkThumbScrollWidget::getFramelessMask() const
{
    QRegion mask;
    auto *wnd = topLevelWidget();
    if (mToolbar->isVisible()) {
        QRect r = mToolbar->rect();
        r.moveTopLeft(mToolbar->mapTo(wnd, r.topLeft()));
        mask += r;
    }

    auto *scrollBar = mView->verticalScrollBar();
    if (scrollBar->isVisible()) {
        QRect r = scrollBar->rect();
        r.moveTopLeft(scrollBar->mapTo(wnd, r.topLeft()));
        mask += r;
    }

    const auto rects = mThumbsScene->getOpaqueArea();
    for (QRect r : rects) {
        QPoint p = r.topLeft();
        p = mView->mapFromScene(p);
        p = mView->viewport()->mapTo(wnd, p);
        r.moveTopLeft(p);
        mask += r;
    }
    return mask;
}

void DkThumbScrollWidget::setFolderFilter(const QString &filter)
{
    mFilterTimer->stop(); // prevent race when switching tabs

    if (filter == mFilterEdit->text()) { // setText() moves cursor while editing
        return;
    }
    // prevent filterChangeSignal, since can originate from loader
    QSignalBlocker blocker(mFilterEdit);
    mFilterEdit->setText(filter);
}

void DkThumbScrollWidget::setDir(const QString &dirPath)
{
    if (isVisible())
        emit updateDirSignal(dirPath);
}

void DkThumbScrollWidget::setVisible(bool visible)
{
    // Qt sends redundant setVisible(), ignore them
    if (mActive != visible) {
        mActive = visible;

        connectToActions(visible);

        if (!visible) {
            mThumbsScene->cancelLoading();
        }

        if (mAction) {
            mAction->blockSignals(true);
            mAction->setChecked(visible);
            mAction->blockSignals(false);
        }
    }

    DkWidget::setVisible(visible);
}

void DkThumbScrollWidget::connectToActions(bool activate)
{
    DkActionManager &am = DkActionManager::instance();
    for (QAction *a : am.previewActions()) {
        a->setEnabled(activate);
    }

    if (activate) {
        connect(am.action(DkActionManager::preview_select_all),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::selectAllThumbs);
        connect(am.action(DkActionManager::preview_zoom_in),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::increaseThumbs);
        connect(am.action(DkActionManager::preview_zoom_out),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::decreaseThumbs);
        connect(am.action(DkActionManager::preview_display_squares),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::toggleSquaredThumbs);
        connect(am.action(DkActionManager::preview_show_labels),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::toggleThumbLabels);
        connect(am.action(DkActionManager::preview_filter),
                &QAction::triggered,
                this,
                &DkThumbScrollWidget::setFilterFocus);
        connect(am.action(DkActionManager::preview_delete),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::deleteSelected);
        connect(am.action(DkActionManager::preview_copy),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::copySelected);
        connect(am.action(DkActionManager::preview_paste),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::pasteImages);
        connect(am.action(DkActionManager::preview_rename),
                &QAction::triggered,
                mThumbsScene,
                &DkThumbScene::renameSelected);
        connect(am.action(DkActionManager::preview_batch),
                &QAction::triggered,
                this,
                &DkThumbScrollWidget::batchProcessFiles);
        connect(am.action(DkActionManager::preview_print), &QAction::triggered, this, &DkThumbScrollWidget::batchPrint);

        connect(mView, &DkThumbsView::updateDirSignal, this, &DkThumbScrollWidget::updateDirSignal);
        connect(mThumbsScene, &DkThumbScene::selectionChanged, this, &DkThumbScrollWidget::enableSelectionActions);
    } else {
        disconnect(am.action(DkActionManager::preview_select_all),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::selectAllThumbs);
        disconnect(am.action(DkActionManager::preview_zoom_in),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::increaseThumbs);
        disconnect(am.action(DkActionManager::preview_zoom_out),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::decreaseThumbs);
        disconnect(am.action(DkActionManager::preview_display_squares),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::toggleSquaredThumbs);
        disconnect(am.action(DkActionManager::preview_show_labels),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::toggleThumbLabels);
        disconnect(am.action(DkActionManager::preview_filter),
                   &QAction::triggered,
                   this,
                   &DkThumbScrollWidget::setFilterFocus);
        disconnect(am.action(DkActionManager::preview_delete),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::deleteSelected);
        disconnect(am.action(DkActionManager::preview_copy),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::copySelected);
        disconnect(am.action(DkActionManager::preview_paste),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::pasteImages);
        disconnect(am.action(DkActionManager::preview_rename),
                   &QAction::triggered,
                   mThumbsScene,
                   &DkThumbScene::renameSelected);
        disconnect(am.action(DkActionManager::preview_batch),
                   &QAction::triggered,
                   this,
                   &DkThumbScrollWidget::batchProcessFiles);
        disconnect(am.action(DkActionManager::preview_print),
                   &QAction::triggered,
                   this,
                   &DkThumbScrollWidget::batchPrint);

        disconnect(mView, &DkThumbsView::updateDirSignal, this, &DkThumbScrollWidget::updateDirSignal);
        disconnect(mThumbsScene, &DkThumbScene::selectionChanged, this, &DkThumbScrollWidget::enableSelectionActions);
    }
}

void DkThumbScrollWidget::setFilterFocus() const
{
    mFilterEdit->setFocus(Qt::MouseFocusReason);
    mFilterEdit->selectAll();
}

void DkThumbScrollWidget::resizeEvent(QResizeEvent *event)
{
    if (event->oldSize().width() != event->size().width() && isVisible())
        mThumbsScene->updateLayout();

    DkWidget::resizeEvent(event);
}

void DkThumbScrollWidget::contextMenuEvent(QContextMenuEvent *event)
{
    mContextMenu->exec(event->globalPos());
    event->accept();

    // QGraphicsView::contextMenuEvent(event);
}

void DkThumbScrollWidget::enableSelectionActions()
{
    const QStringList files = mThumbsScene->getSelectedFiles();
    bool hasSelection = !files.isEmpty();
    bool isFromZip = hasSelection && DkFileInfo(files[0]).isFromZip();

    DkActionManager &am = DkActionManager::instance();
    am.action(DkActionManager::preview_copy)->setEnabled(hasSelection);
    am.action(DkActionManager::preview_rename)->setEnabled(hasSelection && !isFromZip);
    am.action(DkActionManager::preview_delete)->setEnabled(hasSelection && !isFromZip);
    am.action(DkActionManager::preview_batch)->setEnabled(hasSelection);
    am.action(DkActionManager::preview_select_all)->setChecked(mThumbsScene->allThumbsSelected());
}

// DkThumbPreviewLabel --------------------------------------------------------------------
DkThumbPreviewLabel::DkThumbPreviewLabel(const QString &filePath,
                                         DkThumbLoader *thumbLoader,
                                         int thumbSize,
                                         QWidget *parent /* = 0 */,
                                         Qt::WindowFlags f /* = 0 */)
    : QLabel(parent, f)
    , mThumbSize{thumbSize}
    , mLoader{thumbLoader}
    , mFilePath{filePath}

{
    connect(mLoader, &DkThumbLoader::thumbnailLoaded, this, &DkThumbPreviewLabel::thumbLoaded);
    connect(mLoader, &DkThumbLoader::thumbnailLoadFailed, this, [this](ThumbnailId id, const QString &path) {
        if (id != mThumbId) {
            return;
        }
        Q_ASSERT(path == mFilePath);
        mThumbId = {};

        setProperty("empty", true); // apply empty style
        style()->unpolish(this);
        style()->polish(this);
        update();
    });

    setFixedSize(mThumbSize, mThumbSize);
    setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    setStatusTip(filePath);

    QFileInfo fInfo(filePath);
    setToolTip(fInfo.fileName());

    LoadThumbnailRequest request{};
    if (DkSettingsManager::param().display().highQualityThumbs) {
        int imgSize = mThumbSize * devicePixelRatio();
        request = LoadThumbnailRequest{filePath,
                                       LoadThumbnailOption::force_size,
                                       imgSize,
                                       ScaleConstraint::shortest_side};
    } else {
        request = LoadThumbnailRequest{filePath};
    }
    mThumbId = request.id;
    mLoader->requestThumbnail(request);
}

void DkThumbPreviewLabel::thumbLoaded(ThumbnailId id, const QString &filePath, const QImage &img)
{
    if (mThumbId != id) {
        return;
    }
    mThumbId = {};
    Q_ASSERT(filePath == mFilePath);

    QPixmap pm = DkImage::makeSquare(QPixmap::fromImage(img));
    if (DkSettingsManager::param().display().highQualityThumbs) {
        pm.setDevicePixelRatio(devicePixelRatio());
    } else {
        pm = pm.scaledToWidth(width(), Qt::SmoothTransformation);
    }
    setPixmap(pm);
}

void DkThumbPreviewLabel::mousePressEvent(QMouseEvent *ev)
{
    emit loadFileSignal(mFilePath, ev->modifiers() == Qt::ControlModifier);

    // do not propagate
    // QLabel::mousePressEvent(ev);
}

// -------------------------------------------------------------------- DkRecentFilesEntry
DkRecentDirWidget::DkRecentDirWidget(const DkRecentDir &rde, DkThumbLoader *thumbLoader, QWidget *parent)
    : DkWidget(parent)
    , mRecentDir(rde)
{
    createLayout(thumbLoader);
}

void DkRecentDirWidget::createLayout(DkThumbLoader *thumbLoader)
{
    auto *dirNameLabel = new QLabel(mRecentDir.dirName(), this);
    dirNameLabel->setAlignment(Qt::AlignBottom);
    dirNameLabel->setObjectName("recentFilesTitle");

    // create buttons
    mButtons.resize(button_end);

    mButtons[button_load_dir] = new QPushButton(DkImage::loadIcon(":/nomacs/img/dir.svg"), "", this);
    mButtons[button_load_dir]->setToolTip(tr("Load the directory"));
    mButtons[button_load_dir]->setObjectName("load_dir");
    mButtons[button_load_dir]->setFlat(true);
    mButtons[button_load_dir]->hide();
    connect(mButtons[button_load_dir], &QPushButton::clicked, this, &DkRecentDirWidget::onLoadDirClicked);

    QIcon pIcon = DkImage::loadIcon(":/nomacs/img/pin.svg");
    pIcon.addFile(":/nomacs/img/pin-checked.svg", QSize(), QIcon::Normal, QIcon::On);

    mButtons[button_pin] = new QPushButton(pIcon, "", this);
    mButtons[button_pin]->setToolTip(tr("Pin this directory"));
    mButtons[button_pin]->setObjectName("pin");
    mButtons[button_pin]->setCheckable(true);
    mButtons[button_pin]->setChecked(mRecentDir.isPinned());
    mButtons[button_pin]->setFlat(true);
    mButtons[button_pin]->hide();
    connect(mButtons[button_pin], &QPushButton::clicked, this, &DkRecentDirWidget::onPinClicked);

    mButtons[button_remove] = new QPushButton(DkImage::loadIcon(":/nomacs/img/close.svg"), "", this);
    mButtons[button_remove]->setToolTip(tr("Remove this directory"));
    mButtons[button_remove]->setObjectName("remove");
    mButtons[button_remove]->setFlat(true);
    mButtons[button_remove]->hide();
    connect(mButtons[button_remove], &QPushButton::clicked, this, &DkRecentDirWidget::onRemoveClicked);

    QVector<DkThumbPreviewLabel *> tls;

    DkFileInfo firstFile = mRecentDir.firstFile();
    if (DkUtils::tryExists(firstFile, 30)) {
        const DkFileInfoList files = mRecentDir.files(4);
        for (auto &tp : files) {
            if (tp.exists()) {
                auto tpl = new DkThumbPreviewLabel(tp.path(), thumbLoader, 42, this);
                connect(tpl, &DkThumbPreviewLabel::loadFileSignal, this, &DkRecentDirWidget::loadFileSignal);
                tls << tpl;
            }
        }
    } else {
        qInfo() << "[RecentDirs]" << firstFile.path() << "does not exist or timed out";
    }

    auto *pathLabel = new QLabel(mRecentDir.dirPath(), this);
    pathLabel->setAlignment(Qt::AlignLeft);
    pathLabel->setObjectName("recentFilesPath");

    auto *layout = new QGridLayout(this);
    layout->setAlignment(Qt::AlignLeft);
    layout->addWidget(dirNameLabel, 1, 0, 1, tls.size() + 1);
    layout->setColumnStretch(tls.size() + 2, 1);
    layout->addWidget(mButtons[button_load_dir], 1, tls.size() + 3);
    layout->addWidget(mButtons[button_pin], 1, tls.size() + 4);
    layout->addWidget(mButtons[button_remove], 1, tls.size() + 5);
    layout->addWidget(pathLabel, 2, tls.size(), 1, 6);

    for (int idx = 0; idx < tls.size(); idx++)
        layout->addWidget(tls[idx], 2, idx, Qt::AlignTop);

    show();
    setCursor(Qt::PointingHandCursor);

    setToolTip(mRecentDir.dirPath());
    setStatusTip(mRecentDir.dirPath());
}

void DkRecentDirWidget::onPinClicked(bool checked)
{
    if (checked) {
        DkSettingsManager::param().global().pinnedFiles << mRecentDir.filePaths();
    } else {
        for (const QString &fp : mRecentDir.filePaths())
            DkSettingsManager::param().global().pinnedFiles.removeAll(fp);
    }
}

void DkRecentDirWidget::onRemoveClicked()
{
    mRecentDir.removeFromHistory();
    emit removeSignal();
}

void DkRecentDirWidget::onLoadDirClicked()
{
    emit loadDirSignal(mRecentDir.dirPath());
}

void DkRecentDirWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !mRecentDir.isEmpty()) {
        emit loadFileSignal(mRecentDir.firstFilePath(), event->modifiers() == Qt::ControlModifier);
    }

    DkWidget::mousePressEvent(event);
}

void DkRecentDirWidget::enterEvent(DkEnterEvent *event)
{
    for (auto b : std::as_const(mButtons)) {
        b->show();
    }

    DkWidget::enterEvent(event);
}

void DkRecentDirWidget::leaveEvent(QEvent *event)
{
    for (auto b : std::as_const(mButtons)) {
        b->hide();
    }

    DkWidget::leaveEvent(event);
}

// -------------------------------------------------------------------- DkRecentFilesEntry
DkRecentFilesWidget::DkRecentFilesWidget(DkThumbLoader *thumbLoader, QWidget *parent)
    : DkWidget(parent)
    , mThumbLoader{thumbLoader}
{
    createLayout();
    setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
}

QRegion DkRecentFilesWidget::getFramelessMask() const
{
    QRegion mask{};
    const auto *wnd = topLevelWidget();
    QWidget *w = mScrollArea->widget();
    if (w) {
        QRect r = w->rect();
        r.moveTopLeft(w->mapTo(wnd, r.topLeft()));
        mask += r;
    }

    auto scrollBar = mScrollArea->verticalScrollBar();
    if (scrollBar->isVisible()) {
        QRect r = scrollBar->rect();
        r.moveTopLeft(scrollBar->mapTo(wnd, r.topLeft()));
        mask += r;
    }

    return mask;
}

void DkRecentFilesWidget::setVisible(bool visible)
{
    if (visible)
        updateList();
    if (mAction) {
        mAction->blockSignals(true);
        mAction->setChecked(visible);
        mAction->blockSignals(false);
    }

    DkWidget::setVisible(visible);
}

void DkRecentFilesWidget::createLayout()
{
    mScrollArea = new QScrollArea(this);
    auto *sl = new QVBoxLayout(this);
    sl->addWidget(mScrollArea);
    sl->setContentsMargins(0, 0, 0, 0);

    mScrollArea->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);

    // updateList();
}

void DkRecentFilesWidget::updateList()
{
    DkTimer dt;

    const DkRecentDirManager fm;

    auto *dummy = new QWidget(this);
    auto *l = new QVBoxLayout(dummy);

    const QList<DkRecentDir> dirs = fm.recentDirs();
    mEmpty = dirs.empty();

    for (const auto &rd : dirs) {
        auto *rf = new DkRecentDirWidget(rd, mThumbLoader, dummy);
        rf->setMaximumWidth(500);
        connect(rf, &DkRecentDirWidget::loadFileSignal, this, &DkRecentFilesWidget::loadFileSignal);
        connect(rf, &DkRecentDirWidget::loadDirSignal, this, &DkRecentFilesWidget::loadDirSignal);
        connect(rf, &DkRecentDirWidget::removeSignal, this, &DkRecentFilesWidget::entryRemoved);

        l->addWidget(rf);
    }

    qInfo() << "[RecentDirs] list updated in"
            << dt; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks) false positive on layout

    mScrollArea->setWidget(dummy);
}

void DkRecentFilesWidget::entryRemoved()
{
    updateList();
    if (mEmpty) {
        emit emptySignal();
    }
}

// -------------------------------------------------------------------- DkRecentDir
DkRecentDir::DkRecentDir(const DkFileInfo &dir, const DkFileInfoList &files, bool pinned)
{
    mDir = dir;
    mFiles = files;
    mIsPinned = pinned;
}

void DkRecentDir::update(const DkRecentDir &dir)
{
    Q_ASSERT(dir.mDir.path() == mDir.path());

    for (auto &info : dir.mFiles) {
        mFiles.removeAll(info);
        mFiles.append(info);
    }
}

void DkRecentDir::append(const DkFileInfo &file)
{
    Q_ASSERT(file.dirPath() == mDir.path());
    Q_ASSERT(!mFiles.contains(file));
    mFiles.append(file);
}

DkFileInfoList DkRecentDir::files(int max) const
{
    DkFileInfoList list = mFiles;
    if (max > 0)
        list = mFiles.mid(0, max);
    return list;
}

QStringList DkRecentDir::filePaths(int max) const
{
    DkFileInfoList list = mFiles;
    if (max > 0)
        list = mFiles.mid(0, max);

    QStringList paths;
    for (auto &info : std::as_const(list))
        paths.append(info.path());

    return paths;
}

QString DkRecentDir::dirName() const
{
    return mDir.fileName();
}

QString DkRecentDir::dirPath() const
{
    if (mFiles.empty())
        return {};

    return mDir.path();
}

void DkRecentDir::removeFromHistory() const
{
    QStringList &pinnedFiles = DkSettingsManager::param().global().pinnedFiles;
    QStringList &recentFiles = DkSettingsManager::param().global().recentFiles;

    for (const auto &info : mFiles) {
        QString filePath = info.path();
        pinnedFiles.removeAll(filePath);
        recentFiles.removeAll(filePath);
    }

    DkSettingsManager::param().saveHistory();
}

// -------------------------------------------------------------------- DkRecentDirManager
DkRecentDirManager::DkRecentDirManager()
{
    // sync with other instances, but allow private mode to have its own temporary history
    if (!DkSettingsManager::param().app().privateMode) {
        DkSettingsManager::param().loadHistory();
    }

    // pinned dirs appear first, followed by dirs of recent files
    mDirs = genFileLists(DkSettingsManager::param().global().pinnedFiles, true);
    QList<DkRecentDir> recentDirs = genFileLists(DkSettingsManager::param().global().recentFiles);

    // merge pinned dirs with recent dirs
    for (const auto &recentDir : std::as_const(recentDirs)) {
        int idx = mDirs.indexOf(recentDir);
        if (idx < 0)
            mDirs.append(recentDir);
        else
            mDirs[idx].update(recentDir);
    }
}

bool DkRecentDirManager::isEmpty()
{
    const auto &global = DkSettingsManager::param().global();
    return global.pinnedFiles.empty() && global.recentFiles.empty();
}

QList<DkRecentDir> DkRecentDirManager::genFileLists(const QStringList &filePaths, bool pinned)
{
    QList<DkRecentDir> recentDirs; // keeps the order of dirs the same as filePaths (fixes #279)
    QHash<QString, int> dirIndex; // use a map to avoid unecessary filesystem syscalls
    for (const QString &recentFilePath : filePaths) {
        // We do not require the file/dir to exist here
        // - The check can be incredibly slow for disconnected networked resources
        // - We do not want to hide history and have it potentially come back later
        DkFileInfo fileInfo(recentFilePath);
        QString dirPath = fileInfo.dirPath();

        auto it = dirIndex.find(dirPath);
        if (it == dirIndex.end()) {
            recentDirs.append(DkRecentDir(DkFileInfo{dirPath}, DkFileInfoList{fileInfo}, pinned));
            dirIndex[dirPath] = recentDirs.count() - 1;
        } else {
            recentDirs[it.value()].append(fileInfo);
        }
    }

    return recentDirs;
}
}
