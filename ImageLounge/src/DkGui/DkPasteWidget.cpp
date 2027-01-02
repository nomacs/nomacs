/*******************************************************************************************************
 DkPasteWidget.cpp
 Created on:	22.12.2026

 nomacs is a fast and small image viewer with the capability of synchronizing multiple instances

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

#include "DkPasteWidget.h"

#include "DkBaseViewPort.h"
#include "DkImageStorage.h"
#include "DkSettings.h"

#include <QCheckBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

#include <algorithm>
#include <cmath>
#include <optional>

namespace nmc
{
static constexpr int previewSize = 96;
static constexpr int minPreviewSize = 24;
static constexpr int buttonPadding = 8;
static constexpr int buttonMargin = 10;

static std::optional<Qt::Edge> edgeForKey(int key)
{
    switch (key) {
    case Qt::Key_Left:
        return Qt::LeftEdge;
    case Qt::Key_Up:
        return Qt::TopEdge;
    case Qt::Key_Right:
        return Qt::RightEdge;
    case Qt::Key_Down:
        return Qt::BottomEdge;
    default:
        return {};
    }
}

static int longestSide(const QImage &img)
{
    return std::max(img.width(), img.height());
}

static QImage reduceImage(const QImage &img, double factor)
{
    if (img.isNull() || factor >= 1.0) {
        return img;
    }

    const QSize size(std::max(1, qRound(img.width() * factor)), std::max(1, qRound(img.height() * factor)));
    if (std::min(size.width(), size.height()) > 1) {
        return DkImage::createThumb(img, std::max(size.width(), size.height()));
    }
    // createThumb() does not support extreme aspect ratios
    return img.scaled(size, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

DkPasteWidget::DkPasteWidget(QWidget *parent)
    : DkWidget(parent)
{
    setObjectName("DkPasteWidget");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    const auto addButton = [this](Qt::Edge edge, const QString &name, const QString &toolTip) {
        auto *button = new QPushButton(this);
        button->setObjectName("hudPasteButton");
        button->setAccessibleName(name);
        button->setToolTip(toolTip);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus); // keys are handled by this widget
        connect(button, &QPushButton::clicked, this, [this, edge] {
            choose(edge);
        });
        return SideButton{edge, button};
    };

    mSideButtons = {
        addButton(Qt::LeftEdge, tr("Left"), tr("Paste to the left of the image (Left Arrow)")),
        addButton(Qt::TopEdge, tr("Top"), tr("Paste above the image (Up Arrow)")),
        addButton(Qt::RightEdge, tr("Right"), tr("Paste to the right of the image (Right Arrow)")),
        addButton(Qt::BottomEdge, tr("Bottom"), tr("Paste below the image (Down Arrow)")),
    };

    mFitSize = new QCheckBox(tr("Fit Size"), this);
    mFitSize->setObjectName("hudPasteFitSize");
    mFitSize->setToolTip(tr("Resize the pasted image to the height or width of the current image (Space)"));
    mFitSize->setFocusPolicy(Qt::NoFocus);
    mFitSize->setChecked(DkSettingsManager::param().global().pasteFitSize);
    connect(mFitSize, &QCheckBox::toggled, this, [this](bool checked) {
        DkSettingsManager::param().global().pasteFitSize = checked;
        updatePreviews();
    });
}

void DkPasteWidget::setViewPort(const DkBaseViewPort *viewPort)
{
    mViewPort = viewPort;
}

void DkPasteWidget::setImages(const QImage &base, const QImage &addition)
{
    mAddition = addition;

    // The pasted image can be much larger or smaller. If it is fitted, only the aspect ratio matters,
    // so reduce both independently to keep details.
    const double size = previewSize * devicePixelRatioF();
    mBase = reduceImage(base, size / longestSide(base));
    mFitAddition = reduceImage(addition, size / longestSide(addition));

    const double relativeFactor = size / std::max(longestSide(base), longestSide(addition));
    mRelativeBase = reduceImage(base, relativeFactor);
    mRelativeAddition = reduceImage(addition, relativeFactor);

    // other windows/tabs share this setting
    const QSignalBlocker blocker(mFitSize);
    mFitSize->setChecked(DkSettingsManager::param().global().pasteFitSize);

    updateLayout();
}

void DkPasteWidget::clearImages()
{
    mAddition = {};
    mBase = {};
    mFitAddition = {};
    mRelativeBase = {};
    mRelativeAddition = {};
}

QPixmap DkPasteWidget::createPreview(Qt::Edge edge, bool fitSize) const
{
    const QImage &base = fitSize ? mBase : mRelativeBase;
    const QImage &addition = fitSize ? mFitAddition : mRelativeAddition;
    QImage joined = DkImage::attachImage(base, addition, edge, fitSize);
    if (joined.isNull()) {
        return {};
    }
    joined = DkImage::convertToColorSpaceInPlace(this, joined);

    // area of the pasted image
    const bool horizontal = edge == Qt::LeftEdge || edge == Qt::RightEdge;
    QRectF pasted;
    if (horizontal) {
        pasted.setSize(QSizeF(joined.width() - base.width(), fitSize ? base.height() : addition.height()));
        pasted.moveLeft(edge == Qt::RightEdge ? base.width() : 0);
    } else {
        pasted.setSize(QSizeF(fitSize ? base.width() : addition.width(), joined.height() - base.height()));
        pasted.moveTop(edge == Qt::BottomEdge ? base.height() : 0);
    }

    const double dpr = devicePixelRatioF();
    const QSize iconSize = mSideButtons.front().button->iconSize();
    QPixmap preview(iconSize * dpr);
    preview.setDevicePixelRatio(dpr);
    preview.fill(Qt::transparent);

    const double scale = std::min(static_cast<double>(iconSize.width()) / joined.width(),
                                  static_cast<double>(iconSize.height()) / joined.height());
    const QSizeF size = QSizeF(joined.size()) * scale;
    const QPointF offset((iconSize.width() - size.width()) / 2.0, (iconSize.height() - size.height()) / 2.0);

    QPainter painter(&preview);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF(offset, size), joined);

    // mark the pasted image, the pen must not be clipped
    constexpr double penWidth = 2.0;
    QRectF frame(pasted.topLeft() * scale + offset, pasted.size() * scale);
    frame.adjust(penWidth / 2, penWidth / 2, -penWidth / 2, -penWidth / 2);
    painter.setPen(QPen(DkSettingsManager::param().display().highlightColor, penWidth));
    painter.drawRect(frame.normalized());

    return preview;
}

void DkPasteWidget::updatePreviews()
{
    if (mAddition.isNull()) {
        return;
    }

    for (const SideButton &side : mSideButtons) {
        side.button->setIcon(createPreview(side.edge, mFitSize->isChecked()));
    }
}

void DkPasteWidget::updateLayout()
{
    if (mAddition.isNull()) {
        return;
    }

    // Three buttons must fit in each direction, use smaller ones if the window is small
    const int maxButtonSize = (std::min(width(), height()) - 4 * buttonMargin) / 3;
    const int iconSize = std::clamp(maxButtonSize - 2 * buttonPadding, minPreviewSize, previewSize);
    const int buttonSize = iconSize + 2 * buttonPadding;
    const QSize fitSize = mFitSize->sizeHint();

    // Place buttons at the sides of the visible part of the image, but make sure they do not overlap
    const QRect visible = mViewPort ? mViewPort->getImageViewRect().toAlignedRect().intersected(rect()) : rect();
    const QSize minSize(2 * buttonSize + std::max(buttonSize, fitSize.width()) + 4 * buttonMargin,
                        3 * buttonSize + 4 * buttonMargin);
    QRect area(QPoint(), visible.size().expandedTo(minSize).boundedTo(size()));
    area.moveCenter(visible.isEmpty() ? rect().center() : visible.center());
    area.moveLeft(std::clamp(area.left(), 0, width() - area.width()));
    area.moveTop(std::clamp(area.top(), 0, height() - area.height()));

    const QRect inner = area.adjusted(buttonMargin, buttonMargin, -buttonMargin, -buttonMargin);
    for (const SideButton &side : mSideButtons) {
        QRect r(QPoint(), QSize(buttonSize, buttonSize));
        r.moveCenter(inner.center());
        switch (side.edge) {
        case Qt::LeftEdge:
            r.moveLeft(inner.left());
            break;
        case Qt::TopEdge:
            r.moveTop(inner.top());
            break;
        case Qt::RightEdge:
            r.moveRight(inner.right());
            break;
        case Qt::BottomEdge:
            r.moveBottom(inner.bottom());
            break;
        }
        side.button->setIconSize(QSize(iconSize, iconSize));
        side.button->setGeometry(r);
    }

    QRect fitRect(QPoint(), fitSize);
    fitRect.moveCenter(inner.center());
    mFitSize->setGeometry(fitRect);

    updatePreviews();
}

void DkPasteWidget::choose(Qt::Edge edge)
{
    // closing clears the image
    const QImage addition = mAddition;
    emit closeSignal();
    emit pasteSignal(addition, edge);
}

bool DkPasteWidget::event(QEvent *event)
{
    // our keys have precedence over global shortcuts, e.g. for the previous and next file
    if (event->type() == QEvent::ShortcutOverride) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (edgeForKey(key) || key == Qt::Key_Space || key == Qt::Key_Escape) {
            event->accept();
            return true;
        }
    }

    return DkWidget::event(event);
}

void DkPasteWidget::keyPressEvent(QKeyEvent *event)
{
    if (const auto edge = edgeForKey(event->key())) {
        choose(*edge);
    } else if (event->key() == Qt::Key_Space) {
        mFitSize->toggle();
    } else if (event->key() == Qt::Key_Escape) {
        emit closeSignal();
    } else {
        DkWidget::keyPressEvent(event);
    }
}

void DkPasteWidget::mousePressEvent(QMouseEvent *event)
{
    event->accept();
    emit closeSignal();
}

void DkPasteWidget::mouseMoveEvent(QMouseEvent *event)
{
    // do not propagate, otherwise the viewport shows navigation buttons
    event->accept();
}

void DkPasteWidget::resizeEvent(QResizeEvent *event)
{
    DkWidget::resizeEvent(event);
    updateLayout();
}
}
