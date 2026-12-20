#include "dialogs.h"
#include "ids.h"
#include <commdlg.h>
#include <gdiplus.h>
#include <objbase.h>
#include <algorithm>
#include <sstream>
#include <stdexcept>

Text controlText(HWND h) {
    Text text(GetWindowTextLengthW(h) + 1, L'\0');
    text.resize(GetWindowTextW(h, text.data(), static_cast<int>(text.size())));
    return text;
}
Text trim(Text s) {
    auto first = s.find_first_not_of(L" \r\n\t");
    return first == Text::npos ? L"" : s.substr(first, s.find_last_not_of(L" \r\n\t") - first + 1);
}
void showError(HWND owner, const std::exception &error) {
    MessageBoxA(owner, error.what(), "List of Films", MB_ICONERROR);
}
namespace {
void error(HWND h, const Text &s) { MessageBoxW(h, s.c_str(), L"List of Films", MB_ICONWARNING); }
Text field(HWND h, int id) { return trim(controlText(GetDlgItem(h, id))); }
void set(HWND h, int id, const Text &s) { SetDlgItemTextW(h, id, s.c_str()); }
void option(HWND h, int id, const Text &s) {
    SendDlgItemMessageW(h, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
}
int index(HWND h, int id) { return static_cast<int>(SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0)); }
void select(HWND h, int id, int i) { SendDlgItemMessageW(h, id, CB_SETCURSEL, i, 0); }
void number(HWND h, int id, int n) {
    if (n)
        set(h, id, std::to_wstring(n));
}
int parse(const Text &s, int limit) {
    if (s.empty())
        return 0;
    if (s.size() > 6 || s.find_first_not_of(L"0123456789") != Text::npos)
        return -1;
    int n = std::stoi(s);
    return n <= limit ? n : -1;
}
template <class T> T &state(HWND h) { return *reinterpret_cast<T *>(GetWindowLongPtrW(h, DWLP_USER)); }
struct NameForm {
    Text value;
    bool section;
};
INT_PTR CALLBACK nameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(h, DWLP_USER, lp);
        auto &form = state<NameForm>(h);
        set(h, F_TITLE, form.value);
        if (form.section) {
            SetWindowTextW(h, L"Раздел");
            SetDlgItemTextW(h, F_TIME_LABEL, L"Название раздела");
        }
        SendDlgItemMessageW(h, F_TITLE, EM_SETLIMITTEXT, 160, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        Text value = field(h, F_TITLE);
        if (value.empty()) {
            error(h, L"Введите название");
            return TRUE;
        }
        state<NameForm>(h).value = value;
        EndDialog(h, IDOK);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL) {
        EndDialog(h, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
struct MovieForm {
    Catalog &db;
    Movie &m;
    std::filesystem::path dir;
    std::vector<Collection> collections;
    Text poster;
};
void fillSections(HWND h) {
    auto &f = state<MovieForm>(h);
    Text current = field(h, F_SECTION);
    SendDlgItemMessageW(h, F_SECTION, CB_RESETCONTENT, 0, 0);
    int i = index(h, F_COLLECTION);
    if (i >= 0)
        for (auto &s : f.db.sections(f.collections.at(i).id))
            option(h, F_SECTION, s);
    set(h, F_SECTION, current);
}
void updateType(HWND h) {
    bool series = index(h, F_TYPE) == 1;
    EnableWindow(GetDlgItem(h, F_SEASONS), series);
    set(h, F_TIME_LABEL, series ? L"Длительность одной серии" : L"Длительность фильма");
}
void initMovie(HWND h, MovieForm &f) {
    const Movie &m = f.m;
    SetWindowTextW(h, m.id ? L"Редактировать проект" : L"Новый проект");
    set(h, F_TITLE, m.title);
    option(h, F_TYPE, L"Фильм");
    option(h, F_TYPE, L"Сериал");
    select(h, F_TYPE, m.series);
    for (int i = 0; i < static_cast<int>(f.collections.size()); ++i) {
        option(h, F_COLLECTION, f.collections[i].title);
        if (f.collections[i].id == m.collection)
            select(h, F_COLLECTION, i);
    }
    if (index(h, F_COLLECTION) < 0)
        select(h, F_COLLECTION, 0);
    fillSections(h);
    set(h, F_SECTION, m.section);
    updateType(h);
    number(h, F_YEAR, m.year);
    number(h, F_RATING, m.rating);
    number(h, F_HOURS, m.minutes / 60);
    number(h, F_MIN, m.minutes % 60);
    set(h, F_DESC, m.description);
    set(h, F_NOTE, m.note);
    set(h, F_GENRE, m.genre);
    set(h, F_POSTER, m.poster);
    CheckDlgButton(h, F_FAV, m.favorite ? BST_CHECKED : BST_UNCHECKED);
    std::vector<int> counts;
    for (auto e : f.db.episodes(m.id)) {
        counts.resize(e.season);
        ++counts.back();
    }
    Text sizes;
    for (auto n : counts) {
        if (!sizes.empty())
            sizes += L", ";
        sizes += std::to_wstring(n);
    }
    set(h, F_SEASONS, sizes);
}
void pickPoster(HWND h) {
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = h;
    dialog.lpstrFilter = L"Изображения (*.jpg, *.png, *.bmp)\0*.jpg;*.jpeg;*.png;*.bmp\0\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = 32768;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
        return;
    if (std::filesystem::file_size(path) > 32 * 1024 * 1024) {
        error(h, L"Выберите постер размером до 32 МБ");
        return;
    }
    Gdiplus::Image image(path);
    if (image.GetLastStatus() != Gdiplus::Ok) {
        error(h, L"Не удалось прочитать изображение");
        return;
    }
    state<MovieForm>(h).poster = path;
    set(h, F_POSTER, path);
}
bool saveMovie(HWND h, MovieForm &f) {
    Movie m = f.m;
    m.title = field(h, F_TITLE);
    m.series = index(h, F_TYPE) == 1;
    if (m.title.empty()) {
        error(h, L"Введите название проекта");
        return false;
    }
    int hours = parse(field(h, F_HOURS), 9999), minutes = parse(field(h, F_MIN), 59);
    m.year = parse(field(h, F_YEAR), 9999);
    m.rating = parse(field(h, F_RATING), 10);
    if (hours < 0 || minutes < 0 || m.year < 0 || m.rating < 0) {
        error(h, L"Проверьте часы (0–9999), минуты (0–59), год и оценку (0–10)");
        return false;
    }
    m.minutes = hours * 60 + minutes;
    std::vector<int> counts;
    if (m.series && !field(h, F_SEASONS).empty()) {
        Text value = field(h, F_SEASONS);
        size_t start = 0;
        for (;;) {
            auto end = value.find(L',', start);
            int n = parse(trim(value.substr(start, end - start)), 1000);
            if (n < 1 || counts.size() >= 200) {
                error(h, L"Укажите 1–1000 серий в каждом сезоне через запятую (до 200 сезонов)");
                return false;
            }
            counts.push_back(n);
            if (end == Text::npos)
                break;
            start = end + 1;
        }
    }
    if (m.id && f.m.series) {
        auto old = f.db.episodes(m.id);
        bool loses = std::any_of(old.begin(), old.end(), [&](Episode e) {
            return e.season > static_cast<int>(counts.size()) || e.number > counts[e.season - 1];
        });
        if (loses &&
            MessageBoxW(h, L"Серии за пределами нового списка и их отметки будут удалены. Продолжить?",
                        L"Изменение сезонов", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
            return false;
    }
    m.collection = f.collections.at(index(h, F_COLLECTION)).id;
    m.section = field(h, F_SECTION);
    for (auto &existing : f.db.sections(m.collection))
        if (CompareStringOrdinal(existing.c_str(), -1, m.section.c_str(), -1, TRUE) == CSTR_EQUAL) {
            m.section = existing;
            break;
        }
    m.genre = field(h, F_GENRE);
    m.description = field(h, F_DESC);
    m.note = field(h, F_NOTE);
    m.favorite = IsDlgButtonChecked(h, F_FAV) == BST_CHECKED;
    m.poster = f.poster;
    std::filesystem::path copied;
    if (!m.poster.empty() && m.poster != f.m.poster) {
        GUID guid{};
        if (FAILED(CoCreateGuid(&guid)))
            throw std::runtime_error("Cannot generate poster ID");
        wchar_t key[40]{};
        StringFromGUID2(guid, key, 40);
        auto from = std::filesystem::path(m.poster);
        m.poster = Text(key) + from.extension().wstring();
        copied = f.dir / L"posters" / m.poster;
        std::filesystem::create_directories(copied.parent_path());
        std::filesystem::copy_file(from, copied);
    }
    try {
        m.id = f.db.saveMovie(m, counts);
    } catch (...) {
        if (!copied.empty()) {
            std::error_code ec;
            std::filesystem::remove(copied, ec);
        }
        throw;
    }
    if (!f.m.poster.empty() && m.poster != f.m.poster) {
        std::error_code ec;
        std::filesystem::remove(f.dir / L"posters" / f.m.poster, ec);
    }
    f.m = m;
    return true;
}
INT_PTR CALLBACK movieProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    try {
        if (msg == WM_INITDIALOG) {
            SetWindowLongPtrW(h, DWLP_USER, lp);
            initMovie(h, state<MovieForm>(h));
            return TRUE;
        }
        if (msg != WM_COMMAND)
            return FALSE;
        switch (LOWORD(wp)) {
        case F_TYPE:
            if (HIWORD(wp) == CBN_SELCHANGE)
                updateType(h);
            break;
        case F_COLLECTION:
            if (HIWORD(wp) == CBN_SELCHANGE)
                fillSections(h);
            break;
        case F_PICK:
            pickPoster(h);
            break;
        case F_CLEAR:
            state<MovieForm>(h).poster.clear();
            set(h, F_POSTER, L"");
            break;
        case IDOK:
            if (saveMovie(h, state<MovieForm>(h)))
                EndDialog(h, IDOK);
            break;
        case IDCANCEL:
            EndDialog(h, IDCANCEL);
            break;
        default:
            return FALSE;
        }
    } catch (const std::exception &e) {
        showError(h, e);
    }
    return TRUE;
}
struct EpisodesForm {
    Catalog &db;
    Movie movie;
    std::vector<Episode> rows;
};
INT_PTR CALLBACK episodeDetailsProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(h, DWLP_USER, lp);
        auto &e = state<Episode>(h);
        set(h, F_TITLE, e.title);
        set(h, F_NOTE, e.note);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        auto &e = state<Episode>(h);
        e.title = field(h, F_TITLE);
        e.note = field(h, F_NOTE);
        EndDialog(h, IDOK);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL) {
        EndDialog(h, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
void fillEpisodes(HWND h, int selected = 0) {
    auto &f = state<EpisodesForm>(h);
    int season = index(h, F_SEASON) + 1;
    SendDlgItemMessageW(h, F_LIST, LB_RESETCONTENT, 0, 0);
    bool hideTitles = f.db.spoilers();
    for (const auto &e : f.rows)
        if (e.season == season) {
            Text label = (f.movie.bulk || e.watched ? L"✓    " : L"○    ") + Text(L"Серия ") +
                         std::to_wstring(e.number);
            if (!e.title.empty() && (!hideTitles || f.movie.bulk || e.watched))
                label += L"   ·   " + e.title;
            SendDlgItemMessageW(h, F_LIST, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
    SendDlgItemMessageW(h, F_LIST, LB_SETCURSEL, selected, 0);
}
INT_PTR CALLBACK episodeProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    try {
        if (msg == WM_INITDIALOG) {
            SetWindowLongPtrW(h, DWLP_USER, lp);
            auto &f = state<EpisodesForm>(h);
            SetWindowTextW(h, f.movie.title.c_str());
            for (auto e : f.rows)
                if (e.number == 1)
                    option(h, F_SEASON, L"Сезон " + std::to_wstring(e.season));
            select(h, F_SEASON, 0);
            fillEpisodes(h);
            return TRUE;
        }
        if (msg != WM_COMMAND)
            return FALSE;
        int cmd = LOWORD(wp);
        if (cmd == IDOK || cmd == IDCANCEL) {
            EndDialog(h, cmd);
            return TRUE;
        }
        if (cmd == F_SEASON && HIWORD(wp) == CBN_SELCHANGE) {
            fillEpisodes(h);
            return TRUE;
        }
        if (cmd == F_EPEDIT) {
            auto &f = state<EpisodesForm>(h);
            int i = static_cast<int>(SendDlgItemMessageW(h, F_LIST, LB_GETCURSEL, 0, 0));
            for (auto &row : f.rows)
                if (row.season == index(h, F_SEASON) + 1 && row.number == i + 1) {
                    Episode draft = row;
                    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_EPEDIT), h,
                                        episodeDetailsProc, reinterpret_cast<LPARAM>(&draft)) == IDOK) {
                        f.db.describeEpisode(f.movie.id, draft);
                        row = draft;
                        fillEpisodes(h, i);
                    }
                    break;
                }
            return TRUE;
        }
        if (cmd == F_TOGGLE || (cmd == F_LIST && HIWORD(wp) == LBN_DBLCLK)) {
            auto &f = state<EpisodesForm>(h);
            int i = static_cast<int>(SendDlgItemMessageW(h, F_LIST, LB_GETCURSEL, 0, 0));
            if (i >= 0) {
                f.db.toggleEpisode(f.movie.id, index(h, F_SEASON) + 1, i + 1);
                f.movie.bulk = false;
                f.rows = f.db.episodes(f.movie.id);
                fillEpisodes(h, i);
            }
            return TRUE;
        }
    } catch (const std::exception &e) {
        showError(h, e);
    }
    return FALSE;
}
} // namespace
std::optional<Text> collectionDialog(HWND owner, const Text &initial, bool section) {
    NameForm form{initial, section};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_NAME), owner, nameProc,
                        reinterpret_cast<LPARAM>(&form)) == IDOK)
        return form.value;
    return {};
}
bool movieDialog(HWND owner, Catalog &db, Movie &m, const std::filesystem::path &dir) {
    MovieForm form{db, m, dir, {}, m.poster};
    for (auto &c : db.collections())
        if (!c.removed)
            form.collections.push_back(c);
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_MOVIE), owner, movieProc,
                           reinterpret_cast<LPARAM>(&form)) == IDOK;
}
void episodeDialog(HWND owner, Catalog &db, const Movie &m) {
    EpisodesForm f{db, m, db.episodes(m.id)};
    if (f.rows.empty()) {
        MessageBoxW(owner, L"Откройте «Изменить» и укажите число серий в каждом сезоне.", m.title.c_str(),
                    MB_OK);
        return;
    }
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_EPISODES), owner, episodeProc,
                    reinterpret_cast<LPARAM>(&f));
}
