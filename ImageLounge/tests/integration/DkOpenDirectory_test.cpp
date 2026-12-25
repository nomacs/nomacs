#include "DkCentralWidget.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkTestFixture.h"
#include "DkWidgets.h"

#include <QFile>
#include <QFileDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

class OpenDirectoryTest : public AppTest
{
protected:
    void SetUp() override
    {
        AppTest::SetUp();
        ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
        nmc::DkSettingsManager::instance().init();
        auto &settings = nmc::DkSettingsManager::param();
        settings.global().logRecentFiles = false;
        settings.global().recentFiles.clear();
        settings.global().recentFolders.clear();
        settings.resources().nativeDialog = false;
        settings.app().singleInstance = true;
    }

    static void show(nmc::DkNoMacsIpl &window)
    {
        window.getTabWidget()->addTab();
        window.show();
        QApplication::processEvents();
    }

    static void emptyTab(nmc::DkNoMacsIpl &window)
    {
        window.getTabWidget()->clearAllTabs();
        window.getTabWidget()->addTab();
        QApplication::processEvents();
    }

    static bool image(const QString &path)
    {
        QImage picture(24, 24, QImage::Format_RGB32);
        picture.fill(Qt::red);
        return picture.save(path);
    }

    static void answer(nmc::DkNoMacsIpl &window, const QString &path, bool accept, bool &handled)
    {
        QTimer::singleShot(0, &window, [path, accept, &handled] {
            for (QWidget *widget : QApplication::topLevelWidgets()) {
                if (auto *dialog = qobject_cast<QFileDialog *>(widget)) {
                    dialog->selectFile(path);
                    handled = QMetaObject::invokeMethod(dialog, accept ? "accept" : "reject", Qt::DirectConnection);
                    return;
                }
            }
        });
    }
};

class AcceptedOpenTest : public OpenDirectoryTest, public ::testing::WithParamInterface<int>
{
};

TEST_P(AcceptedOpenTest, RemembersDirectoryWithoutSavingHistory)
{
    QTemporaryDir files;
    ASSERT_TRUE(files.isValid());
    const QString filePath = files.filePath("image.png");
    ASSERT_TRUE(image(filePath));
    nmc::DkNoMacsIpl window;
    show(window);
    auto &settings = nmc::DkSettingsManager::param();
    settings.global().lastSaveDir = "independent-save-directory";
    bool handled = false;
    switch (GetParam()) {
    case 0:
        answer(window, filePath, true, handled);
        window.openFile();
        ASSERT_TRUE(handled);
        break;
    case 1:
        answer(window, files.path(), true, handled);
        window.openDir();
        ASSERT_TRUE(handled);
        break;
    case 2: {
        QFile list(files.filePath("tabs.txt"));
        ASSERT_TRUE(list.open(QIODevice::WriteOnly));
        list.write(filePath.toUtf8() + "\n");
        list.close();
        answer(window, list.fileName(), true, handled);
        window.openFileList();
        ASSERT_TRUE(handled);
        break;
    }
    default: {
        window.showExplorer(true, false);
        auto *explorer = window.findChild<nmc::DkExplorer *>();
        ASSERT_NE(explorer, nullptr);
        if (GetParam() == 3)
            emit explorer->openFile(filePath);
        else
            emit explorer->openDir(files.path());
        break;
    }
    }
    QApplication::processEvents();
    emptyTab(window);
    EXPECT_EQ(QDir(window.getTabWidget()->getCurrentDir()).absolutePath(), files.path());
    EXPECT_TRUE(settings.global().recentFiles.isEmpty());
    EXPECT_TRUE(settings.global().recentFolders.isEmpty());
    EXPECT_EQ(settings.global().lastSaveDir, "independent-save-directory");
    QSettings saved(files.filePath("settings.ini"), QSettings::IniFormat);
    settings.save(saved, true);
    for (const QString &key : saved.allKeys())
        EXPECT_FALSE(saved.value(key).toString().contains(files.path())) << qPrintable(key);
}

INSTANTIATE_TEST_SUITE_P(UserActions, AcceptedOpenTest, ::testing::Values(0, 1, 2, 3, 4));

TEST_F(OpenDirectoryTest, CancelAndExternalOpenDoNotReplaceAcceptedDirectory)
{
    QTemporaryDir selected;
    QTemporaryDir external;
    ASSERT_TRUE(selected.isValid());
    ASSERT_TRUE(external.isValid());
    ASSERT_TRUE(image(selected.filePath("selected.png")));
    ASSERT_TRUE(image(external.filePath("external.png")));
    nmc::DkNoMacsIpl window;
    show(window);
    bool handled = false;
    answer(window, selected.filePath("selected.png"), true, handled);
    window.openFile();
    ASSERT_TRUE(handled);
    emptyTab(window);
    handled = false;
    answer(window, external.path(), false, handled);
    window.openDir();
    ASSERT_TRUE(handled);
    EXPECT_EQ(QDir(window.getTabWidget()->getCurrentDir()).absolutePath(), selected.path());
    window.openFileEvent(external.filePath("external.png"));
    QApplication::processEvents();
    EXPECT_EQ(QDir(window.getTabWidget()->getCurrentDir()).absolutePath(), external.path());
    emptyTab(window);
    EXPECT_EQ(QDir(window.getTabWidget()->getCurrentDir()).absolutePath(), selected.path());
}

TEST_F(OpenDirectoryTest, RemovedDirectoryUsesDefaultFallback)
{
    QTemporaryDir selected;
    ASSERT_TRUE(selected.isValid());
    nmc::DkNoMacsIpl window;
    show(window);
    bool handled = false;
    answer(window, selected.path(), true, handled);
    window.openDir();
    ASSERT_TRUE(handled);
    emptyTab(window);
    ASSERT_TRUE(selected.remove());
    EXPECT_EQ(window.getTabWidget()->getCurrentDir(),
              QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
}
