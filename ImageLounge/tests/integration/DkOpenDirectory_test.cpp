#include "DkCentralWidget.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QFileDialog>
#include <QTemporaryDir>
#include <QTimer>

using OpenDirectoryTest = AppTest;

TEST_F(OpenDirectoryTest, AcceptedOpenSurvivesClosingTabsWithHistoryDisabled)
{
    ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
    nmc::DkSettingsManager::instance().init();
    auto &settings = nmc::DkSettingsManager::param();
    settings.global().logRecentFiles = false;
    settings.global().recentFiles.clear();
    settings.global().recentFolders.clear();
    settings.resources().nativeDialog = false;

    QTemporaryDir files;
    ASSERT_TRUE(files.isValid());
    QImage image(24, 24, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QString filePath = files.filePath("image.png");
    ASSERT_TRUE(image.save(filePath));

    nmc::DkNoMacsIpl window;
    window.getTabWidget()->addTab();
    window.show();
    QApplication::processEvents();
    bool accepted = false;
    QTimer::singleShot(0, &window, [&] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            if (auto *dialog = qobject_cast<QFileDialog *>(widget)) {
                dialog->selectFile(filePath);
                accepted = QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
                return;
            }
        }
    });
    window.openFile();
    ASSERT_TRUE(accepted);
    QApplication::processEvents();
    window.getTabWidget()->clearAllTabs();
    window.getTabWidget()->addTab();
    QApplication::processEvents();

    EXPECT_EQ(QDir(window.getTabWidget()->getCurrentDir()).absolutePath(), files.path());
    EXPECT_TRUE(settings.global().recentFiles.isEmpty());
    EXPECT_TRUE(settings.global().recentFolders.isEmpty());
}
