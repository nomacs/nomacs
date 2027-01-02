#include "DkActionManager.h"
#include "DkControlWidget.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkTestFixture.h"
#include "DkViewPort.h"

#include <QCheckBox>
#include <QClipboard>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QUrl>

#include <memory>

using nmc::DkActionManager;

class PasteIntoTest : public AppTest
{
protected:
    void SetUp() override
    {
        AppTest::SetUp();
        ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
        nmc::DkSettingsManager::instance().init();
        ASSERT_FALSE(nmc::DkSettingsManager::param().global().pasteFitSize);

        mFiles = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(mFiles->isValid());
        mBase = QImage(40, 60, QImage::Format_RGB32);
        mBase.fill(Qt::red);
        ASSERT_TRUE(mBase.save(mFiles->filePath("base.png")));
        mOther = QImage(20, 10, QImage::Format_RGB32);
        mOther.fill(Qt::blue);
        ASSERT_TRUE(mOther.save(mFiles->filePath("other.png")));

        mWindow = std::make_unique<nmc::DkNoMacsIpl>();
        mWindow->resize(900, 500);
        mWindow->show();

        mAction = DkActionManager::instance().action(DkActionManager::edit_paste_into);
        EXPECT_TRUE(DkActionManager::instance().editMenu()->actions().contains(mAction));
        EXPECT_FALSE(mAction->isEnabled()); // no image loaded

        // loading is asynchronous, actions are enabled when the image is displayed
        mWindow->openFileEvent(mFiles->filePath("base.png"));
        QElapsedTimer timer;
        timer.start();
        while (!mAction->isEnabled() && timer.elapsed() < 5000) {
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        }
        mView = mWindow->findChild<nmc::DkViewPort *>();
        ASSERT_NE(mView, nullptr);
        ASSERT_EQ(mView->getImage().size(), mBase.size());
        mHud = mView->findChild<QWidget *>("DkPasteWidget");
        ASSERT_NE(mHud, nullptr);
        mFit = mHud->findChild<QCheckBox *>("hudPasteFitSize");
        ASSERT_NE(mFit, nullptr);
        for (auto *button : mHud->findChildren<QPushButton *>("hudPasteButton")) {
            mButtons[button->accessibleName()] = button;
        }
        ASSERT_EQ(mButtons.size(), 4);

        QApplication::clipboard()->setImage(mOther);
    }

    void TearDown() override
    {
        if (mView && mView->isEdited()) {
            undo(); // nothing to save on exit
        }
        mWindow.reset();
        AppTest::TearDown();
    }

    bool isOpen() const
    {
        return mView->getController()->isPasteIntoVisible();
    }

    void undo() const
    {
        DkActionManager::instance().action(DkActionManager::edit_undo)->trigger();
        EXPECT_EQ(mView->getImage().size(), mBase.size());
    }

    // like Qt does it: shortcuts are only triggered if the override is not accepted
    bool pressKey(int key) const
    {
        QKeyEvent override(QEvent::ShortcutOverride, key, Qt::NoModifier);
        override.ignore();
        QApplication::sendEvent(mHud, &override);
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(mHud, &press);
        return override.isAccepted();
    }

    std::unique_ptr<QTemporaryDir> mFiles;
    std::unique_ptr<nmc::DkNoMacsIpl> mWindow;
    QImage mBase;
    QImage mOther;
    QAction *mAction = nullptr;
    nmc::DkViewPort *mView = nullptr;
    QWidget *mHud = nullptr;
    QCheckBox *mFit = nullptr;
    QMap<QString, QPushButton *> mButtons;
};

