#include "DkCentralWidget.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkTestFixture.h"
#include "DkViewPort.h"

#include <QMouseEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QWindow>

using ViewportNavigationTest = AppTest;

static void sendMouseEvent(QWidget &window,
                           QEvent::Type type,
                           const QPoint &position,
                           Qt::MouseButton button = Qt::NoButton)
{
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonPress ? button : Qt::NoButton;
    QMouseEvent event(type, position, window.mapToGlobal(position), button, buttons, Qt::NoModifier);
    // Deliver to the window so Qt performs normal child widget hit testing.
    QApplication::sendEvent(window.windowHandle(), &event);
    QApplication::processEvents();
}

TEST_F(ViewportNavigationTest, HoverBesideSideThumbnailsRevealsNavigationButtons)
{
    ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
    nmc::DkSettingsManager::instance().init();
    auto &settings = nmc::DkSettingsManager::param();
    settings.display().showNavigation = true;
    settings.display().thumbSize = 180;
    settings.display().animateWidgets = false;

    QTemporaryDir files;
    ASSERT_TRUE(files.isValid());
    QImage image(24, 24, QImage::Format_RGB32);
    image.fill(Qt::red);
    ASSERT_TRUE(image.save(files.filePath("first.png")));
    image.fill(Qt::blue);
    ASSERT_TRUE(image.save(files.filePath("second.png")));

    nmc::DkNoMacsIpl window;
    window.resize(900, 500);
    window.show();
    window.openFileEvent(files.filePath("second.png"));
    QApplication::processEvents();

    auto *view = window.findChild<nmc::DkViewPort *>();
    ASSERT_NE(view, nullptr);
    auto *preview = view->findChild<QWidget *>("DkFilePreview");
    ASSERT_NE(preview, nullptr);
    const auto buttons = view->findChildren<QPushButton *>("hudNavigationButton");
    ASSERT_EQ(buttons.size(), 2);
    auto *previous = buttons.at(0);
    auto *next = buttons.at(1);
    QWidget *canvas = view->viewport();

    const auto hover = [&window, canvas](int x) {
        sendMouseEvent(window, QEvent::MouseMove, canvas->mapTo(&window, QPoint(x, canvas->height() / 2)));
    };
    const auto click = [&window, canvas](QPushButton *button, int fromX) {
        const QPoint from = canvas->mapTo(&window, QPoint(fromX, canvas->height() / 2));
        const QPoint position = button->mapTo(&window, button->rect().center());
        for (int step = 1; step <= 8; step++) {
            sendMouseEvent(window, QEvent::MouseMove, from + (position - from) * step / 8);
        }
        EXPECT_TRUE(button->isVisible());
        sendMouseEvent(window, QEvent::MouseButtonPress, position, Qt::LeftButton);
        sendMouseEvent(window, QEvent::MouseButtonRelease, position, Qt::LeftButton);
    };
    const auto showSide = [preview](const QString &label) {
        for (auto *action : preview->findChildren<QAction *>()) {
            if (action->text() == label) {
                action->trigger();
                QApplication::processEvents();
                return true;
            }
        }
        return false;
    };

    ASSERT_TRUE(showSide("Show Left"));
    ASSERT_TRUE(preview->isVisible());
    ASSERT_GT(preview->width(), 100);
    const int left = canvas->mapFromGlobal(preview->mapToGlobal(QPoint(preview->width(), 0))).x() + 8;
    hover(left);
    EXPECT_TRUE(previous->isVisible());
    EXPECT_FALSE(next->isVisible());
    click(previous, left);
    EXPECT_EQ(window.getTabWidget()->getCurrentFilePath(), files.filePath("first.png"));

    ASSERT_TRUE(showSide("Show Right"));
    ASSERT_TRUE(preview->isVisible());
    ASSERT_GT(preview->width(), 100);
    const int right = canvas->mapFromGlobal(preview->mapToGlobal(QPoint())).x() - 8;
    hover(right);
    EXPECT_FALSE(previous->isVisible());
    EXPECT_TRUE(next->isVisible());
    click(next, right);
    EXPECT_EQ(window.getTabWidget()->getCurrentFilePath(), files.filePath("second.png"));

    preview->hide();
    QApplication::processEvents();
    hover(canvas->width() / 2);
    EXPECT_FALSE(previous->isVisible());
    EXPECT_FALSE(next->isVisible());
    hover(8);
    EXPECT_TRUE(previous->isVisible());
    hover(canvas->width() - 8);
    EXPECT_TRUE(next->isVisible());
}
