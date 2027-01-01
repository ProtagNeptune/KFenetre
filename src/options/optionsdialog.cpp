// SPDX-License-Identifier: GPL-2.0-or-later
#include "optionsdialog.h"

#include "sessionconfig_win.h"
#include "toastconfig_win.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QRadioButton>
#include <QStyle>
#include <QVBoxLayout>

#include <windows.h>

namespace
{
/// kfenetre-session holds this mutex while it runs.
bool sessionRunning()
{
    const HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\KFenetreSession");
    if (h) {
        CloseHandle(h);
    }
    return h != nullptr;
}

QString program(const char *name)
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QLatin1String(name));
}
} // namespace

OptionsDialog::OptionsDialog()
    : m_hidden(new QRadioButton(i18nc("setup", "Hidden Mode (replaces the Windows taskbar)"), this))
    , m_hybrid(new QRadioButton(i18nc("setup", "Hybrid Mode (next to the Windows taskbar)"), this))
    , m_autostart(new QCheckBox(i18nc("setup", "Start KFenetre when I sign in"), this))
    , m_notifications(new QCheckBox(i18nc("options", "Show Windows notifications in Plasma"), this))
    , m_theme(new QCheckBox(i18nc("options", "Use the same theme in Windows and Plasma"), this))
    , m_windowManager(new QCheckBox(i18nc("options", "Tile windows and use the KDE window shortcuts"), this))
    , m_wobbly(new QCheckBox(i18nc("options", "Wobbly Windows"), this))
{
    setWindowTitle(i18nc("setup", "KFenetre (Options)"));
    QIcon icon;
    for (const int px : {16, 32, 64, 256}) {
        icon.addFile(QStringLiteral(":/kfenetre/icons/kfenetre-options-%1.png").arg(px));
    }
    setWindowIcon(icon);
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    const bool hybrid = kfenetre::SessionConfig::hybrid();
    m_hybrid->setChecked(hybrid);
    m_hidden->setChecked(!hybrid);
    m_notifications->setChecked(kfenetre::ToastConfig::read().enabled);

    m_notifications->setToolTip(i18nc("options", "Windows also shows them itself. You can turn that off in the Windows settings."));

    m_themeBefore = kfenetre::SessionConfig::followsWindowsTheme();
    m_theme->setChecked(m_themeBefore);
    m_theme->setToolTip(i18nc("options", "Light or dark mode and the accent color stay the same, whether you change them in Windows or in Plasma."));

    m_windowManager->setChecked(kfenetre::SessionConfig::windowManager());
    m_windowManager->setToolTip(i18nc("options", "Windows+arrow keys put a window in a half or a quarter of the screen. Windows+T opens the tile editor. Hold Shift while you drag a window to put it in a tile."));
    m_windowManager->setVisible(QFile::exists(program("kfenetre-wm.exe")));

    m_wobbly->setChecked(kfenetre::SessionConfig::wobblyWindows() > 0);
    m_wobbly->setToolTip(i18nc("options", "Deform windows while they are moving"));
    m_wobbly->setVisible(QFile::exists(program("kfenetre-wm.exe")));
    m_wobbly->setEnabled(m_windowManager->isChecked()); // kfenetre-wm does both
    connect(m_windowManager, &QCheckBox::toggled, m_wobbly, &QCheckBox::setEnabled);

    // PowerShell needs a moment: the box can be used once the answer is there
    m_autostart->setEnabled(false);
    autostart(QStringLiteral("Status"), [this](int code, const QString &output) {
        m_autostartKnown = code == 0;
        m_autostartBefore = output.startsWith(QLatin1String("on"));
        m_autostart->setChecked(m_autostartBefore);
        m_autostart->setEnabled(m_autostartKnown && !m_saving);
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &OptionsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &OptionsDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->addWidget(m_hidden);
    layout->addWidget(m_hybrid);
    layout->addSpacing(12);
    layout->addWidget(m_autostart);
    layout->addWidget(m_notifications);
    layout->addWidget(m_theme);
    layout->addWidget(m_windowManager);
    auto *below = new QHBoxLayout; // in line with the text above it
    below->addSpacing(style()->pixelMetric(QStyle::PM_IndicatorWidth) + style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing));
    below->addWidget(m_wobbly);
    below->addStretch();
    layout->addLayout(below);
    layout->addSpacing(12);
    layout->addWidget(buttons);
}

void OptionsDialog::run(const QString &program, const QStringList &arguments, const std::function<void(int, const QString &)> &done)
{
    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) {
        a->flags |= CREATE_NO_WINDOW;
    });
    connect(process, &QProcess::finished, this, [process, done](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        done(status == QProcess::NormalExit ? code : -1, QString::fromLocal8Bit(process->readAll()).trimmed());
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) { // the other errors also end with finished()
            process->deleteLater();
            done(-1, process->errorString());
        }
    });
    process->start(program, arguments);
}

