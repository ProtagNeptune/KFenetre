// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDialog>
#include <QStringList>

#include <functional>

class QCheckBox;
class QRadioButton;

class OptionsDialog : public QDialog
{
    Q_OBJECT

public:
    OptionsDialog();

    void accept() override;
    void reject() override;

private:
    /// Runs a program of this installation without a window. `done` gets its exit code (-1 if it did not start) and its output.
    void run(const QString &program, const QStringList &arguments, const std::function<void(int, const QString &)> &done);
    /// tools\autostart.ps1
    void autostart(const QString &action, const std::function<void(int, const QString &)> &done);
    void setSaving(bool saving);
    bool saveWindowManager();
    void saveAutostart();
    void offerRestart();
    void restartPlasma();

    QRadioButton *const m_hidden;
    QRadioButton *const m_hybrid;
    QCheckBox *const m_autostart;
    QCheckBox *const m_notifications;
    QCheckBox *const m_theme;
    QCheckBox *const m_windowManager;
    QCheckBox *const m_wobbly;
    bool m_autostartBefore = false;
    bool m_themeBefore = false;
    bool m_autostartKnown = false;
    bool m_modeChanged = false;
    bool m_saving = false;
};
