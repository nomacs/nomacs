#include "DkSettings.h"
#include "DkTestFixture.h"
#include "DkWidgets.h"

#include <QSortFilterProxyModel>
#include <QTemporaryDir>
#include <QTreeView>

TEST_F(AppTest, ExplorerOpensSelectedDirectoryOnlyWhenVisible)
{
    ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
    nmc::DkSettingsManager::param().initFileFilters();
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    nmc::DkExplorer explorer("File Explorer");
    auto *tree = explorer.findChild<QTreeView *>();
    ASSERT_NE(tree, nullptr);
    auto *model = qobject_cast<QSortFilterProxyModel *>(tree->model());
    ASSERT_NE(model, nullptr);
    const QModelIndex index = model->mapFromSource(explorer.getModel()->setRootPath(dir.path()));
    ASSERT_TRUE(index.isValid());

    QStringList openedDirectories;
    QObject::connect(&explorer, &nmc::DkExplorer::openDir, &explorer, [&openedDirectories](const QString &path) {
        openedDirectories.append(path);
    });
    explorer.enableLoadSelected(true);
    tree->setCurrentIndex(index);
    EXPECT_TRUE(openedDirectories.isEmpty());

    tree->setCurrentIndex(QModelIndex());
    explorer.show();
    tree->setCurrentIndex(index);
    EXPECT_EQ(openedDirectories, QStringList{dir.path()});
}
