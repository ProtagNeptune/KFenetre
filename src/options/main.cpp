// SPDX-License-Identifier: GPL-2.0-or-later
// kfenetre-options: started by tools\options.cmd, which sets the language and the folders of Qt.
#include "optionsdialog.h"

#include <QApplication>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("kfenetre-options"));
    OptionsDialog dialog;
    dialog.show();
    return app.exec();
}
