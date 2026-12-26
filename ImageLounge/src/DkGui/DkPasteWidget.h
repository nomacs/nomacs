/*******************************************************************************************************
 DkPasteWidget.h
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
#pragma once

#include <QImage>

#include <array>

#include "DkBaseWidgets.h"

class QCheckBox;

namespace nmc
{
class DkBaseViewPort;

/**
 * HUD to choose the side of the current image where another image is pasted
 *
 * There is a button at each side, showing a preview of the result.
 * Arrow keys choose a side, space toggles "Fit Size", and escape or a click elsewhere cancels.
 */
class DllCoreExport DkPasteWidget : public DkWidget
{
    Q_OBJECT

public:
    explicit DkPasteWidget(QWidget *parent = nullptr);

    /// The buttons are placed at the sides of the image displayed by the viewport
    void setViewPort(const DkBaseViewPort *viewPort);

    /**
     * @param base the current image
     * @param addition the image to paste
     */
    void setImages(const QImage &base, const QImage &addition);
    void clearImages();

    void updateLayout();

signals:
    void pasteSignal(const QImage &addition, Qt::Edge edge);
    void closeSignal();

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct SideButton {
        Qt::Edge edge;
        QPushButton *button;
    };

    void choose(Qt::Edge edge);
    void updatePreviews();
    QPixmap createPreview(Qt::Edge edge, bool fitSize) const;

    const DkBaseViewPort *mViewPort = nullptr;
    std::array<SideButton, 4> mSideButtons{};
    QCheckBox *mFitSize = nullptr;
    QImage mBase; // reduced, for preview only
    QImage mAddition;
    QImage mFitAddition; // reduced, for preview of "Fit Size"
    QImage mRelativeBase; // reduced by the same factor as mRelativeAddition
    QImage mRelativeAddition;
};
}
