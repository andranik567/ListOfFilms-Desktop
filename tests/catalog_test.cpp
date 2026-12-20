#include "catalog.h"
#include <chrono>
#include <clocale>
#include <iostream>
#include <stdexcept>

void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
int main() {
    std::setlocale(LC_CTYPE, "");
    auto path = std::filesystem::temp_directory_path() /
                ("lof-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 ".sqlite3");
    try {
        int folder, other, movie, show;
        {
            Catalog db(path);
            folder = db.saveCollection(0, L"Хронология");
            other = db.saveCollection(0, L"Архив");
            db.saveCollection(folder, L"Моя коллекция");
            Movie m;
            m.title = L"Железо";
            m.collection = folder;
            m.minutes = 125;
            m.section = L"Фаза 1";
            movie = db.saveMovie(m, {});
            db.toggleMovie(movie);
            m.title = L"Истории";
            m.series = true;
            m.minutes = 42;
            m.favorite = true;
            show = db.saveMovie(m, {3, 2});
            db.toggleEpisode(show, 1, 2);
            db.toggleEpisode(show, 2, 1);
            auto rows = db.movies(View::Collection, folder);
            Totals total;
            for (auto &x : rows)
                total.add(x.progress);
            require(total.watched == 3 && total.units == 6 && total.watchedMinutes == 209 &&
                        total.totalMinutes == 335,
                    "progress or duration");
            db.toggleMovie(show);
            require(db.movies(View::Favorites, 0)[0].progress.watched == 5, "bulk");
        }
        {
            Catalog db(path);
            require(db.collections()[0].title == L"Моя коллекция", "rename persistence");
            db.toggleMovie(show);
            auto m = db.movies(View::Favorites, 0).at(0);
            require(m.progress.watched == 2 && db.episodes(show)[1].watched, "snapshot after restart");
            require(db.movies(View::All, 0, L"жЕЛЕ").size() == 1, "Cyrillic search");
            require(db.movies(View::All, 0, L"", L"Фаза 1").size() == 2, "section filter");
            db.renameSection(folder, L"", L"Пустой раздел");
            db.renameSection(folder, L"Фаза 1", L"Начало");
            require(db.sections(folder).size() == 2 &&
                        db.movies(View::Collection, folder, L"", L"Начало").size() == 2,
                    "section management");
            auto episode = db.episodes(show)[1];
            episode.title = L"Продолжение";
            episode.note = L"Заметка о серии";
            db.describeEpisode(show, episode);
            db.move(show, -1);
            require(db.movies(View::Collection, folder)[0].id == show, "timeline");
            require(db.movies(View::Collection, folder, L"", L"", Order::Progress)[0].id == movie,
                    "progress order");
            db.toggleMovie(show);
            db.toggleEpisode(show, 1, 1);
            require(db.movies(View::Favorites, 0)[0].progress.watched == 4, "change episode after bulk");
            m.collection = other;
            m.title = L"Новое название";
            m.note = L"Личная заметка";
            db.saveMovie(m, {2, 2, 1});
            require(db.movies(View::Collection, other)[0].note == m.note && db.episodes(show).size() == 5,
                    "edit and move");
            require(db.movies(View::Favorites, 0)[0].progress.watched == 3, "resize preserves episodes");
            db.trashMovie(show, true);
            require(db.movies(View::Trash, 0).size() == 1 && db.movies(View::Favorites, 0).empty(), "trash");
            db.trashCollection(other, true);
            require(db.movies(View::Trash, 0).empty(), "hidden parent");
            db.trashCollection(other, false);
            db.trashMovie(show, false);
            db.favorite(show, false);
            require(db.movies(View::Favorites, 0).empty() && db.movies(View::All, 0).size() == 2,
                    "restore and favorite");
            db.spoilers(true);
            db.setPreference(L"compact", 1);
            Movie unknown;
            unknown.title = L"Без сезонов";
            unknown.collection = folder;
            unknown.series = true;
            unknown.minutes = 42;
            int noSeasons = db.saveMovie(unknown, {});
            db.toggleMovie(noSeasons);
            auto tracked = db.movies(View::All, 0, L"Без сезонов").at(0);
            require(tracked.progress.watched == 1 && !tracked.progress.totalMinutes, "unknown episodes");
        }
        {
            Catalog db(path);
            require(db.spoilers() && db.preference(L"compact", 0) == 1, "settings persistence");
            require(db.episodes(show)[1].note == L"Заметка о серии", "episode note persistence");
        }
        std::filesystem::remove(path);
        std::cout << "Catalog checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        std::filesystem::remove(path);
        return 1;
    }
}
