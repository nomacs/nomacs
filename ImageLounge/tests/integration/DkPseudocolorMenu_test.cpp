#include "DkNoMacs.h"

#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QMenu>
#include <QToolBar>
#include <memory>

using PseudocolorMenu = AppTest;

TEST_F(PseudocolorMenu, ToolbarPopupForwardsToPanelsAction)
{
    nmc::DkSettingsManager::instance().init();
    nmc::DkSettingsManager::param().app().currentAppMode = nmc::DkSettings::mode_contrast;
    nmc::DkNoMacsContrast window;
    const std::unique_ptr<QMenu> menu(window.createPopupMenu());
    ASSERT_NE(menu, nullptr);
    auto *toolbar = window.findChild<QToolBar *>("TransferToolBar");
    ASSERT_NE(toolbar, nullptr);
    QAction *modeAction = nmc::DkActionManager::instance().action(nmc::DkActionManager::panel_transfertoolbar);
    QAction *viewAction = toolbar->toggleViewAction();
    ASSERT_TRUE(modeAction->isChecked());
    EXPECT_FALSE(menu->actions().contains(modeAction));
    ASSERT_TRUE(menu->actions().contains(viewAction));

    // Observe the mode action without restarting the test process.
    QObject::disconnect(modeAction, &QAction::triggered, &window, nullptr);
    int activations = 0;
    QObject::connect(modeAction, &QAction::triggered, &window, [&activations](bool checked) {
        EXPECT_FALSE(checked);
        ++activations;
    });
    toolbar->show();
    viewAction->setChecked(true);
    viewAction->trigger();

    EXPECT_EQ(activations, 1);
    EXPECT_TRUE(viewAction->isChecked());
    EXPECT_FALSE(toolbar->isHidden());
}