TEST_F(PasteIntoTest, ButtonsPasteClipboardNextToImage)
{
    mAction->trigger();
    ASSERT_TRUE(isOpen());
    EXPECT_FALSE(mView->isEdited());
    mButtons["Right"]->click();
    EXPECT_FALSE(isOpen());
    EXPECT_TRUE(mView->isEdited());
    ASSERT_EQ(mView->getImage().size(), QSize(60, 60));
    EXPECT_EQ(mView->getImage().pixelColor(40, 0), QColor(Qt::blue));
    EXPECT_EQ(mView->getImage().pixelColor(40, 59).alpha(), 0);
    undo();

    // fit size: 20x10 -> 120x60 and 40x20
    mAction->trigger();
    const qint64 previewKey = mButtons["Left"]->icon().cacheKey();
    mFit->click();
    EXPECT_TRUE(isOpen());
    EXPECT_NE(mButtons["Left"]->icon().cacheKey(), previewKey);
    EXPECT_TRUE(nmc::DkSettingsManager::param().global().pasteFitSize);
    mButtons["Left"]->click();
    ASSERT_EQ(mView->getImage().size(), QSize(160, 60));
    EXPECT_EQ(mView->getImage().pixelColor(0, 59), QColor(Qt::blue));
    EXPECT_EQ(mView->getImage().pixelColor(120, 0), QColor(Qt::red));
    undo();

    // copied file, this is what edit_copy or a file manager provides
    auto *mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(mFiles->filePath("other.png"))});
    QApplication::clipboard()->setMimeData(mime);
    mAction->trigger();
    EXPECT_TRUE(mFit->isChecked()); // it is remembered
    mButtons["Top"]->click();
    ASSERT_EQ(mView->getImage().size(), QSize(40, 80));
    EXPECT_EQ(mView->getImage().pixelColor(0, 0), QColor(Qt::blue));
    EXPECT_EQ(mView->getImage().pixelColor(0, 20), QColor(Qt::red));
    undo();

    mAction->trigger();
    mButtons["Bottom"]->click();
    ASSERT_EQ(mView->getImage().size(), QSize(40, 80));
    EXPECT_EQ(mView->getImage().pixelColor(0, 59), QColor(Qt::red));
    EXPECT_EQ(mView->getImage().pixelColor(0, 60), QColor(Qt::blue));
}

TEST_F(PasteIntoTest, KeysHavePrecedenceOverShortcuts)
{
    mAction->trigger();
    EXPECT_TRUE(pressKey(Qt::Key_Space));
    EXPECT_TRUE(mFit->isChecked());
    EXPECT_TRUE(pressKey(Qt::Key_Space));
    EXPECT_FALSE(mFit->isChecked());
    EXPECT_FALSE(pressKey(Qt::Key_Z));
    EXPECT_TRUE(isOpen());

    EXPECT_TRUE(pressKey(Qt::Key_Down));
    EXPECT_FALSE(isOpen());
    ASSERT_EQ(mView->getImage().size(), QSize(40, 70));
    EXPECT_EQ(mView->getImage().pixelColor(0, 60), QColor(Qt::blue));
}

TEST_F(PasteIntoTest, ClosesWithoutChanges)
{
    // no image in clipboard
    QApplication::clipboard()->setText("not an image");
    mAction->trigger();
    EXPECT_FALSE(isOpen());
    QApplication::clipboard()->setImage(mOther);

    mAction->trigger();
    EXPECT_TRUE(pressKey(Qt::Key_Escape));
    EXPECT_FALSE(isOpen());

    mAction->trigger();
    ASSERT_TRUE(isOpen());
    mAction->trigger();
    EXPECT_FALSE(isOpen());

    mAction->trigger();
    const QPointF corner(1, 1);
    QMouseEvent press(QEvent::MouseButtonPress,
                      corner,
                      mHud->mapToGlobal(corner),
                      Qt::LeftButton,
                      Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(mHud, &press);
    EXPECT_FALSE(isOpen());

    EXPECT_FALSE(mView->isEdited());
    EXPECT_EQ(mView->getImage().size(), mBase.size());

    // the preview would show the previous image
    mAction->trigger();
    mView->setImage(mOther);
    EXPECT_FALSE(isOpen());
}

TEST_F(PasteIntoTest, ButtonsDoNotOverlap)
{
    mAction->trigger();
    for (const QSize &size : {QSize(900, 500), QSize(400, 900), QSize(420, 330)}) {
        mWindow->resize(size);
        QApplication::processEvents();

        QVector<QWidget *> widgets{mFit};
        for (QPushButton *button : std::as_const(mButtons)) {
            widgets.append(button);
        }
        for (int i = 0; i < widgets.size(); ++i) {
            EXPECT_TRUE(mHud->rect().contains(widgets[i]->geometry())) << i;
            for (int j = 0; j < i; ++j) {
                EXPECT_FALSE(widgets[i]->geometry().intersects(widgets[j]->geometry())) << i << " " << j;
            }
        }
        EXPECT_LT(mButtons["Left"]->x(), mButtons["Right"]->x());
        EXPECT_LT(mButtons["Top"]->y(), mButtons["Bottom"]->y());
    }
}
