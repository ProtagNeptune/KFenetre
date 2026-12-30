/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QObject>
#include <QString>
#include <QThread>

#include <utility>

/*
 * Runs a worker object on its own thread, so that slow Windows calls never block plasmashell's GUI thread.
 *
 * Worker needs a public start() that is called first, on the worker thread. Its destructor also runs there.
 */
template<typename Worker>
class BackendThread
{
public:
    explicit BackendThread(const QString &name)
        : m_thread(new QThread)
        , m_worker(new Worker)
    {
        m_thread->setObjectName(name);
        m_worker->moveToThread(m_thread);
        QObject::connect(m_thread, &QThread::started, m_worker, &Worker::start);
        QObject::connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    }

    ~BackendThread()
    {
        m_thread->quit();
        // A driver call can hang (DDC/CI, Bluetooth). Destroying a running QThread would abort plasmashell, so in that
        // case the thread is left alone; its signals no longer reach the widget once that is destroyed.
        if (m_thread->wait(3000)) {
            delete m_thread;
        }
    }

    BackendThread(const BackendThread &) = delete;
    BackendThread &operator=(const BackendThread &) = delete;

    void start()
    {
        m_thread->start(QThread::LowPriority);
    }

    Worker *worker() const
    {
        return m_worker;
    }

    // Runs function(worker) on the worker thread.
    template<typename Function>
    void post(Function function)
    {
        Worker *worker = m_worker;
        QMetaObject::invokeMethod(
            worker,
            [worker, function = std::move(function)]() {
                function(worker);
            },
            Qt::QueuedConnection);
    }

private:
    QThread *m_thread;
    Worker *m_worker;
};
