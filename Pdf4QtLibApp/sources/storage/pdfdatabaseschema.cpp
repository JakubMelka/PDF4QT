// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfdatabaseschema.h"
#include "pdfdatabase.h"

#include <QCoreApplication>

#include <sqlite3.h>

#include <iterator>

namespace pdf
{

/// Time of a change in milliseconds since the epoch, computed by SQLite
#define PDF4QT_SQL_NOW_MS "CAST((julianday('now') - 2440587.5) * 86400000.0 AS INTEGER)"

std::vector<PDFDatabaseMigration> PDFDatabaseSchema::getMigrations()
{
    // Rules of the migrations (owner decision O19): a released
    // migration is never changed, a column is never renamed or dropped, a new column
    // has a default value, SQL always names its columns. A new migration is appended
    // here; the file of a new schema version is created from a copy of the older file.
    std::vector<PDFDatabaseMigration> migrations;

    PDFDatabaseMigration version1;
    version1.version = 1;
    version1.sql = createVersion1();
    migrations.push_back(std::move(version1));

    PDFDatabaseMigration version2;
    version2.version = 2;
    version2.sql = createVersion2();
    migrations.push_back(std::move(version2));

    PDFDatabaseMigration version3;
    version3.version = 3;
    version3.sql = createVersion3();
    migrations.push_back(std::move(version3));

    PDFDatabaseMigration version4;
    version4.version = 4;
    version4.sql = createVersion4();
    migrations.push_back(std::move(version4));

    PDFDatabaseMigration version5;
    version5.version = 5;
    version5.sql = createVersion5();
    migrations.push_back(std::move(version5));

    PDFDatabaseMigration version6;
    version6.version = 6;
    version6.sql = createVersion6();
    migrations.push_back(std::move(version6));

    return migrations;
}

int PDFDatabaseSchema::getCurrentVersion()
{
    return getVersion(getMigrations());
}

int PDFDatabaseSchema::getVersion(const std::vector<PDFDatabaseMigration>& migrations)
{
    int version = 0;
    for (const PDFDatabaseMigration& migration : migrations)
    {
        version = qMax(version, migration.version);
    }
    return version;
}

bool PDFDatabaseSchema::isValid(const std::vector<PDFDatabaseMigration>& migrations)
{
    for (size_t i = 0; i < migrations.size(); ++i)
    {
        if (migrations[i].version != int(i + 1) || migrations[i].sql.isEmpty())
        {
            return false;
        }
    }
    return true;
}

std::vector<PDFDatabaseTableInfo> PDFDatabaseSchema::getTables()
{
    // Every version with new tables (a migration, which adds a table, adds its version here)
    std::vector<PDFDatabaseTableInfo> result;
    for (const int version : { 1, 2, 3, 4, 5, 6 })
    {
        std::vector<PDFDatabaseTableInfo> tables = getTables(version);
        result.insert(result.end(), std::make_move_iterator(tables.begin()), std::make_move_iterator(tables.end()));
    }
    return result;
}

std::vector<PDFDatabaseTableInfo> PDFDatabaseSchema::getTables(int version)
{
    // The tables of each migration with the triggers of the change log, in the order of their
    // creation; the migration of a version creates the triggers of its own tables only (a
    // released migration never changes: its SQL comes from its own list)
    static const char* const tables2[][2] =
    {
        { "recent_assembly", "%1.path" },
    };

    if (version == 2)
    {
        std::vector<PDFDatabaseTableInfo> result;
        for (const auto& table : tables2)
        {
            PDFDatabaseTableInfo info;
            info.name = QString::fromLatin1(table[0]);
            info.keyExpression = QString::fromLatin1(table[1]);
            result.push_back(std::move(info));
        }
        return result;
    }

    if (version == 3)
    {
        PDFDatabaseTableInfo info;
        info.name = QStringLiteral("certificate_cache");
        info.keyExpression = QStringLiteral("%1.path");
        return { info };
    }

    static const char* const tables4[][2] =
    {
        { "measure_scale_preset", "CAST(%1.id AS TEXT)" },
        { "measure_scale_state", "CAST(%1.id AS TEXT)" },
        { "measure_document_scale", "%1.path" },
    };

    if (version == 4)
    {
        std::vector<PDFDatabaseTableInfo> result;
        for (const auto& table : tables4)
        {
            PDFDatabaseTableInfo info;
            info.name = QString::fromLatin1(table[0]);
            info.keyExpression = QString::fromLatin1(table[1]);
            result.push_back(std::move(info));
        }
        return result;
    }

    if (version == 5)
    {
        // The key of a change is the scope: an instance learns which family of values changed
        PDFDatabaseTableInfo info;
        info.name = QStringLiteral("ocr_value");
        info.keyExpression = QStringLiteral("%1.scope");
        return { info };
    }

    if (version == 6)
    {
        // session_document has no triggers: a running window stores its documents and pages continuously,
        // that is no notification (a change of the offered sessions is a change of the table session)
        PDFDatabaseTableInfo info;
        info.name = QStringLiteral("session");
        info.keyExpression = QStringLiteral("CAST(%1.id AS TEXT)");
        return { info };
    }

    if (version != 1)
    {
        return std::vector<PDFDatabaseTableInfo>();
    }

    static const char* const tables[][2] =
    {
        { "setting", "%1.key" },
        { "recent_file", "%1.path" },
        { "recent_folder", "%1.path" },
        { "pinned_location", "CAST(%1.id AS TEXT)" },
        { "workspace", "CAST(%1.id AS TEXT)" },
        { "workspace_document", "CAST(%1.workspace_id AS TEXT)" },
        { "tool_pin", "%1.tool_id" },
        { "tool_usage", "%1.tool_id" },
        { "tool_collection", "CAST(%1.id AS TEXT)" },
        { "tool_collection_item", "CAST(%1.collection_id AS TEXT)" },
        { "tool_pair", "%1.from_tool" },
        { "tool_parameter", "%1.tool_id" },
        { "shortcut", "%1.command_id" },
        { "annotation_style", "%1.style_id" },
        { "bookmark", "%1.file_path" },
        { "trusted_certificate", "CAST(%1.id AS TEXT)" },
        { "mcp_server", "CAST(%1.id AS TEXT)" },
        { "mcp_client", "%1.session" },
        { "mcp_activity", "CAST(%1.id AS TEXT)" },
        { "mcp_request", "CAST(%1.id AS TEXT)" },
    };

    std::vector<PDFDatabaseTableInfo> result;
    for (const auto& table : tables)
    {
        PDFDatabaseTableInfo info;
        info.name = QString::fromLatin1(table[0]);
        info.keyExpression = QString::fromLatin1(table[1]);
        result.push_back(std::move(info));
    }
    return result;
}

QByteArray PDFDatabaseSchema::createTriggers(const PDFDatabaseTableInfo& table, const char* updateColumns)
{
    // Every change of a row writes a row of the change log in the same transaction,
    // so no write can forget to notify the other instances
    const QByteArray name = table.name.toLatin1();
    const QByteArray newKey = table.keyExpression.arg(QLatin1String("NEW")).toLatin1();
    const QByteArray oldKey = table.keyExpression.arg(QLatin1String("OLD")).toLatin1();
    const QByteArray insertPrefix = "INSERT INTO change_log(topic, key, time) VALUES ('" + name + "', ";
    const QByteArray now = PDF4QT_SQL_NOW_MS;

    QByteArray sql;
    sql += "CREATE TRIGGER " + name + "_log_insert AFTER INSERT ON " + name + " BEGIN " +
           insertPrefix + newKey + ", " + now + "); END;\n";

    const QByteArray updateOf = updateColumns ? QByteArray(" OF ") + updateColumns : QByteArray();
    sql += "CREATE TRIGGER " + name + "_log_update AFTER UPDATE" + updateOf + " ON " + name + " BEGIN " +
           insertPrefix + newKey + ", " + now + "); " +
           "INSERT INTO change_log(topic, key, time) SELECT '" + name + "', " + oldKey + ", " + now +
           " WHERE (" + oldKey + ") IS NOT (" + newKey + "); END;\n";

    sql += "CREATE TRIGGER " + name + "_log_delete AFTER DELETE ON " + name + " BEGIN " +
           insertPrefix + oldKey + ", " + now + "); END;\n";

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion1()
{
    // Schema of the first release (the development versions 1-4
    // were squashed into it, owner decision O19). Times are milliseconds since the
    // epoch (UTC).
    //
    // recent_file.thumbnail_state: state of the thumbnail (PDFRecentThumbnailState) -
    // the thumbnailer records also a document, which has no thumbnail (password
    // protected, damaged, too large, no pages) together with thumbnail_mtime, so it
    // does not try the same file again until the file changes (no retry loop).
    //
    // storage_maintenance: internal state of the storage - time of the last full
    // integrity check and the damage reported by an instance (PDFDatabase::reportError).
    //
    // thumbnail_rendering: crash-loop guard of the thumbnailer (PDFAppThumbnailer) - a
    // marker is written before a document is read and rendered and removed after it;
    // a marker left by a process, which has ended (a document crashing the renderer),
    // makes the file Failed until it changes.
    //
    // The last two tables have no triggers: their writes are no changes of the data
    // shown by the pages, they wake no other instance and Restore defaults never
    // deletes them.
    QByteArray sql = R"SQL(
CREATE TABLE change_log(
    seq INTEGER PRIMARY KEY AUTOINCREMENT,
    topic TEXT NOT NULL,
    key TEXT,
    time INTEGER NOT NULL);

CREATE TABLE setting(
    key TEXT PRIMARY KEY NOT NULL,
    value,
    modified INTEGER NOT NULL);

CREATE TABLE recent_file(
    id INTEGER PRIMARY KEY,
    path TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    folder TEXT NOT NULL,
    last_opened INTEGER NOT NULL,
    open_count INTEGER NOT NULL DEFAULT 1,
    pinned INTEGER NOT NULL DEFAULT 0,
    pin_order INTEGER,
    page_count INTEGER,
    file_size INTEGER,
    file_mtime INTEGER,
    last_page INTEGER,
    reached_end INTEGER NOT NULL DEFAULT 0,
    view_state TEXT,
    locked INTEGER NOT NULL DEFAULT 0,
    thumbnail BLOB,
    thumbnail_mtime INTEGER,
    thumbnail_state INTEGER NOT NULL DEFAULT 0);
CREATE INDEX recent_file_last_opened ON recent_file(last_opened);

CREATE TABLE recent_folder(
    path TEXT PRIMARY KEY NOT NULL,
    last_used INTEGER NOT NULL,
    kind INTEGER NOT NULL DEFAULT 0);

CREATE TABLE pinned_location(
    id INTEGER PRIMARY KEY,
    path TEXT NOT NULL,
    name TEXT NOT NULL,
    kind INTEGER NOT NULL DEFAULT 0,
    position INTEGER NOT NULL DEFAULT 0);

CREATE TABLE workspace(
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    created INTEGER NOT NULL,
    opened INTEGER,
    saved INTEGER,
    is_last_session INTEGER NOT NULL DEFAULT 0);
CREATE UNIQUE INDEX workspace_name ON workspace(name COLLATE NOCASE) WHERE is_last_session = 0;

CREATE TABLE workspace_document(
    workspace_id INTEGER NOT NULL REFERENCES workspace(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    path TEXT NOT NULL,
    page INTEGER,
    PRIMARY KEY(workspace_id, position));

CREATE TABLE tool_pin(
    tool_id TEXT PRIMARY KEY NOT NULL,
    position INTEGER NOT NULL DEFAULT 0,
    pinned INTEGER NOT NULL);

CREATE TABLE tool_usage(
    tool_id TEXT PRIMARY KEY NOT NULL,
    last_used INTEGER NOT NULL,
    count INTEGER NOT NULL DEFAULT 0);

CREATE TABLE tool_collection(
    id INTEGER PRIMARY KEY,
    builtin_id TEXT UNIQUE,
    name TEXT NOT NULL,
    icon TEXT,
    modified INTEGER NOT NULL);

CREATE TABLE tool_collection_item(
    collection_id INTEGER NOT NULL REFERENCES tool_collection(id) ON DELETE CASCADE,
    tool_id TEXT NOT NULL,
    position INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY(collection_id, tool_id));

CREATE TABLE tool_pair(
    from_tool TEXT NOT NULL,
    to_tool TEXT NOT NULL,
    count INTEGER NOT NULL DEFAULT 0,
    last_used INTEGER NOT NULL,
    PRIMARY KEY(from_tool, to_tool));

CREATE TABLE tool_parameter(
    tool_id TEXT NOT NULL,
    name TEXT NOT NULL,
    value,
    PRIMARY KEY(tool_id, name));

CREATE TABLE shortcut(
    command_id TEXT PRIMARY KEY NOT NULL,
    keys TEXT NOT NULL);

CREATE TABLE annotation_style(
    style_id TEXT PRIMARY KEY NOT NULL,
    value);

CREATE TABLE bookmark(
    id INTEGER PRIMARY KEY,
    file_path TEXT NOT NULL,
    page INTEGER NOT NULL,
    title TEXT NOT NULL,
    auto INTEGER NOT NULL DEFAULT 0,
    position INTEGER NOT NULL DEFAULT 0);
CREATE INDEX bookmark_file_path ON bookmark(file_path);

CREATE TABLE trusted_certificate(
    id INTEGER PRIMARY KEY,
    data BLOB NOT NULL,
    added INTEGER NOT NULL);

CREATE TABLE mcp_server(
    id INTEGER PRIMARY KEY CHECK(id = 1),
    instance TEXT,
    pid INTEGER,
    port INTEGER,
    state TEXT,
    address TEXT,
    heartbeat INTEGER);

CREATE TABLE mcp_client(
    session TEXT PRIMARY KEY NOT NULL,
    name TEXT,
    address TEXT,
    connected INTEGER);

CREATE TABLE mcp_activity(
    id INTEGER PRIMARY KEY,
    time INTEGER NOT NULL,
    client TEXT,
    action TEXT,
    document TEXT,
    detail TEXT,
    status TEXT NOT NULL);
CREATE INDEX mcp_activity_time ON mcp_activity(time);

CREATE TABLE mcp_request(
    id INTEGER PRIMARY KEY,
    kind TEXT NOT NULL,
    session TEXT,
    created INTEGER NOT NULL);

CREATE TABLE storage_maintenance(
    key TEXT PRIMARY KEY NOT NULL,
    value INTEGER) WITHOUT ROWID;

CREATE TABLE thumbnail_rendering(
    path TEXT PRIMARY KEY NOT NULL,
    file_mtime INTEGER NOT NULL,
    instance TEXT NOT NULL,
    pid INTEGER NOT NULL,
    started INTEGER NOT NULL) WITHOUT ROWID;
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(1))
    {
        // The heartbeat of the MCP server is written every 2 s; it alone is not
        // a change (staleness is checked by time), so it is not logged
        const char* updateColumns = (table.name == QLatin1String("mcp_server")) ? "id, instance, pid, port, state, address" : nullptr;
        sql += createTriggers(table, updateColumns);
    }

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion2()
{
    // Manage Pages (plan of step 3b of phase 2, 4.6, RB12): the recent assembly files of the menu
    // 409:32023, of the empty state 409:32739 and of the page Open (PDFRecentAssemblyRepository).
    // The folders of the dialogs are the existing table recent_folder. Times are milliseconds
    // since the epoch (UTC); page_count is the result of the assembly, NULL = unknown.
    QByteArray sql = R"SQL(
CREATE TABLE recent_assembly(
    path TEXT PRIMARY KEY NOT NULL,
    name TEXT NOT NULL,
    folder TEXT NOT NULL,
    last_opened INTEGER NOT NULL,
    page_count INTEGER,
    pinned INTEGER NOT NULL DEFAULT 0);
CREATE INDEX recent_assembly_last_opened ON recent_assembly(last_opened);
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(2))
    {
        sql += createTriggers(table, nullptr);
    }

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion3()
{
    // Encrypt with Certificate (plan of step 5 of phase 2, owner answer Q5.11): the public
    // certificate (DER, not secret) of a .pfx file of the user, stored when the file is created,
    // imported or unlocked the first time, so the list of 433:3049 shows its name, organization,
    // e-mail and validity before the password is typed (a PKCS#12 encrypts its certificate by the
    // password). Never a private key, never a password (PDFCertificateCacheRepository refuses
    // anything, which is not one X.509 certificate). fingerprint = SHA-256 of data, lower case
    // hexadecimal; file_size and file_mtime (ms since the epoch, UTC) of the .pfx file, when the
    // row was written (NULL = unknown) - a changed file is not described by an old row. Times are
    // milliseconds since the epoch (UTC).
    QByteArray sql = R"SQL(
CREATE TABLE certificate_cache(
    path TEXT PRIMARY KEY NOT NULL,
    fingerprint TEXT NOT NULL,
    data BLOB NOT NULL,
    file_size INTEGER,
    file_mtime INTEGER,
    added INTEGER NOT NULL,
    last_used INTEGER NOT NULL);
CREATE INDEX certificate_cache_fingerprint ON certificate_cache(fingerprint);
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(3))
    {
        sql += createTriggers(table, nullptr);
    }

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion4()
{
    // Measure (plan of step 7 of phase 2, 4.8, owner answer Q7.4; PDFMeasureScaleRepository): the scales of
    // the application, never written into a document (they replace the QSettings of the old Dimensions plugin).
    //  - measure_scale_preset: the presets of the menu Scale and of Manage Presets (471:6943, 473:7412) in their
    //    order (position); the built-in presets are offered until the user edits the list.
    //  - measure_scale_state: one row (id 1): presets_edited = the user edited the presets (an empty table is
    //    then an empty list, not the built-in one); default_* = the default scale (473:92070), NULL = 1:1.
    //  - measure_document_scale: the scale remembered for a document (Remember for this document, 473:9500),
    //    the key is its path and the first identifier of its /ID (ISO 32000-2, 14.4; document_id is its bytes),
    //    at most 200 rows - the least recently used are pruned (last_used, ms since the epoch, UTC).
    // A scale is paper_value paper_unit = real_value real_unit (the unit ids of PDFMeasureUnits) with an
    // optional name. A preset and the default scale have a description too (the field Description of 473:7860,
    // 473:7024, 473:6438, 473:92070; the column Description of 473:7412); a document scale has none (no frame shows
    // it). The rows are untrusted (another version, a damaged file): the repository checks them.
    QByteArray sql = R"SQL(
CREATE TABLE measure_scale_preset(
    id INTEGER PRIMARY KEY,
    position INTEGER NOT NULL DEFAULT 0,
    name TEXT NOT NULL DEFAULT '',
    paper_value REAL NOT NULL,
    paper_unit TEXT NOT NULL,
    real_value REAL NOT NULL,
    real_unit TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '');
CREATE TABLE measure_scale_state(
    id INTEGER PRIMARY KEY CHECK (id = 1),
    presets_edited INTEGER NOT NULL DEFAULT 0,
    default_name TEXT,
    default_paper_value REAL,
    default_paper_unit TEXT,
    default_real_value REAL,
    default_real_unit TEXT,
    default_description TEXT);
CREATE TABLE measure_document_scale(
    path TEXT NOT NULL,
    document_id BLOB NOT NULL,
    name TEXT NOT NULL DEFAULT '',
    paper_value REAL NOT NULL,
    paper_unit TEXT NOT NULL,
    real_value REAL NOT NULL,
    real_unit TEXT NOT NULL,
    last_used INTEGER NOT NULL,
    PRIMARY KEY (path, document_id));
CREATE INDEX measure_document_scale_last_used ON measure_document_scale(last_used);
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(4))
    {
        sql += createTriggers(table, nullptr);
    }

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion5()
{
    // Recognize Text (OCR), stage O1 of the plan: the settings of
    // the tool and of its relatives behind PDFOCRSettingsStorage (PDFOcrRepository).
    //  - ocr_value: one value of bytes (a JSON object written by PDFOCRSettings) by a scope and a
    //    name. The scopes of today: "recognize" (the last configuration, the export options, the
    //    options of the apply), "profile" (one row per named profile, the name is the name of the
    //    profile), "batch" (Batch Recognize Text, stage O6), "prepare-scans" (Prepare Scanned
    //    Pages, stage O8). A later stage adds names and scopes, never a column or a table.
    // Nothing of the QSettings of the old Editor is imported. The rows are untrusted (another
    // instance, another version, a damaged file): the repository bounds what it reads (a value of
    // at most 16 MiB, at most 1 000 names of a scope) and PDFOCRSettings validates the content.
    QByteArray sql = R"SQL(
CREATE TABLE ocr_value(
    scope TEXT NOT NULL,
    name TEXT NOT NULL,
    value BLOB NOT NULL,
    PRIMARY KEY (scope, name));
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(5))
    {
        sql += createTriggers(table, nullptr);
    }

    return sql;
}

QByteArray PDFDatabaseSchema::createVersion6()
{
    // The sessions of the windows (PDFSessionRepository, owner 2026-12-25): each window stores
    // its documents continuously in its own row, the last ended sessions are kept. They replace the
    // one last session of all windows (workspace.is_last_session = 1), whose row is moved here;
    // the column is_last_session stays and is always 0 from now on.
    //  - session: window_token = the random token of the window; process_id and process_identity
    //    (the start of the process) = a row, which was not closed, has ended when that process
    //    does not run; started = the first document, saved = the last store (the close);
    //    previous = the newest ended session at the time of the first document, 0 = none;
    //    revision = +1 when an ended session has lost a document; store_order = the order of the
    //    last stores (the largest one + 1): the sessions are ordered by it, not by the clock, which
    //    may be moved back. The ids are never used again (a restore in progress and previous refer
    //    to them).
    //  - session_document: the files with their pages from 1, NULL = unknown.
    // Only what changes the offer is logged: a store of a running window (saved, the documents)
    // is no notification.
    QByteArray sql = R"SQL(
CREATE TABLE session(
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    window_token TEXT NOT NULL UNIQUE,
    process_id INTEGER NOT NULL DEFAULT 0,
    process_identity TEXT NOT NULL DEFAULT '',
    started INTEGER NOT NULL,
    saved INTEGER NOT NULL,
    closed INTEGER NOT NULL DEFAULT 0,
    previous INTEGER NOT NULL DEFAULT 0,
    revision INTEGER NOT NULL DEFAULT 0,
    store_order INTEGER NOT NULL DEFAULT 0);

CREATE TABLE session_document(
    session_id INTEGER NOT NULL REFERENCES session(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    path TEXT NOT NULL,
    page INTEGER,
    PRIMARY KEY(session_id, position));

INSERT INTO session(id, window_token, started, saved, closed)
    SELECT id, 'session-' || id, created, COALESCE(saved, created), 1 FROM workspace WHERE is_last_session = 1;
INSERT INTO session_document(session_id, position, path, page)
    SELECT workspace_id, position, path, page FROM workspace_document
    WHERE workspace_id IN (SELECT id FROM workspace WHERE is_last_session = 1);
DELETE FROM workspace_document WHERE workspace_id IN (SELECT id FROM workspace WHERE is_last_session = 1);
DELETE FROM workspace WHERE is_last_session = 1;
)SQL";

    for (const PDFDatabaseTableInfo& table : getTables(6))
    {
        sql += createTriggers(table, "id, closed, revision");
    }

    return sql;
}

int PDFDatabaseSchema::readVersion(sqlite3* handle)
{
    if (!handle)
    {
        return -1;
    }

    sqlite3_stmt* statement = nullptr;
    int version = -1;
    if (sqlite3_prepare_v2(handle, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK)
    {
        if (sqlite3_step(statement) == SQLITE_ROW)
        {
            version = sqlite3_column_int(statement, 0);
        }
    }
    sqlite3_finalize(statement);
    return version;
}

PDFDatabaseError PDFDatabaseSchema::migrate(sqlite3* handle, const std::vector<PDFDatabaseMigration>& migrations, int targetVersion)
{
    if (!handle)
    {
        return PDFDatabaseError::fromMessage(QCoreApplication::translate("pdf::PDFDatabaseSchema", "The database is not open."));
    }

    if (!isValid(migrations) || targetVersion < 0 || targetVersion > getVersion(migrations))
    {
        return PDFDatabaseError::fromMessage(QCoreApplication::translate("pdf::PDFDatabaseSchema", "Invalid migrations of the database schema."));
    }

    // BEGIN EXCLUSIVE: only one instance migrates. SQLITE_BUSY after the busy timeout
    // is tried once more.
    int result = sqlite3_exec(handle, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr);
    if (result == SQLITE_BUSY)
    {
        result = sqlite3_exec(handle, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr);
    }
    if (result != SQLITE_OK)
    {
        return PDFDatabaseError::fromHandle(handle, result);
    }

    // Read the version again: another instance may have migrated the database meanwhile
    const int currentVersion = readVersion(handle);
    if (currentVersion < 0)
    {
        PDFDatabaseError error = PDFDatabaseError::fromHandle(handle, sqlite3_errcode(handle));
        sqlite3_exec(handle, "ROLLBACK", nullptr, nullptr, nullptr);
        return error.isError() ? error : PDFDatabaseError::fromMessage(QCoreApplication::translate("pdf::PDFDatabaseSchema", "The version of the database schema cannot be read."));
    }

    if (currentVersion >= targetVersion)
    {
        sqlite3_exec(handle, "ROLLBACK", nullptr, nullptr, nullptr);
        return PDFDatabaseError();
    }

    for (const PDFDatabaseMigration& migration : migrations)
    {
        if (migration.version <= currentVersion || migration.version > targetVersion)
        {
            continue;
        }

        result = sqlite3_exec(handle, migration.sql.constData(), nullptr, nullptr, nullptr);
        if (result != SQLITE_OK)
        {
            PDFDatabaseError error = PDFDatabaseError::fromHandle(handle, result);
            sqlite3_exec(handle, "ROLLBACK", nullptr, nullptr, nullptr);
            return error;
        }
    }

    const QByteArray pragmas = QByteArray("PRAGMA user_version = ") + QByteArray::number(targetVersion) +
                               "; PRAGMA application_id = " + QByteArray::number(PDFDatabase::APPLICATION_ID) + ";";
    result = sqlite3_exec(handle, pragmas.constData(), nullptr, nullptr, nullptr);
    if (result == SQLITE_OK)
    {
        result = sqlite3_exec(handle, "COMMIT", nullptr, nullptr, nullptr);
    }

    if (result != SQLITE_OK)
    {
        PDFDatabaseError error = PDFDatabaseError::fromHandle(handle, result);
        sqlite3_exec(handle, "ROLLBACK", nullptr, nullptr, nullptr);
        return error;
    }

    return PDFDatabaseError();
}

}   // namespace pdf
