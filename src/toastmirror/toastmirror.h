// SPDX-License-Identifier: GPL-2.0-or-later
// The idea and the handling of clicks follow tools/toast-mirror.ps1 of the MKKrisz plasma-windows fork (LGPL-2.1-only
// OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL), rewritten in C++.
//
// Privacy: the text of a notification is only kept in memory until it was handed to Plasma. It is never logged and
// never written to a file, and neither are the names of the programs. Keep it that way.
#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

/// One notification on its way from Windows to Plasma
struct ToastData {
    quint32 id = 0; // of Windows
    QString appId;
    QString appName;
    QString title;
    QString body; // with markup characters escaped
    QImage logo;
};

class ToastMirror : public QObject
{
    Q_OBJECT

public:
    explicit ToastMirror(QObject *parent = nullptr);
    ~ToastMirror() override;

    /// For --status: a kfenetre::ToastStatus. Only counts the notifications.
    static unsigned long accessStatus();

private Q_SLOTS:
    void onActionInvoked(uint plasmaId, const QString &action);
    void onNotificationClosed(uint plasmaId, uint reason);

private:
    struct Shown {
        uint plasmaId = 0; // 0 until Plasma has answered
        QString appId;
        bool gone = false; // removed from Windows before Plasma has answered
    };

    // main thread
    void requestAccess();
    void setServerPresent(bool present);
    void show(const QList<ToastData> &toasts);
    void withdraw(const QList<quint32> &ids);
    void withdrawAll();
    void closeInPlasma(uint plasmaId);
    void showNoAccess();
    quint32 windowsId(uint plasmaId) const; // 0: not ours
    void removeFromWindows(quint32 id);

    // worker thread
    void workerLoop();
    void wake();

    QHash<quint32, Shown> m_shown; // by the id of Windows
    bool m_noAccessPending = false;

    std::thread m_worker;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::vector<quint32> m_toRemove; // guarded by m_lock
    bool m_changed = false; // guarded by m_lock
    bool m_quit = false; // guarded by m_lock
    std::atomic_bool m_serverPresent = false;
};
