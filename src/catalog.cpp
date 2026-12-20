#include "catalog.h"
#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace {
void check(sqlite3 *db, int result) {
    if (result != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db));
}
void exec(sqlite3 *db, const char *sql) { check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr)); }
class Transaction {
    sqlite3 *db;
    bool pending = true;

  public:
    explicit Transaction(sqlite3 *handle) : db(handle) { exec(db, "BEGIN IMMEDIATE"); }
    void commit() {
        exec(db, "COMMIT");
        pending = false;
    }
    ~Transaction() {
        if (pending)
            sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
    }
};
class Statement {
    sqlite3 *db;
    sqlite3_stmt *s = nullptr;

  public:
    Statement(sqlite3 *handle, const char *sql) : db(handle) {
        check(db, sqlite3_prepare_v2(db, sql, -1, &s, nullptr));
    }
    ~Statement() { sqlite3_finalize(s); }
    void bind(int i, int v) { check(db, sqlite3_bind_int(s, i, v)); }
    void bind(int i, const Text &v) { check(db, sqlite3_bind_text16(s, i, v.c_str(), -1, SQLITE_TRANSIENT)); }
    bool next() {
        int r = sqlite3_step(s);
        if (r == SQLITE_ROW)
            return true;
        if (r != SQLITE_DONE)
            check(db, r);
        return false;
    }
    void reset() { check(db, sqlite3_reset(s)); }
    int num(int i) const { return sqlite3_column_int(s, i); }
    Text str(int i) const {
        auto p = static_cast<const wchar_t *>(sqlite3_column_text16(s, i));
        return p ? p : L"";
    }
};
Text fold(Text s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}
void update(sqlite3 *db, const char *sql, int id, int value) {
    Statement q(db, sql);
    q.bind(1, value);
    q.bind(2, id);
    q.next();
}
} // namespace

void Totals::add(const Totals &t) {
    watched += t.watched;
    units += t.units;
    watchedMinutes += t.watchedMinutes;
    totalMinutes += t.totalMinutes;
}

