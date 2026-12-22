#include "DkQuickAccess.h"

#include "DkTestFixture.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCompleter>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMainWindow>
#include <string>

class QuickAccess : public ActionsTest
{
protected:
    // type "open" in the quick access edit, press the given keys, and return the executed commands
    static std::string typeOpenAndPress(const QVector<Qt::Key> &keys)
    {
        QAction image("&Open Image");
        QAction directory("Open &Directory");
        QAction tab("Open &Tab");
        QAction zoom("&Zoom In");
        nmc::DkQuickAccess quickAccess;
        quickAccess.addActions({&zoom, &image, &directory, &tab});

        QMainWindow window;
        auto *edit = new nmc::DkQuickAccessEdit(&window);
        window.setCentralWidget(edit);
        window.show();
        window.activateWindow();
        edit->setModel(quickAccess.getModel());
        QCoreApplication::processEvents();
        EXPECT_TRUE(edit->hasFocus());

        QStringList executed;
        QObject::connect(edit, &nmc::DkQuickAccessEdit::executeSignal, &window, [&executed](const QString &cmd) {
            executed.append(cmd);
        });

        for (const QChar c : QStringLiteral("open")) {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(edit, &press);
        }

        // the popup receives all keys while it is open
        QAbstractItemView *popup = edit->completer()->popup();
        EXPECT_TRUE(popup->isVisible());
        EXPECT_EQ(popup->model()->rowCount(), 3);
        for (const Qt::Key key : keys) {
            QWidget *receiver = popup->isVisible() ? static_cast<QWidget *>(popup) : edit;
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(receiver, &press);
        }

        return executed.join(", ").toStdString();
    }
};

TEST_F(QuickAccess, ExecutesEntrySelectedWithArrowKeys)
{
    EXPECT_EQ(typeOpenAndPress({Qt::Key_Down, Qt::Key_Down, Qt::Key_Return}), "Open Directory");
}

TEST_F(QuickAccess, ExecutesEntryAcceptedBeforeReturn)
{
    // tab closes the popup and keeps the selected entry in the line edit
    EXPECT_EQ(typeOpenAndPress({Qt::Key_Up, Qt::Key_Tab, Qt::Key_Return}), "Open Tab");
}

TEST_F(QuickAccess, ExecutesFirstMatchWithoutSelection)
{
    EXPECT_EQ(typeOpenAndPress({Qt::Key_Return}), "Open Image");
}