void OptionsDialog::autostart(const QString &action, const std::function<void(int, const QString &)> &done)
{
    const QString script = QDir::toNativeSeparators(QDir::cleanPath(program("../../tools/autostart.ps1")));
    run(qEnvironmentVariable("SystemRoot") + QStringLiteral("\\System32\\WindowsPowerShell\\v1.0\\powershell.exe"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-File"), script, QStringLiteral("-Action"), action},
        done);
}

void OptionsDialog::accept()
{
    if (m_saving) {
        return;
    }
    setSaving(true);
    if (m_hybrid->isChecked() != kfenetre::SessionConfig::hybrid()) {
        if (!kfenetre::SessionConfig::setHybrid(m_hybrid->isChecked())) {
            setSaving(false);
            QMessageBox::warning(this, windowTitle(), i18nc("options", "The settings could not be saved."));
            return;
        }
        m_modeChanged = true;
    }
    // Compared with what this window showed: Plasma may have turned the option off meanwhile
    if (m_theme->isChecked() != m_themeBefore) {
        if (!kfenetre::SessionConfig::setFollowTheme(m_theme->isChecked())) {
            setSaving(false);
            QMessageBox::warning(this, windowTitle(), i18nc("options", "The settings could not be saved."));
            return;
        }
        m_themeBefore = m_theme->isChecked();
        PostMessageW(HWND_BROADCAST, kfenetre::SessionConfig::followThemeMessage(), 0, 0); // a running Plasma changes at once
    }
    if (!saveWindowManager()) {
        setSaving(false);
        QMessageBox::warning(this, windowTitle(), i18nc("options", "The settings could not be saved."));
        return;
    }
    const bool notifications = m_notifications->isChecked();
    if (notifications == kfenetre::ToastConfig::read().enabled) {
        saveAutostart();
        return;
    }
    run(program("kfenetre-ctl.exe"), {QStringLiteral("notifications"), notifications ? QStringLiteral("on") : QStringLiteral("off")},
        [this](int code, const QString &output) {
            if (code != 0) {
                setSaving(false);
                QMessageBox box(QMessageBox::Warning, windowTitle(), i18nc("options", "The settings could not be saved."), QMessageBox::Ok, this);
                box.setInformativeText(output);
                box.exec();
                return;
            }
            saveAutostart();
        });
}

bool OptionsDialog::saveWindowManager()
{
    using kfenetre::SessionConfig;
    const bool tile = m_windowManager->isChecked();
    const bool wobble = m_wobbly->isChecked();
    const bool otherTile = tile != SessionConfig::windowManager();
    const bool otherWobble = wobble != (SessionConfig::wobblyWindows() > 0);
    if ((otherTile && !SessionConfig::setWindowManager(tile)) || (otherWobble && !SessionConfig::setWobblyWindows(wobble ? 1 : 0))) {
        return false;
    }
    if (otherTile || otherWobble) {
        PostMessageW(HWND_BROADCAST, SessionConfig::windowManagerMessage(), 0, 0); // starts, changes or ends kfenetre-wm
    }
    return true;
}

void OptionsDialog::reject()
{
    if (!m_saving) { // closing now would stop the script halfway
        QDialog::reject();
    }
}

void OptionsDialog::setSaving(bool saving)
{
    m_saving = saving;
    m_hidden->setEnabled(!saving);
    m_hybrid->setEnabled(!saving);
    m_autostart->setEnabled(!saving && m_autostartKnown);
    m_notifications->setEnabled(!saving);
    m_theme->setEnabled(!saving);
    m_windowManager->setEnabled(!saving);
    m_wobbly->setEnabled(!saving && m_windowManager->isChecked());
}

void OptionsDialog::saveAutostart()
{
    if (!m_autostartKnown || m_autostart->isChecked() == m_autostartBefore) {
        offerRestart();
        return;
    }
    autostart(m_autostart->isChecked() ? QStringLiteral("On") : QStringLiteral("Off"), [this](int code, const QString &output) {
        if (code != 0) {
            setSaving(false);
            QMessageBox box(QMessageBox::Warning, windowTitle(), i18nc("options", "The settings could not be saved."), QMessageBox::Ok, this);
            box.setInformativeText(output);
            box.exec();
            return;
        }
        offerRestart();
    });
}

void OptionsDialog::offerRestart()
{
    if (m_modeChanged && sessionRunning()
        && QMessageBox::question(this, windowTitle(), i18nc("options", "The mode changes when Plasma starts again. Restart Plasma now?")) == QMessageBox::Yes) {
        restartPlasma();
        return;
    }
    QDialog::accept();
}

void OptionsDialog::restartPlasma()
{
    run(program("kfenetre-ctl.exe"), {QStringLiteral("stop")}, [this](int code, const QString &output) {
        if (code != 0 || !QProcess::startDetached(program("kfenetre-session.exe"), {})) {
            QMessageBox box(QMessageBox::Warning, windowTitle(), i18nc("options", "Plasma could not be restarted."), QMessageBox::Ok, this);
            if (code != 0) {
                box.setInformativeText(output);
            }
            box.exec();
        }
        QDialog::accept();
    });
}
