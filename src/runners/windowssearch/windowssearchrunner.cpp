// SPDX-License-Identifier: GPL-2.0-or-later
#include "windowssearchrunner.h"

#include "searchindex.h"

#include <QAction>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QSet>
#include <QThread>
#include <QUrl>

#include <KIO/OpenFileManagerWindowJob>
#include <KLocalizedString>
#include <KPluginFactory>
#include <KRunner/QueryMatch>
#include <KRunner/RunnerContext>

#include <algorithm>
#include <string>
#include <utility>

#include <windows.h>
#include <shlwapi.h>

K_PLUGIN_CLASS_WITH_JSON(WindowsSearchRunner, "plasma-runner-windowssearch.json")

namespace
{
constexpr int kMinLetters = 3;
constexpr int kMaxResults = 10;
constexpr int kMaxCandidates = 40;

/// Programs, scripts, installers, shortcuts and everything else that Windows itself calls dangerous. A search result of
/// such a type is shown, but choosing it only opens its folder.
bool canRunCode(const QString &path)
{
    QString name = path.section(QLatin1Char('/'), -1);
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) {
        name.chop(1); // Windows ignores them
    }
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot < 0) {
        return false; // Windows asks which program to use
    }
    const QString suffix = name.mid(dot + 1).toLower();
    static const QSet<QString> suffixes = [] {
        const QString list = QStringLiteral(
            "ahk appinstaller application appref-ms appx appxbundle au3 bat bash chm cmd com cpl desktop diagcab dll exe gadget hta inf ins isp jar jnlp "
            "js jse library-ms lnk mde mjs msc msi msix msixbundle msp mst pif pl ps1 ps1xml ps2 psc1 psd1 psm1 py pyc pyw pyz pyzw rb rdp reg scf scr sct "
            "search-ms searchconnector-ms settingcontent-ms sh shb sys theme themepack url vb vbe vbs vsix website wsc wsf wsh xbap xll");
        const QStringList entries = list.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        return QSet<QString>(entries.cbegin(), entries.cend());
    }();
    if (suffixes.contains(suffix)) {
        return true;
    }
    const std::wstring extension = (QLatin1Char('.') + suffix).toStdWString();
    if (AssocIsDangerous(extension.c_str())) {
        return true;
    }
    // Types that this user's command line runs
    const QStringList commandTypes = qEnvironmentVariable("PATHEXT").toLower().split(QLatin1Char(';'), Qt::SkipEmptyParts);
    return commandTypes.contains(QLatin1Char('.') + suffix);
}

/// 2: the file has exactly this name, with or without its extension. 1: the name starts with the text. 0: the rest.
int nameScore(const QString &path, const QString &text)
{
    const QFileInfo info(path);
    if (info.fileName().compare(text, Qt::CaseInsensitive) == 0 || info.completeBaseName().compare(text, Qt::CaseInsensitive) == 0) {
        return 2;
    }
    return info.fileName().startsWith(text, Qt::CaseInsensitive) ? 1 : 0;
}
} // namespace

WindowsSearchRunner::WindowsSearchRunner(QObject *parent, const KPluginMetaData &metaData)
    : KRunner::AbstractRunner(parent, metaData)
    , m_actions({KRunner::Action(QStringLiteral("open-folder"), QStringLiteral("document-open-folder"), i18n("Open Containing Folder"))})
{
    setMinLetterCount(kMinLetters);
    // Kicker only offers the actions of a match if its runner owns a QAction (RunnerMatchesModel, HasActionListRole).
    new QAction(this);
}

void WindowsSearchRunner::match(KRunner::RunnerContext &context)
{
    const QString text = context.query().trimmed();
    const QStringList words = SearchIndex::words(text);
    if (words.join(QString()).size() < kMinLetters) {
        return;
    }
    // Every letter starts a new search: wait a moment and skip those that are already out of date.
    QThread::msleep(100);
    const auto isWanted = [&context]() {
        return context.isValid();
    };
    if (!isWanted() || !SearchIndex::isAvailable()) {
        return;
    }

    QStringList paths = SearchIndex::findFiles(words, kMaxCandidates, isWanted);
    std::stable_sort(paths.begin(), paths.end(), [&text](const QString &left, const QString &right) {
        return nameScore(left, text) > nameScore(right, text);
    });

    const QMimeDatabase mimeTypes;
    QList<KRunner::QueryMatch> matches;
    for (const QString &path : std::as_const(paths)) {
        if (matches.size() == kMaxResults || !isWanted()) {
            break;
        }
        const QFileInfo info(path);
        if (!info.isFile()) {
            continue; // deleted since it was indexed
        }
        const QUrl url = QUrl::fromLocalFile(path);
        KRunner::QueryMatch match(this);
        match.setId(url.toString());
        match.setUrls({url});
        match.setText(info.fileName());
        match.setSubtext(QDir::toNativeSeparators(info.path()));
        // By name only: reading the file would download it if it is only in the cloud (OneDrive).
        match.setIconName(mimeTypes.mimeTypeForFile(path, QMimeDatabase::MatchExtension).iconName());
        match.setActions(m_actions);
        // Below applications and settings, unless the file has exactly this name.
        match.setCategoryRelevance(nameScore(path, text) == 2 ? KRunner::QueryMatch::CategoryRelevance::Moderate
                                                              : KRunner::QueryMatch::CategoryRelevance::Low);
        match.setRelevance(0.75 - 0.05 * double(matches.size()));
        matches.append(match);
    }
    context.addMatches(matches);
}

void WindowsSearchRunner::run(const KRunner::RunnerContext &context, const KRunner::QueryMatch &match)
{
    context.ignoreCurrentMatchForHistory(); // do not save what was typed
    const QList<QUrl> urls = match.urls();
    if (urls.isEmpty()) {
        return;
    }
    const QUrl url = urls.constFirst();
    if (match.selectedAction() || canRunCode(url.toLocalFile())) {
        KIO::highlightInFileManager({url});
        return;
    }
    // Opens it with the program that Windows has for this type.
    QDesktopServices::openUrl(url);
}

#include "windowssearchrunner.moc"

#include "moc_windowssearchrunner.cpp"
