// SPDX-License-Identifier: GPL-2.0-or-later
#include "searchindex.h"

#include <QList>

#include <windows.h>
#include <objbase.h>
#include <oledb.h>
#include <msdasc.h>
#include <searchapi.h>
#include <wrl/client.h>

#include <cstddef>
#include <string>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr int kMaxWords = 8;
constexpr int kMaxWordLength = 64;
constexpr LONG kQueryTimeoutSeconds = 2;

// Defined here because oledb.h only declares them, without a library that is sure to be linked.
constexpr GUID kDefaultDialect = {0xc8b521fb, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}}; // DBGUID_DEFAULT
constexpr GUID kRowsetProperties = {0xc8b522be, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}}; // DBPROPSET_ROWSET

struct ComScope {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    ComScope() = default;
    ComScope(const ComScope &) = delete;
    ComScope &operator=(const ComScope &) = delete;
    ~ComScope()
    {
        if (SUCCEEDED(result)) {
            CoUninitialize();
        }
    }
    bool isUsable() const
    {
        return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; // the thread already uses COM
    }
};

/// A string that COM allocated.
struct ComString {
    LPWSTR text = nullptr;

    ComString() = default;
    ComString(const ComString &) = delete;
    ComString &operator=(const ComString &) = delete;
    ~ComString()
    {
        CoTaskMemFree(text);
    }
};

struct Row {
    DBSTATUS status;
    DBLENGTH length;
    wchar_t url[4096];
};

/// Lets Windows write the query. Only the words come from the user; everything else is fixed.
bool buildQuery(const QStringList &words, ComString &connection, ComString &sql)
{
    ComPtr<ISearchManager> manager;
    ComPtr<ISearchCatalogManager> catalog;
    ComPtr<ISearchQueryHelper> helper;
    if (FAILED(CoCreateInstance(__uuidof(CSearchManager), nullptr, CLSCTX_SERVER, IID_PPV_ARGS(&manager)))
        || FAILED(manager->GetCatalog(L"SystemIndex", &catalog)) || FAILED(catalog->GetQueryHelper(&helper))) {
        return false;
    }
    const std::wstring text = words.join(QLatin1Char(' ')).toStdWString();
    // More rows than are shown, so that the best names can be picked from them.
    return SUCCEEDED(helper->put_QuerySyntax(SEARCH_NO_QUERY_SYNTAX)) && SUCCEEDED(helper->put_QueryTermExpansion(SEARCH_TERM_PREFIX_ALL))
        && SUCCEEDED(helper->put_QueryMaxResults(40)) && SUCCEEDED(helper->put_QueryContentProperties(L"System.ItemNameDisplay"))
        && SUCCEEDED(helper->put_QuerySelectColumns(L"System.ItemUrl"))
        && SUCCEEDED(helper->put_QueryWhereRestrictions(L"AND SCOPE='file:' AND System.ItemType <> 'Directory' AND System.ItemType <> '.lnk'"
                                                        L" AND System.ItemType <> '.url'"))
        && SUCCEEDED(helper->put_QuerySorting(L"System.Search.Rank DESC, System.DateModified DESC"))
        && SUCCEEDED(helper->get_ConnectionString(&connection.text)) && SUCCEEDED(helper->GenerateSQLFromUserQuery(text.c_str(), &sql.text))
        && connection.text && sql.text;
}

ComPtr<IRowset> runQuery(const ComString &connection, const ComString &sql)
{
    ComPtr<IDataInitialize> initialize;
    ComPtr<IDBInitialize> source;
    ComPtr<IDBCreateSession> sessions;
    ComPtr<IDBCreateCommand> session;
    ComPtr<ICommandText> command;
    if (FAILED(CoCreateInstance(__uuidof(MSDAINITIALIZE), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&initialize)))
        || FAILED(initialize->GetDataSource(nullptr,
                                            CLSCTX_INPROC_SERVER,
                                            connection.text,
                                            __uuidof(IDBInitialize),
                                            reinterpret_cast<IUnknown **>(source.GetAddressOf())))
        || FAILED(source->Initialize()) || FAILED(source.As(&sessions))
        || FAILED(sessions->CreateSession(nullptr, __uuidof(IDBCreateCommand), reinterpret_cast<IUnknown **>(session.GetAddressOf())))
        || FAILED(session->CreateCommand(nullptr, __uuidof(ICommandText), reinterpret_cast<IUnknown **>(command.GetAddressOf())))) {
        return {};
    }

    ComPtr<ICommandProperties> properties;
    if (SUCCEEDED(command.As(&properties))) {
        DBPROP timeout{};
        timeout.dwPropertyID = DBPROP_COMMANDTIMEOUT;
        timeout.dwOptions = DBPROPOPTIONS_OPTIONAL;
        timeout.vValue.vt = VT_I4;
        timeout.vValue.lVal = kQueryTimeoutSeconds;
        DBPROPSET set{};
        set.rgProperties = &timeout;
        set.cProperties = 1;
        set.guidPropertySet = kRowsetProperties;
        properties->SetProperties(1, &set); // a query without it is still fine
    }

    ComPtr<IRowset> rows;
    if (FAILED(command->SetCommandText(kDefaultDialect, sql.text))
        || FAILED(command->Execute(nullptr, __uuidof(IRowset), nullptr, nullptr, reinterpret_cast<IUnknown **>(rows.GetAddressOf())))) {
        return {};
    }
    return rows;
}

