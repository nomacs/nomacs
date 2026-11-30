#include "DkNoMacs.h"

#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QToolBar>
#include <memory>

using PseudocolorMenu = AppTest;

TEST_F(PseudocolorMenu, ToolbarPopupUsesPanelsAction)
{
    nmc::DkSettingsManager::instance().init();
    nmc::DkSettingsManager::param().app().currentAppMode = nmc::DkSettings::mode_contrast;
    nmc::DkNoMacsContrast window;
    const std::unique_ptr<QMenu> menu(window.createPopupMenu());
    ASSERT_NE(menu, nullptr);
    auto *toolbar = window.findChild<QToolBar *>("TransferToolBar");
    ASSERT_NE(toolbar, nullptr);
    QAction *action = nmc::DkActionManager::instance().action(nmc::DkActionManager::panel_transfertoolbar);
    EXPECT_TRUE(action->isChecked());
    EXPECT_TRUE(menu->actions().contains(action));
    EXPECT_FALSE(menu->actions().contains(toolbar->toggleViewAction()));
}
