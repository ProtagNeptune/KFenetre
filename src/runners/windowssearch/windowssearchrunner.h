// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <KRunner/AbstractRunner>
#include <KRunner/Action>

/// Finds the user's files by name in the index of Windows Search.
class WindowsSearchRunner : public KRunner::AbstractRunner
{
    Q_OBJECT

public:
    WindowsSearchRunner(QObject *parent, const KPluginMetaData &metaData);

    void match(KRunner::RunnerContext &context) override;
    void run(const KRunner::RunnerContext &context, const KRunner::QueryMatch &match) override;

private:
    const KRunner::Actions m_actions;
};
