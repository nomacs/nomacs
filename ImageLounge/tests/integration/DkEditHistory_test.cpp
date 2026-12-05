#include "DkBasicLoader.h"
#include "DkImageContainer.h"
#include "DkImageLoader.h"
#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QDateTime>
#include <QDialog>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>

namespace
{
QImage solidImage(Qt::GlobalColor color)
{
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(color);
    return image;
}

bool cancelSavePrompt(nmc::DkImageLoader &loader, bool &promptShown)
{
    QTimer dismissPrompt;
    QObject::connect(&dismissPrompt, &QTimer::timeout, [&] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<QDialog *>(widget);
            if (dialog && dialog->objectName() == "saveEditDialog") {
                promptShown = true;
                dialog->done(QMessageBox::Cancel);
            }
        }
    });
    dismissPrompt.start(10);
    return loader.promptSaveBeforeUnload();
}

class EditHistoryTest : public AppTest
{
protected:
    void SetUp() override
    {
        AppTest::SetUp();
        nmc::DkSettingsManager::param().setToDefaultSettings();
        ASSERT_TRUE(mDir.isValid());
        mPath = mDir.filePath("image.png");
        ASSERT_TRUE(solidImage(Qt::red).save(mPath));
        QFile file(mPath);
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
    }

    QTemporaryDir mDir;
    QString mPath;
};

TEST_F(EditHistoryTest, UndoRestoresCleanStateAndKeepsRedo)
{
    auto image = QSharedPointer<nmc::DkImageContainerT>::create(nmc::DkFileInfo(mPath));
    ASSERT_TRUE(image->loadImage());
    EXPECT_FALSE(image->isEdited());

    nmc::DkImageLoader loader;
    loader.blockSignals(true);
    loader.setCurrentImage(image);
    bool promptShown = false;
    image->setImage(solidImage(Qt::green), "First edit");
    EXPECT_TRUE(image->isEdited());
    loader.undo();
    EXPECT_EQ(image->image().pixelColor(0, 0), QColor(Qt::red));
    EXPECT_FALSE(image->isEdited());
    EXPECT_TRUE(cancelSavePrompt(loader, promptShown));
    EXPECT_FALSE(promptShown);

    loader.redo();
    EXPECT_EQ(image->image().pixelColor(0, 0), QColor(Qt::green));
    EXPECT_TRUE(image->isEdited());
    EXPECT_FALSE(cancelSavePrompt(loader, promptShown));
    EXPECT_TRUE(promptShown);

    image->setHistoryIndex(0);
    EXPECT_FALSE(image->isEdited());
    image->setRating(3);
    EXPECT_TRUE(image->isEdited());
    loader.undo();
    EXPECT_FALSE(image->isEdited());
}

TEST_F(EditHistoryTest, ANewEditAfterUndoIsDirtyAndReplacesRedo)
{
    nmc::DkImageContainerT image{nmc::DkFileInfo(mPath)};
    ASSERT_TRUE(image.loadImage());
    image.setImage(solidImage(Qt::green), "First edit");
    image.undo();
    EXPECT_FALSE(image.isEdited());

    image.setImage(solidImage(Qt::blue), "Replacement edit");
    EXPECT_TRUE(image.isEdited());
    EXPECT_EQ(image.getLoader()->history()->size(), 2);
    image.undo();
    EXPECT_FALSE(image.isEdited());
    image.redo();
    EXPECT_TRUE(image.isEdited());
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::blue));
}

TEST_F(EditHistoryTest, SameFileSaveReloadStartsANewCleanHistory)
{
    nmc::DkImageContainerT image{nmc::DkFileInfo(mPath)};
    ASSERT_TRUE(image.loadImage());
    image.setImage(solidImage(Qt::green), "Save this edit");
    QEventLoop saveCompletion;
    bool saved = false;
    QObject::connect(&image, &nmc::DkImageContainerT::fileSavedSignal, &saveCompletion, [&](const QString &, bool ok) {
        saved = ok;
        saveCompletion.quit();
    });
    QTimer::singleShot(5000, &saveCompletion, &QEventLoop::quit);
    ASSERT_TRUE(image.saveImageThreaded(mPath));
    saveCompletion.exec();
    ASSERT_TRUE(saved);
    EXPECT_FALSE(image.isEdited());
    EXPECT_EQ(QImage(mPath).pixelColor(0, 0), QColor(Qt::green));

    QEventLoop reload;
    QObject::connect(&image, &nmc::DkImageContainerT::fileLoadedSignal, &reload, &QEventLoop::quit);
    QTimer::singleShot(5000, &reload, &QEventLoop::quit);
    image.checkForFileUpdates();
    reload.exec();
    ASSERT_TRUE(image.hasImage());
    EXPECT_EQ(image.getLoader()->historyIndex(), 0);
    image.setImage(solidImage(Qt::blue), "Next edit");
    image.undo();
    EXPECT_FALSE(image.isEdited());
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::green));
    image.redo();
    EXPECT_TRUE(image.isEdited());
}

