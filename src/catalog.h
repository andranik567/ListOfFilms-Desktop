#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct sqlite3;
using Text = std::wstring;
struct Totals {
    int watched = 0, units = 0;
    long long watchedMinutes = 0, totalMinutes = 0;
    void add(const Totals &other);
};
struct Collection {
    int id;
    Text title;
    bool removed;
};
struct Movie {
    int id = 0, collection = 0, position = 0, minutes = 0, year = 0, rating = 0;
    bool series = false, favorite = false, removed = false, bulk = false;
    Text title, section, genre, description, note, poster;
    Totals progress;
};
struct Episode {
    int season, number;
    bool watched;
    Text title, note;
};
enum class View { Collection, All, Favorites, Trash };
enum class Order { Timeline, Title, Progress };
class Catalog {
  public:
    explicit Catalog(const std::filesystem::path &path);
    ~Catalog();
    Catalog(const Catalog &) = delete;
    Catalog &operator=(const Catalog &) = delete;
    std::vector<Collection> collections() const;
    int saveCollection(int id, const Text &title);
    void trashCollection(int id, bool removed);
    std::vector<Movie> movies(View view, int collection, const Text &search = {}, const Text &section = {},
                              Order order = Order::Timeline) const;
    std::vector<Text> sections(int collection) const;
    void renameSection(int collection, const Text &oldName, const Text &newName);
    int preference(const Text &key, int fallback) const;
    void setPreference(const Text &key, int value);
    int saveMovie(const Movie &movie, const std::vector<int> &seasons);
    std::vector<Episode> episodes(int id) const;
    void toggleMovie(int id);
    void toggleEpisode(int id, int season, int episode);
    void describeEpisode(int id, const Episode &episode);
    void favorite(int id, bool value);
    void trashMovie(int id, bool value);
    void move(int id, int direction);
    bool spoilers() const;
    void spoilers(bool enabled);

  private:
    sqlite3 *db = nullptr;
};
