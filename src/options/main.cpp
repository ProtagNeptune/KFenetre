// SPDX-License-Identifier: GPL-2.0-or-later
// kfenetre-options: started by tools\options.cmd, which sets the language and the folders of Qt.
#include "optionsdialog.h"

#include <KLocalizedString>

#include <QApplication>
#include <QDir>
#include <QTranslator>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("kfenetre-options"));
    QTranslator qtTranslations;
    const QString translations = QDir(QApplication::applicationDirPath()).filePath(QStringLiteral("../translations"));
    for (const QString &language : KLocalizedString::languages()) {
        if (language == QLatin1String("en_US") || language == QLatin1String("en")) {
            break;
        }
        if (qtTranslations.load(QStringLiteral("qtbase_") + language, translations)) {
            app.installTranslator(&qtTranslations);
            break;
        }
    }
    OptionsDialog dialog;
    dialog.show();
    return app.exec();
}