TEST_F(EditHistoryTest, SaveAsKeepsTheOriginalAvailableAsACleanState)
{
    nmc::DkImageContainerT image{nmc::DkFileInfo(mPath)};
    ASSERT_TRUE(image.loadImage());
    image.setImage(solidImage(Qt::green), "Edit pixels");
    const QString copyPath = mDir.filePath("copy.png");
    QEventLoop saveCompletion;
    QObject::connect(&image, &nmc::DkImageContainerT::fileSavedSignal, &saveCompletion, &QEventLoop::quit);
    QTimer::singleShot(5000, &saveCompletion, &QEventLoop::quit);
    ASSERT_TRUE(image.saveImageThreaded(copyPath));
    saveCompletion.exec();
    EXPECT_EQ(QImage(copyPath).pixelColor(0, 0), QColor(Qt::green));
    EXPECT_EQ(QImage(mPath).pixelColor(0, 0), QColor(Qt::red));
    EXPECT_FALSE(image.isEdited());
    image.redo(); // The history cursor is already at the last entry.
    EXPECT_FALSE(image.isEdited());
    image.undo();
    EXPECT_FALSE(image.isEdited());
    image.redo();
    EXPECT_TRUE(image.isEdited());
}

TEST_F(EditHistoryTest, SavingToAnOpenedSymlinksTargetRetiresTheOldOriginal)
{
    const QString alias = mDir.filePath("alias.png");
    ASSERT_TRUE(QFile::link(mPath, alias));
    ASSERT_TRUE(QFileInfo(alias).isSymLink());
    nmc::DkImageContainerT image{nmc::DkFileInfo(alias)};
    ASSERT_TRUE(image.loadImage());
    image.setImage(solidImage(Qt::green), "Write this edit");

    QEventLoop saveCompletion;
    QObject::connect(&image, &nmc::DkImageContainerT::fileSavedSignal, &saveCompletion, &QEventLoop::quit);
    QTimer::singleShot(5000, &saveCompletion, &QEventLoop::quit);
    ASSERT_TRUE(image.saveImageThreaded(mPath));
    saveCompletion.exec();
    ASSERT_EQ(QImage(mPath).pixelColor(0, 0), QColor(Qt::green));
    ASSERT_EQ(QImage(alias).pixelColor(0, 0), QColor(Qt::green));

    image.setImage(solidImage(Qt::blue), "Edit again before reload");
    image.setHistoryIndex(0);
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::red));
    EXPECT_TRUE(image.isEdited());
}

TEST_F(EditHistoryTest, UndoAllowsAPendingExternalChangeToReload)
{
    nmc::DkImageContainerT image{nmc::DkFileInfo(mPath)};
    ASSERT_TRUE(image.loadImage());
    image.setImage(solidImage(Qt::green), "Edit pixels");
    ASSERT_TRUE(solidImage(Qt::blue).save(mPath));
    image.checkForFileUpdates();
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::green));
    image.undo();
    EXPECT_FALSE(image.isEdited());

    QEventLoop fileLoad;
    QObject::connect(&image, &nmc::DkImageContainerT::fileLoadedSignal, &fileLoad, &QEventLoop::quit);
    QTimer::singleShot(2000, &fileLoad, &QEventLoop::quit);
    image.checkForFileUpdates();
    fileLoad.exec();
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::blue));
}

TEST_F(EditHistoryTest, UndoDoesNotDismissMissingFileRecovery)
{
    nmc::DkSettingsManager::param().global().askToSaveDeletedFiles = true;
    nmc::DkImageContainerT image{nmc::DkFileInfo(mPath)};
    QEventLoop initialLoad;
    QObject::connect(&image, &nmc::DkImageContainerT::fileLoadedSignal, &initialLoad, &QEventLoop::quit);
    QTimer::singleShot(5000, &initialLoad, &QEventLoop::quit);
    ASSERT_TRUE(image.loadImageThreaded());
    initialLoad.exec();
    ASSERT_EQ(image.getLoadState(), nmc::DkImageContainer::loaded);
    const QByteArray recoveryBuffer = *image.getFileBuffer();
    ASSERT_FALSE(recoveryBuffer.isEmpty());

    image.setImage(solidImage(Qt::green), "Edit pixels");
    ASSERT_TRUE(QFile::remove(mPath));
    image.checkForFileUpdates();
    image.undo();
    EXPECT_TRUE(image.isEdited());
    EXPECT_EQ(image.image().pixelColor(0, 0), QColor(Qt::red));
    EXPECT_EQ(*image.getFileBuffer(), recoveryBuffer);
}
TEST_F(EditHistoryTest, UndoBeforeFileWatchRunsStillPromptsToRecoverDeletedFile)
{
    nmc::DkSettingsManager::param().global().askToSaveDeletedFiles = true;
    auto image = QSharedPointer<nmc::DkImageContainerT>::create(nmc::DkFileInfo(mPath));
    ASSERT_TRUE(image->loadImage());
    const QByteArray recoveryBuffer = *image->getFileBuffer();
    ASSERT_FALSE(recoveryBuffer.isEmpty());
    nmc::DkImageLoader loader;
    loader.blockSignals(true);
    loader.setCurrentImage(image);

    image->setImage(solidImage(Qt::green), "Edit pixels");
    ASSERT_TRUE(QFile::remove(mPath));
    loader.undo();
    EXPECT_EQ(image->image().pixelColor(0, 0), QColor(Qt::red));
    EXPECT_TRUE(image->isEdited());
    bool promptShown = false;
    EXPECT_FALSE(cancelSavePrompt(loader, promptShown));
    EXPECT_TRUE(promptShown);
    EXPECT_EQ(*image->getFileBuffer(), recoveryBuffer);
}
} // namespace
