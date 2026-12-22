#include "DkCentralWidget.h"
#include "DkNoMacs.h"
#include "DkProcess.h"
#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QImage>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>

// Blocks each batch item until the test releases it
class BlockingBatch : public nmc::DkAbstractBatch
{
public:
    using nmc::DkAbstractBatch::compute;

    bool compute(QImage &, QStringList &) const override
    {
        mStarted.release();
        mBlock.acquire();
        return true;
    }

    bool isActive() const override
    {
        return true;
    }

    mutable QSemaphore mStarted;
    mutable QSemaphore mBlock;
};

class BatchCancelTest : public AppTest
{
protected:
    static constexpr int kNumFiles = 20;
    static constexpr int kTimeout = 10000;

    void SetUp() override
    {
        AppTest::SetUp();
        ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
        nmc::DkSettingsManager::instance().init();
        nmc::DkSettingsManager::param().global().numThreads = 1;

        mDir.reset(new QTemporaryDir);
        ASSERT_TRUE(mDir->isValid());
        QImage image(2, 2, QImage::Format_RGB32);
        image.fill(Qt::red);
        QStringList files;
        for (int idx = 0; idx < kNumFiles; idx++) {
            files << mDir->filePath(QString("%1.png").arg(idx));
            ASSERT_TRUE(image.save(files.last()));
        }

        mWindow.reset(new nmc::DkNoMacsIpl);
        mWindow->show();
        mWindow->getTabWidget()->addTab(nmc::DkTabInfo::tab_recent_files);
        mWindow->getTabWidget()->showBatch();

        mProcessing = mWindow->findChild<nmc::DkBatchProcessing *>();
        ASSERT_NE(mProcessing, nullptr);

        mBatch = QSharedPointer<BlockingBatch>::create();
        nmc::DkSaveInfo saveInfo;
        saveInfo.setMode(nmc::DkSaveInfo::mode_do_not_save_output);
        nmc::DkBatchConfig config(files, mDir->path(), "<c:0>.<old>");
        config.setSaveInfo(saveInfo);
        config.setProcessFunctions({mBatch});
        mProcessing->setBatchConfig(config);
    }

    void TearDown() override
    {
        mBatch->mBlock.release(kNumFiles);
        mWindow.reset();
        mDir.reset();
        AppTest::TearDown();
    }

    void startBatch()
    {
        mProcessing->compute();
        ASSERT_TRUE(mBatch->mStarted.tryAcquire(1, kTimeout));
        ASSERT_TRUE(mProcessing->isComputing());
    }

    // Answer the prompt as soon as it shows up
    void answerPrompt(QMessageBox::StandardButton answer)
    {
        QObject::connect(&mPromptTimer, &QTimer::timeout, mWindow.data(), [this, answer] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) {
                return;
            }
            mPromptTimer.stop();
            mNumPrompts++;
            // active work can only finish after the prompt was answered
            if (answer == QMessageBox::Yes) {
                QTimer::singleShot(100, mWindow.data(), [this] {
                    if (mWhileWaiting) {
                        mWhileWaiting();
                    }
                    mBatch->mBlock.release(kNumFiles);
                });
            }
            box->button(answer)->click();
        });
        mPromptTimer.start(10);

        // do not hang if something else is blocking
        QTimer::singleShot(kTimeout, mWindow.data(), [this] {
            ADD_FAILURE() << "timeout";
            mBatch->mBlock.release(kNumFiles);
            while (QWidget *widget = QApplication::activeModalWidget()) {
                widget->hide();
            }
        });
    }

    // Close the window and answer the prompt, returns true if the window was closed
    bool closeWindow(QMessageBox::StandardButton answer)
    {
        answerPrompt(answer);
        return mWindow->close();
    }

    QScopedPointer<QTemporaryDir> mDir;
    QScopedPointer<nmc::DkNoMacsIpl> mWindow;
    QSharedPointer<BlockingBatch> mBatch;
    nmc::DkBatchProcessing *mProcessing = nullptr;
    QTimer mPromptTimer;
    std::function<void()> mWhileWaiting;
    int mNumPrompts = 0;
};

TEST_F(BatchCancelTest, IdleBatchClosesWithoutPrompt)
{
    EXPECT_TRUE(closeWindow(QMessageBox::No));
    EXPECT_EQ(mNumPrompts, 0);
}

TEST_F(BatchCancelTest, AnsweringNoKeepsWindowOpenAndBatchRunning)
{
    startBatch();

    EXPECT_FALSE(closeWindow(QMessageBox::No));
    EXPECT_EQ(mNumPrompts, 1);
    EXPECT_TRUE(mWindow->isVisible());
    EXPECT_TRUE(mProcessing->isComputing());

    mBatch->mBlock.release(kNumFiles);
    mProcessing->waitForFinished();
    EXPECT_EQ(mProcessing->getNumProcessed(), kNumFiles);
}

TEST_F(BatchCancelTest, AnsweringYesWaitsForActiveWorkAndSkipsTheRest)
{
    startBatch();

    EXPECT_TRUE(closeWindow(QMessageBox::Yes));
    EXPECT_EQ(mNumPrompts, 1);
    EXPECT_FALSE(mProcessing->isComputing());
    EXPECT_LT(mProcessing->getNumProcessed(), kNumFiles);
}

TEST_F(BatchCancelTest, ClosingWaitDialogKeepsWindowBlocked)
{
    startBatch();

    bool checked = false;
    mWhileWaiting = [&checked] {
        auto *dialog = qobject_cast<QProgressDialog *>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->close(); // close button, Alt+F4
        EXPECT_EQ(QApplication::activeModalWidget(), dialog);
        dialog->reject(); // escape
        EXPECT_EQ(QApplication::activeModalWidget(), dialog);
        checked = true;
    };

    EXPECT_TRUE(closeWindow(QMessageBox::Yes));
    EXPECT_TRUE(checked);
    EXPECT_EQ(mNumPrompts, 1);
    EXPECT_FALSE(mProcessing->isComputing());
}

TEST_F(BatchCancelTest, PromptsAfterBatchTabSwitchedToAnotherMode)
{
    startBatch();
    mWindow->getTabWidget()->showRecentFiles();

    EXPECT_FALSE(closeWindow(QMessageBox::No));
    EXPECT_EQ(mNumPrompts, 1);
    EXPECT_TRUE(mProcessing->isComputing());
}

TEST_F(BatchCancelTest, PromptsWhenClosingBatchTab)
{
    startBatch();

    answerPrompt(QMessageBox::No);
    EXPECT_FALSE(mWindow->getTabWidget()->removeTab());
    EXPECT_EQ(mNumPrompts, 1);
    EXPECT_TRUE(mProcessing->isComputing());
}