Catalog::Catalog(const std::filesystem::path &path) {
    try {
        int opened = sqlite3_open16(path.c_str(), &db);
        check(db, opened);
        sqlite3_busy_timeout(db, 4000);
        exec(db, R"(
PRAGMA foreign_keys=ON;
BEGIN;
CREATE TABLE IF NOT EXISTS collections(id INTEGER PRIMARY KEY, title TEXT NOT NULL, removed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS movies(id INTEGER PRIMARY KEY, collection INTEGER NOT NULL REFERENCES collections(id),
 pos INTEGER NOT NULL, title TEXT NOT NULL, section TEXT NOT NULL, series INTEGER NOT NULL, minutes INTEGER NOT NULL,
 year INTEGER NOT NULL, rating INTEGER NOT NULL, genre TEXT NOT NULL, description TEXT NOT NULL, note TEXT NOT NULL,
 poster TEXT NOT NULL, favorite INTEGER NOT NULL, removed INTEGER NOT NULL DEFAULT 0, bulk INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS episodes(movie INTEGER NOT NULL REFERENCES movies(id), season INTEGER NOT NULL,
 n INTEGER NOT NULL, watched INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(movie,season,n));
CREATE INDEX IF NOT EXISTS timeline ON movies(collection,pos);
CREATE TABLE IF NOT EXISTS episode_details(movie INTEGER, season INTEGER, n INTEGER, title TEXT NOT NULL, note TEXT NOT NULL,
 PRIMARY KEY(movie,season,n), FOREIGN KEY(movie,season,n) REFERENCES episodes(movie,season,n) ON DELETE CASCADE);
CREATE TABLE IF NOT EXISTS named_sections(collection INTEGER REFERENCES collections(id), title TEXT NOT NULL, PRIMARY KEY(collection,title));
CREATE TABLE IF NOT EXISTS preferences(name TEXT PRIMARY KEY, value INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS settings(id INTEGER PRIMARY KEY, spoilers INTEGER NOT NULL);
INSERT OR IGNORE INTO settings VALUES(1,0);
COMMIT;
)");
    } catch (...) {
        sqlite3_close(db);
        throw;
    }
}
Catalog::~Catalog() { sqlite3_close(db); }
std::vector<Collection> Catalog::collections() const {
    Statement q(db, "SELECT id,title,removed FROM collections ORDER BY id");
    std::vector<Collection> out;
    while (q.next())
        out.push_back({q.num(0), q.str(1), q.num(2) != 0});
    return out;
}
int Catalog::saveCollection(int id, const Text &title) {
    if (title.empty())
        throw std::invalid_argument("Empty collection title");
    Statement q(db, id ? "UPDATE collections SET title=? WHERE id=?"
                       : "INSERT INTO collections(title) VALUES(?)");
    q.bind(1, title);
    if (id)
        q.bind(2, id);
    q.next();
    return id ? id : static_cast<int>(sqlite3_last_insert_rowid(db));
}
void Catalog::trashCollection(int id, bool value) {
    update(db, "UPDATE collections SET removed=? WHERE id=?", id, value);
}
std::vector<Movie> Catalog::movies(View view, int collection, const Text &search, const Text &section,
                                   Order order) const {
    Statement q(
        db, R"(SELECT m.id,m.collection,m.pos,m.title,m.section,m.series,m.minutes,m.year,m.rating,m.genre,
 m.description,m.note,m.poster,m.favorite,m.removed,m.bulk,COUNT(e.n),COALESCE(SUM(e.watched),0),c.removed
 FROM movies m JOIN collections c ON c.id=m.collection LEFT JOIN episodes e ON e.movie=m.id
 GROUP BY m.id ORDER BY m.collection,m.pos,m.id)");
    std::vector<Movie> out;
    Text needle = fold(search);
    while (q.next()) {
        Movie m;
        m.id = q.num(0);
        m.collection = q.num(1);
        m.position = q.num(2);
        m.title = q.str(3);
        m.section = q.str(4);
        m.series = q.num(5) != 0;
        m.minutes = q.num(6);
        m.year = q.num(7);
        m.rating = q.num(8);
        m.genre = q.str(9);
        m.description = q.str(10);
        m.note = q.str(11);
        m.poster = q.str(12);
        m.favorite = q.num(13) != 0;
        m.removed = q.num(14) != 0;
        m.bulk = q.num(15) != 0;
        if (q.num(18) || m.removed != (view == View::Trash) ||
            (view == View::Collection && m.collection != collection) ||
            (view == View::Favorites && !m.favorite) || (!section.empty() && section != m.section))
            continue;
        if (!needle.empty() && fold(m.title + L" " + m.section + L" " + m.genre).find(needle) == Text::npos)
            continue;
        int n = std::max(1, q.num(16)), w = m.bulk ? n : q.num(17);
        int unitMinutes = m.series && !q.num(16) ? 0 : m.minutes;
        m.progress = {w, n, 1LL * w * unitMinutes, 1LL * n * unitMinutes};
        out.push_back(m);
    }
    if (order == Order::Title)
        std::stable_sort(out.begin(), out.end(),
                         [](auto &a, auto &b) { return fold(a.title) < fold(b.title); });
    if (order == Order::Progress)
        std::stable_sort(out.begin(), out.end(), [](auto &a, auto &b) {
            return 1LL * a.progress.watched * b.progress.units > 1LL * b.progress.watched * a.progress.units;
        });
    return out;
}
std::vector<Text> Catalog::sections(int id) const {
    Statement q(db, "SELECT title FROM named_sections WHERE collection=?1 UNION SELECT section FROM movies "
                    "WHERE collection=?1 AND section<>'' AND removed=0 ORDER BY 1");
    q.bind(1, id);
    std::vector<Text> out;
    while (q.next())
        out.push_back(q.str(0));
    return out;
}
void Catalog::renameSection(int id, const Text &oldName, const Text &newName) {
    Transaction tx(db);
    if (!newName.empty()) {
        Statement q(db, "INSERT OR IGNORE INTO named_sections VALUES(?,?)");
        q.bind(1, id);
        q.bind(2, newName);
        q.next();
    }
    if (!oldName.empty() && oldName != newName) {
        Statement q(db, "UPDATE movies SET section=? WHERE collection=? AND section=?");
        q.bind(1, newName);
        q.bind(2, id);
        q.bind(3, oldName);
        q.next();
        Statement erase(db, "DELETE FROM named_sections WHERE collection=? AND title=?");
        erase.bind(1, id);
        erase.bind(2, oldName);
        erase.next();
    }
    tx.commit();
}
int Catalog::preference(const Text &key, int fallback) const {
    Statement q(db, "SELECT value FROM preferences WHERE name=?");
    q.bind(1, key);
    return q.next() ? q.num(0) : fallback;
}
void Catalog::setPreference(const Text &key, int value) {
    Statement q(db, "INSERT OR REPLACE INTO preferences VALUES(?,?)");
    q.bind(1, key);
    q.bind(2, value);
    q.next();
}
std::vector<Episode> Catalog::episodes(int id) const {
    Statement q(db, "SELECT season,n,watched,d.title,d.note FROM episodes e LEFT JOIN episode_details d "
                    "USING(movie,season,n) WHERE movie=? ORDER BY season,n");
    q.bind(1, id);
    std::vector<Episode> out;
    while (q.next())
        out.push_back({q.num(0), q.num(1), q.num(2) != 0, q.str(3), q.str(4)});
    return out;
}
void Catalog::describeEpisode(int id, const Episode &e) {
    Statement q(db, "INSERT OR REPLACE INTO episode_details(movie,season,n,title,note) VALUES(?,?,?,?,?)");
    q.bind(1, id);
    q.bind(2, e.season);
    q.bind(3, e.number);
    q.bind(4, e.title);
    q.bind(5, e.note);
    q.next();
}
int Catalog::saveMovie(const Movie &m, const std::vector<int> &counts) {
    if (m.title.empty() || m.minutes < 0 ||
        (m.series && (counts.size() > 200 ||
                      std::any_of(counts.begin(), counts.end(), [](int n) { return n < 1 || n > 1000; }))))
        throw std::invalid_argument("Invalid movie");
    Transaction tx(db);
    const char *sql =
        m.id
            ? R"(UPDATE movies SET title=?1,section=?2,series=?3,minutes=?4,year=?5,rating=?6,genre=?7,
 description=?8,note=?9,poster=?10,favorite=?11,bulk=CASE WHEN series=?3 THEN bulk ELSE 0 END,
 pos=CASE WHEN collection=?12 THEN pos ELSE (SELECT COALESCE(MAX(pos),0)+1 FROM movies WHERE collection=?12) END,
 collection=?12 WHERE id=?13)"
            : R"(INSERT INTO movies(title,section,series,minutes,year,rating,genre,description,note,poster,favorite,collection,pos)
 VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,(SELECT COALESCE(MAX(pos),0)+1 FROM movies WHERE collection=?12)))";
    Statement q(db, sql);
    q.bind(1, m.title);
    q.bind(2, m.section);
    q.bind(3, m.series);
    q.bind(4, m.minutes);
    q.bind(5, m.year);
    q.bind(6, m.rating);
    q.bind(7, m.genre);
    q.bind(8, m.description);
    q.bind(9, m.note);
    q.bind(10, m.poster);
    q.bind(11, m.favorite);
    q.bind(12, m.collection);
    if (m.id)
        q.bind(13, m.id);
    q.next();
    int id = m.id ? m.id : static_cast<int>(sqlite3_last_insert_rowid(db));
    update(db, "DELETE FROM episodes WHERE season>? AND movie=?", id,
           m.series ? static_cast<int>(counts.size()) : 0);
    Statement trim(db, "DELETE FROM episodes WHERE movie=? AND season=? AND n>?");
    Statement add(db, "INSERT OR IGNORE INTO episodes(movie,season,n) VALUES(?,?,?)");
    for (int s = 1; m.series && s <= static_cast<int>(counts.size()); ++s) {
        trim.bind(1, id);
        trim.bind(2, s);
        trim.bind(3, counts[s - 1]);
        trim.next();
        trim.reset();
        for (int n = 1; n <= counts[s - 1]; ++n) {
            add.bind(1, id);
            add.bind(2, s);
            add.bind(3, n);
            add.next();
            add.reset();
        }
    }
    tx.commit();
    return id;
}
void Catalog::toggleMovie(int id) {
    // A bulk mark overlays the episode flags. Turning it off reveals the original selection.
    Transaction tx(db);
    Statement q(db, "SELECT bulk,EXISTS(SELECT 1 FROM episodes WHERE movie=?1),NOT EXISTS(SELECT 1 FROM "
                    "episodes WHERE movie=?1 AND watched=0) FROM movies WHERE id=?1");
    q.bind(1, id);
    if (q.next()) {
        if (!q.num(0) && q.num(1) && q.num(2))
            update(db, "UPDATE episodes SET watched=? WHERE movie=?", id, 0);
        else
            update(db, "UPDATE movies SET bulk=? WHERE id=?", id, !q.num(0));
    }
    tx.commit();
}
void Catalog::toggleEpisode(int id, int s, int n) {
    // Individual edits start from what the user currently sees, including an active bulk mark.
    Transaction tx(db);
    Statement materialize(
        db, "UPDATE episodes SET watched=1 WHERE movie=? AND (SELECT bulk FROM movies WHERE id=movie)=1");
    materialize.bind(1, id);
    materialize.next();
    update(db, "UPDATE movies SET bulk=? WHERE id=?", id, 0);
    Statement q(db, "UPDATE episodes SET watched=1-watched WHERE movie=? AND season=? AND n=?");
    q.bind(1, id);
    q.bind(2, s);
    q.bind(3, n);
    q.next();
    tx.commit();
}
void Catalog::favorite(int id, bool value) {
    update(db, "UPDATE movies SET favorite=? WHERE id=?", id, value);
}
void Catalog::trashMovie(int id, bool value) {
    update(db, "UPDATE movies SET removed=? WHERE id=?", id, value);
}
void Catalog::move(int id, int direction) {
    Transaction tx(db);
    Statement q(db, direction < 0
                        ? "SELECT b.id,b.pos,a.pos FROM movies a JOIN movies b ON a.collection=b.collection "
                          "WHERE a.id=? AND b.removed=0 AND b.pos<a.pos ORDER BY b.pos DESC LIMIT 1"
                        : "SELECT b.id,b.pos,a.pos FROM movies a JOIN movies b ON a.collection=b.collection "
                          "WHERE a.id=? AND b.removed=0 AND b.pos>a.pos ORDER BY b.pos LIMIT 1");
    q.bind(1, id);
    if (q.next()) {
        update(db, "UPDATE movies SET pos=? WHERE id=?", id, q.num(1));
        update(db, "UPDATE movies SET pos=? WHERE id=?", q.num(0), q.num(2));
    }
    tx.commit();
}
bool Catalog::spoilers() const {
    Statement q(db, "SELECT spoilers FROM settings WHERE id=1");
    return q.next() && q.num(0);
}
void Catalog::spoilers(bool value) { update(db, "UPDATE settings SET spoilers=? WHERE id=?", 1, value); }
