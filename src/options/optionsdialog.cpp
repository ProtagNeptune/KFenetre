// SPDX-License-Identifier: GPL-2.0-or-later
#include "optionsdialog.h"

#include "sessionconfig_win.h"
#include "toastconfig_win.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QRadioButton>
#include <QTimer>
#include <QVBoxLayout>

#include <windows.h>

#include <memory>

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

    // PowerShell needs a moment: the box can be used once the answer is there
    m_autostart->setEnabled(false);
    autostart(QStringLiteral("Status"), [this](int code, const QString &output) {
        m_autostartKnown = code == 0;
        m_autostartBefore = output.startsWith(QLatin1String("on"));
        m_autostart->setChecked(m_autostartBefore);
        m_autostart->setEnabled(m_autostartKnown);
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
    connect(process, &QProcess::finished, this, [process, done](int code) {
        process->deleteLater();
        done(code, QString::fromLocal8Bit(process->readAll()).trimmed());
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
        {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-File"), script, QStringLiteral("-Action"), action},
        done);
}

void OptionsDialog::accept()
{
    if (m_saving) {
        return;
    }
    m_saving = true;
    m_modeChanged = m_hybrid->isChecked() != kfenetre::SessionConfig::hybrid();
    if (m_modeChanged && !kfenetre::SessionConfig::setHybrid(m_hybrid->isChecked())) {
        QMessageBox::warning(this, windowTitle(), i18nc("options", "The settings could not be saved."));
        m_saving = false;
        return;
    }
    const bool notifications = m_notifications->isChecked();
    if (notifications == kfenetre::ToastConfig::read().enabled) {
        saveAutostart();
        return;
    }
    // It also starts or stops the program that shows them. Turning it off takes a few seconds, so this does not wait.
    auto config = kfenetre::ToastConfig::read();
    config.enabled = notifications;
    config.write();
    QProcess control;
    control.setProgram(program("kfenetre-ctl.exe"));
    control.setArguments({QStringLiteral("notifications"), notifications ? QStringLiteral("on") : QStringLiteral("off")});
    control.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) {
        a->flags |= CREATE_NO_WINDOW;
    });
    control.startDetached();
    saveAutostart();
}

void OptionsDialog::reject()
{
    if (!m_saving) { // closing now would stop the script halfway
        QDialog::reject();
    }
}

void OptionsDialog::saveAutostart()
{
    if (!m_autostartKnown || m_autostart->isChecked() == m_autostartBefore) {
        offerRestart();
        return;
    }
    autostart(m_autostart->isChecked() ? QStringLiteral("On") : QStringLiteral("Off"), [this](int code, const QString &output) {
        if (code != 0) {
            QMessageBox box(QMessageBox::Warning, windowTitle(), i18nc("options", "The settings could not be saved."), QMessageBox::Ok, this);
            box.setInformativeText(output);
            box.exec();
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
    // Apps that were opened from Plasma stay open, and so does this program
    run(program("kfenetre-ctl.exe"), {QStringLiteral("restore")}, [this](int, const QString &) {
        auto *timer = new QTimer(this);
        auto tries = std::make_shared<int>(0);
        connect(timer, &QTimer::timeout, this, [this, timer, tries] {
            if (sessionRunning() && ++*tries < 60) {
                return;
            }
            timer->stop();
            QProcess::startDetached(program("kfenetre-session.exe"), {});
            QDialog::accept();
        });
        timer->start(250);
    });
}