/// "file:C:/dir/a b.txt" -> "C:/dir/a b.txt". The index does not percent-encode. Empty for anything that is not on a drive
/// of this computer: asking a network drive whether a file exists can take very long.
QString localPath(const QString &url)
{
    const QLatin1String scheme("file:");
    if (!url.startsWith(scheme, Qt::CaseInsensitive)) {
        return {};
    }
    QString path = url.mid(scheme.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.startsWith(QLatin1String("///"))) {
        path.remove(0, 3);
    }
    if (path.size() < 4 || !path.at(0).isLetter() || path.at(1) != QLatin1Char(':') || path.at(2) != QLatin1Char('/')) {
        return {};
    }
    const wchar_t root[] = {static_cast<wchar_t>(path.at(0).unicode()), L':', L'\\', L'\0'};
    const UINT type = GetDriveTypeW(root);
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK ? path : QString();
}
} // namespace

QStringList SearchIndex::words(const QString &text)
{
    QStringList result;
    QString word;
    const auto flush = [&]() {
        if (!word.isEmpty() && result.size() < kMaxWords) {
            result.append(word.left(kMaxWordLength));
        }
        word.clear();
    };
    const auto characters = text.toUcs4();
    for (const char32_t character : characters) {
        if (QChar::isLetterOrNumber(character) || QChar::isMark(character)) {
            word += QString::fromUcs4(&character, 1);
        } else {
            flush();
        }
    }
    flush();
    return result;
}

bool SearchIndex::isAvailable()
{
    const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) {
        return false;
    }
    bool running = false;
    if (const SC_HANDLE service = OpenServiceW(manager, L"WSearch", SERVICE_QUERY_STATUS)) {
        SERVICE_STATUS status{};
        running = QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return running;
}

QStringList SearchIndex::findFiles(const QStringList &words, int limit, const std::function<bool()> &isWanted)
{
    ComScope com; // declared first: every COM object below has to be released before it
    ComString connection;
    ComString sql;
    if (words.isEmpty() || !com.isUsable() || !buildQuery(words, connection, sql) || !isWanted()) {
        return {};
    }
    const ComPtr<IRowset> rows = runQuery(connection, sql);
    ComPtr<IAccessor> accessors;
    if (!rows || FAILED(rows.As(&accessors))) {
        return {};
    }

    DBBINDING binding{};
    binding.iOrdinal = 1; // System.ItemUrl
    binding.obValue = offsetof(Row, url);
    binding.obLength = offsetof(Row, length);
    binding.obStatus = offsetof(Row, status);
    binding.dwPart = DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS;
    binding.dwMemOwner = DBMEMOWNER_CLIENTOWNED;
    binding.eParamIO = DBPARAMIO_NOTPARAM;
    binding.cbMaxLen = sizeof(Row::url);
    binding.wType = DBTYPE_WSTR;
    HACCESSOR accessor = 0;
    if (FAILED(accessors->CreateAccessor(DBACCESSOR_ROWDATA, 1, &binding, sizeof(Row), &accessor, nullptr))) {
        return {};
    }

    QStringList paths;
    while (paths.size() < limit && isWanted()) {
        HROW handle = 0;
        HROW *handles = &handle;
        DBCOUNTITEM count = 0;
        if (FAILED(rows->GetNextRows(DB_NULL_HCHAPTER, 0, 1, &count, &handles)) || count == 0) {
            break; // the end, or the timeout
        }
        Row row{};
        // A URL that was cut off has another status, and is left out.
        if (SUCCEEDED(rows->GetData(handle, accessor, &row)) && row.status == DBSTATUS_S_OK) {
            const QString path = localPath(QString::fromWCharArray(row.url));
            if (!path.isEmpty() && !paths.contains(path, Qt::CaseInsensitive)) {
                paths.append(path);
            }
        }
        rows->ReleaseRows(1, &handle, nullptr, nullptr, nullptr);
    }
    accessors->ReleaseAccessor(accessor, nullptr);
    return paths;
}
