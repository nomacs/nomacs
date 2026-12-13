#include "DkSettings.h"
#include "DkTestFixture.h"
#include "DkWidgets.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSortFilterProxyModel>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>

TEST_F(AppTest, ExplorerOpensOnlyOnExplicitUserSelection)
{
    ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
    nmc::DkSettingsManager::param().initFileFilters();
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QDir(dir.path()).mkdir("a"));
    ASSERT_TRUE(QDir(dir.path()).mkdir("b"));

    nmc::DkExplorer explorer("File Explorer");
    auto *tree = explorer.findChild<QTreeView *>();
    ASSERT_NE(tree, nullptr);
    auto *model = qobject_cast<QSortFilterProxyModel *>(tree->model());
    ASSERT_NE(model, nullptr);

    auto *fileModel = explorer.getModel();
    QEventLoop loop;
    QObject::connect(fileModel, &QFileSystemModel::directoryLoaded, &loop, [&](const QString &loaded) {
        if (QDir(loaded) == QDir(dir.path()))
            loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);

    const QModelIndex rootSource = fileModel->setRootPath(dir.path());
    if (fileModel->rowCount(rootSource) < 2)
        loop.exec();

    const QModelIndex rootIndex = model->mapFromSource(rootSource);
    ASSERT_TRUE(rootIndex.isValid());
    ASSERT_GE(model->rowCount(rootIndex), 2);
    tree->setRootIndex(rootIndex);

    const QModelIndex first = model->index(0, 0, rootIndex);
    const QModelIndex second = model->index(1, 0, rootIndex);
    ASSERT_TRUE(first.isValid());
    ASSERT_TRUE(second.isValid());

    const QString firstPath = fileModel->fileInfo(model->mapToSource(first)).filePath();
    const QString secondPath = fileModel->fileInfo(model->mapToSource(second)).filePath();

    QStringList openedDirectories;
    QObject::connect(&explorer, &nmc::DkExplorer::openDir, &explorer, [&openedDirectories](const QString &path) {
        openedDirectories.append(path);
    });

    // Implicit selection changes (hidden or visible) must not open items even when load-selected is enabled.
    explorer.enableLoadSelected(true);
    tree->setCurrentIndex(first);
    EXPECT_TRUE(openedDirectories.isEmpty());

    explorer.resize(300, 300);
    explorer.show();
    QCoreApplication::processEvents();
    tree->setCurrentIndex(second);
    EXPECT_TRUE(openedDirectories.isEmpty());

    // Explicit keyboard navigation opens when load-selected is enabled.
    QKeyEvent keyUp(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QCoreApplication::sendEvent(tree, &keyUp);
    EXPECT_EQ(openedDirectories, QStringList{firstPath});

    // Explicit mouse press on the viewport also counts as user input.
    openedDirectories.clear();
    const QRect secondRect = tree->visualRect(second);
    ASSERT_TRUE(secondRect.isValid());
    const QPointF pos = secondRect.center();
    QMouseEvent mousePress(QEvent::MouseButtonPress,
                           pos,
                           tree->viewport()->mapToGlobal(pos),
                           Qt::LeftButton,
                           Qt::LeftButton,
                           Qt::NoModifier);
    QCoreApplication::sendEvent(tree->viewport(), &mousePress);
    EXPECT_EQ(openedDirectories, QStringList{secondPath});

    // When load-selected is disabled, keyboard navigation does not open items.
    openedDirectories.clear();
    explorer.enableLoadSelected(false);
    QKeyEvent keyUpDisabled(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QCoreApplication::sendEvent(tree, &keyUpDisabled);
    EXPECT_TRUE(openedDirectories.isEmpty());

    // Explicit click still opens the item.
    emit tree->clicked(second);
    EXPECT_EQ(openedDirectories, QStringList{secondPath});
}
