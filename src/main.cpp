#include "dialogs.h"
#include "ids.h"
#include "paint.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <clocale>
#include <map>
#include <memory>
#include <algorithm>

namespace {
enum Id {
    Nav = 200,
    Cards,
    Search,
    Section,
    Sort,
    AddCollection,
    AddProject,
    Manage,
    Mark,
    Episodes,
    Edit,
    More,
    Favorite,
    Remove,
    Up,
    Down,
    Rename,
    RemoveCollection,
    Stats,
    Spoilers,
    Details,
    NewSection,
    RenameSection,
    ClearSection,
    Compact,
    Accent,
    GuideToggle,
    GuideText
};
constexpr wchar_t guide[] =
    L"List of Films помогает решить, что смотреть дальше, и запомнить, на какой серии вы остановились. "
    L"Соберите свой список и расположите фильмы и сериалы в порядке просмотра.\r\n\r\n"
    L"1. Создайте коллекцию\r\nНажмите «+ Коллекция», введите «Фильмы на лето» и сохраните. "
    L"Коллекции видны слева.\r\n\r\n"
    L"2. Добавьте фильм\r\nОткройте коллекцию и нажмите «+ Проект». Выберите фильм, "
    L"введите название, например «Назад в будущее», и длительность. При желании добавьте постер, "
    L"жанр или заметку. Нажмите «Сохранить».\r\n\r\n"
    L"3. Добавьте сериал\r\nВ новом проекте выберите сериал. Укажите среднюю длительность серии "
    L"и число серий в каждом сезоне через запятую. Например, «6, 8» означает два сезона.\r\n\r\n"
    L"4. Настройте порядок просмотра\r\nВ поле раздела проекта можно ввести, например, «Июнь». "
    L"Чтобы поменять порядок, откройте коллекцию, очистите поиск, выберите «Все разделы» и "
    L"«По хронологии». Выберите карточку и нажмите «Ещё» → «Выше в хронологии» или «Ниже в хронологии».\r\n\r\n"
    L"5. Отметьте просмотренное\r\nВыберите фильм и нажмите «Просмотрено». Для отдельных серий "
    L"выберите сериал, нажмите «Серии», выберите сезон и дважды щёлкните по нужной серии.\r\n\r\n"
    L"6. Проверьте прогресс\r\nНад поиском видно, сколько уже просмотрено. Один фильм и одна серия "
    L"дают по одной отметке. Время считается по длительности. Поиск и фильтр раздела меняют итог над списком.\r\n\r\n"
    L"7. Вернитесь к списку позже\r\nПодтверждённые изменения сохраняются автоматически на этом компьютере. "
    L"Карточку можно исправить кнопкой «Изменить», а проект из «Корзины» вернуть кнопкой «Восстановить».";
Text count(int n) { return std::to_wstring(n); }
Text duration(long long m) {
    if (m < 60)
        return std::to_wstring(m) + L" мин";
    return std::to_wstring(m / 60) + L" ч" + (m % 60 ? L" " + std::to_wstring(m % 60) + L" мин" : L"");
}
Text ratio(const Totals &t) { return count(t.watched) + L" / " + count(t.units); }
struct Entry {
    View view;
    int id;
    Text title;
};
struct Window {
    Catalog &db;
    std::filesystem::path dir;
    HWND h{};
    std::map<int, HWND> controls;
    HFONT normal{}, captionFont{}, strong{}, heading{};
    HBRUSH bg{}, panel{}, barBrush{};
    int dpi = 96, side = 224;
    View view = View::All;
    int collection = 0;
    std::vector<Entry> nav;
    std::vector<Movie> movies;
    std::vector<Collection> deleted;
    std::vector<Text> sections;
    Text section, query;
    Order order = Order::Timeline;
    std::map<int, Totals> collectionTotals;
    Totals totals;
    bool spoilers = false, compact = false;
    bool guideOpen = true;
    std::map<Text, std::unique_ptr<Gdiplus::Bitmap>> posters;
    Window(Catalog &catalog, std::filesystem::path path) : db(catalog), dir(std::move(path)) {}
    ~Window() {
        for (auto f : {normal, captionFont, strong, heading})
            if (f)
                DeleteObject(f);
        for (auto brush : {bg, panel, barBrush})
            if (brush)
                DeleteObject(brush);
    }
    int px(int n) const { return MulDiv(n, dpi, 96); }
    RECT rect(int x, int y, int w, int height) const { return {px(x), px(y), px(x + w), px(y + height)}; }
    void child(int id, const wchar_t *type, const wchar_t *title, DWORD style) {
        auto hwnd = CreateWindowExW(0, type, title, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 1, 1, h,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                    GetModuleHandleW(nullptr), nullptr);
        if (!hwnd)
            throw std::runtime_error("Cannot create control");
        controls[id] = hwnd;
        SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(normal), TRUE);
    }
    void button(int id, const wchar_t *title) { child(id, L"BUTTON", title, BS_OWNERDRAW); }
    void init(HWND hwnd) {
        h = hwnd;
        dpi = GetDpiForWindow(h);
        side = 224;
        normal = paint::font(px(15));
        captionFont = paint::font(px(13));
        strong = paint::font(px(17), FW_SEMIBOLD);
        heading = paint::font(px(30), FW_SEMIBOLD);
        bg = CreateSolidBrush(paint::page);
        panel = CreateSolidBrush(paint::surface);
        barBrush = CreateSolidBrush(paint::sidebar);
        BOOL dark = TRUE;
        DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        spoilers = db.spoilers();
        compact = db.preference(L"compact", 0) != 0;
        paint::accent = db.preference(L"accent", paint::accent);
        child(Nav, L"LISTBOX", L"Навигация",
              LBS_HASSTRINGS | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL);
        child(Cards, L"LISTBOX", L"Проекты",
              LBS_HASSTRINGS | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL);
        child(Search, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER);
        SendMessageW(controls[Search], EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"Поиск по названию, жанру, разделу"));
        child(Section, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL);
        child(Sort, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL);
        for (auto s : {L"По хронологии", L"По названию", L"По прогрессу"})
            comboAdd(Sort, s);
        SendMessageW(controls[Sort], CB_SETCURSEL, 0, 0);
        button(AddCollection, L"+  Коллекция");
        button(AddProject, L"+  Проект");
        button(Manage, L"Настройки");
        button(Mark, L"Просмотрено");
        button(Episodes, L"Серии");
        button(Edit, L"Изменить");
        button(More, L"Ещё  ▾");
        guideOpen = db.preference(L"guideOpen", 1) != 0;
        button(GuideToggle, guideCaption());
        child(GuideText, L"EDIT", guide, ES_MULTILINE | ES_READONLY | WS_VSCROLL);
        SendMessageW(controls[GuideText], EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(px(12), px(12)));
        ShowWindow(controls[GuideText], guideOpen ? SW_SHOW : SW_HIDE);
        rebuildNav();
        refresh(true);
    }
    void comboAdd(int id, const Text &s) {
        SendMessageW(controls[id], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
    }
    void rebuildNav() {
        nav = {
            {View::All, 0, L"Все проекты"}, {View::Favorites, 0, L"Избранное"}, {View::Trash, 0, L"Корзина"}};
        for (auto c : db.collections())
            if (!c.removed)
                nav.push_back({View::Collection, c.id, c.title});
        auto list = controls[Nav];
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        int selected = 0;
        for (int i = 0; i < static_cast<int>(nav.size()); ++i) {
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(nav[i].title.c_str()));
            if (nav[i].view == view && nav[i].id == collection)
                selected = i;
        }
        view = nav[selected].view;
        collection = nav[selected].id;
        SendMessageW(list, LB_SETCURSEL, selected, 0);
    }
    int selected() const { return static_cast<int>(SendMessageW(controls.at(Cards), LB_GETCURSEL, 0, 0)); }
    Movie *current() {
        int i = selected() - static_cast<int>(deleted.size());
        return i >= 0 && i < static_cast<int>(movies.size()) ? &movies[i] : nullptr;
    }
    void refresh(bool resetSections = false, int selectId = 0) {
        int previous = selected();
        if (!selectId && current())
            selectId = current()->id;
        if (resetSections) {
            collectionTotals.clear();
            for (const auto &m : db.movies(View::All, 0))
                collectionTotals[m.collection].add(m.progress);
            InvalidateRect(controls[Nav], nullptr, TRUE);
            sections.clear();
            if (view == View::Collection)
                sections = db.sections(collection);
            auto all = db.movies(view, collection);
            for (auto &m : all)
                if (!m.section.empty() &&
                    std::find(sections.begin(), sections.end(), m.section) == sections.end())
                    sections.push_back(m.section);
            SendMessageW(controls[Section], CB_RESETCONTENT, 0, 0);
            comboAdd(Section, L"Все разделы");
            int n = 0;
            for (int i = 0; i < static_cast<int>(sections.size()); ++i) {
                comboAdd(Section, sections[i]);
                if (section == sections[i])
                    n = i + 1;
            }
            SendMessageW(controls[Section], CB_SETCURSEL, n, 0);
            if (!n)
                section.clear();
        }
        movies = db.movies(view, collection, query, section, order);
        deleted.clear();
        if (view == View::Trash && section.empty())
            for (auto c : db.collections())
                if (c.removed &&
                    (query.empty() || FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,
                                                      FIND_FROMSTART | NORM_IGNORECASE, c.title.c_str(), -1,
                                                      query.c_str(), -1, nullptr, nullptr, nullptr, 0) >= 0))
                    deleted.push_back(c);
        auto list = controls[Cards];
        int top = static_cast<int>(SendMessageW(list, LB_GETTOPINDEX, 0, 0));
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        totals = {};
        int sel = -1;
        int length = static_cast<int>(movies.size() + deleted.size());
        for (int i = 0; i < length; ++i) {
            int j = i - static_cast<int>(deleted.size());
            const Text &name = j < 0 ? deleted[i].title : movies[j].title;
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
            if (j >= 0) {
                totals.add(movies[j].progress);
                if (movies[j].id == selectId)
                    sel = i;
            }
        }
        if (sel < 0 && length)
            sel = std::clamp(previous, 0, length - 1);
        SendMessageW(list, LB_SETCURSEL, sel, 0);
        if (top > 0)
            SendMessageW(list, LB_SETTOPINDEX, top, 0);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        ShowWindow(list, length ? SW_SHOW : SW_HIDE);
        toolbar();
        InvalidateRect(h, nullptr, FALSE);
        InvalidateRect(list, nullptr, TRUE);
    }
    void toolbar() {
        Movie *m = current();
        bool trash = view == View::Trash;
        bool active = m && !trash;
        SetWindowTextW(
            controls[Mark],
            trash ? L"Восстановить"
                  : (m && m->progress.watched == m->progress.units ? L"Снять отметку" : L"Просмотрено"));
        EnableWindow(controls[Mark], m || (trash && selected() >= 0));
        EnableWindow(controls[Episodes], active && m->series);
        EnableWindow(controls[Edit], active);
        EnableWindow(controls[More], active);
    }
    void place(int id, int x, int y, int w, int height) {
        MoveWindow(controls[id], px(x), px(y), px(w), px(height), TRUE);
    }
    const wchar_t *guideCaption() const {
        return guideOpen ? L"Свернуть инструкцию  ▴" : L"Открыть инструкцию  ▾";
    }
    int cardsTop(int height) const {
        return 226 + (guideOpen ? std::clamp(height / 4, 105, 220) + 10 : 0);
    }
    void layout() {
        RECT r{};
        GetClientRect(h, &r);
        int w = MulDiv(r.right, 96, dpi), height = MulDiv(r.bottom, 96, dpi);
        int left = side + 24, area = w - left - 24;
        place(Nav, 12, 100, side - 24, height - 220);
        place(AddCollection, 16, height - 103, side - 32, 35);
        place(Manage, 16, height - 57, side - 32, 35);
        place(AddProject, w - 138, 24, 114, 38);
        place(Search, left, 145, area - 298, 30);
        place(Section, w - 310, 145, 143, 300);
        place(Sort, w - 157, 145, 133, 240);
        place(GuideToggle, left, 185, area, 32);
        int top = cardsTop(height);
        if (guideOpen)
            place(GuideText, left, 226, area, top - 236);
        place(Cards, left, top, area, std::max(1, height - top - 74));
        place(Mark, left, height - 57, 141, 36);
        place(Episodes, left + 149, height - 57, 81, 36);
        place(Edit, left + 238, height - 57, 102, 36);
        place(More, left + 348, height - 57, 83, 36);
        InvalidateRect(h, nullptr, TRUE);
    }
    Text title() const {
        for (auto &n : nav)
            if (n.view == view && n.id == collection)
                return n.title;
        return L"Все проекты";
    }
    void background(HDC dc) {
        RECT r;
        GetClientRect(h, &r);
        paint::fill(dc, r, paint::page);
        RECT bar = r;
        bar.right = px(side);
        paint::fill(dc, bar, paint::sidebar);
        int w = MulDiv(r.right, 96, dpi), height = MulDiv(r.bottom, 96, dpi), x = side + 24;
        DrawIconEx(dc, px(17), px(21), LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_ICON)),
                   px(35), px(35), 0, nullptr, DI_NORMAL);
        paint::label(dc, L"List of Films", rect(62, 16, 155, 28), strong, paint::ink);
        paint::label(dc, L"Desktop Edition", rect(62, 43, 150, 18), captionFont, paint::sub);
        paint::label(dc, L"БИБЛИОТЕКА", rect(20, 73, 170, 22), captionFont, paint::sub);
        paint::label(dc, title(), rect(x, 16, w - x - 160, 44), heading, paint::ink);
        Text summary = L"Проектов: " + count(static_cast<int>(movies.size())) + L"    ·    Просмотрено " +
                       ratio(totals) + L" (" +
                       count(totals.units ? static_cast<int>(100LL * totals.watched / totals.units) : 0) +
                       L"%)" + L"    ·    " + duration(totals.watchedMinutes) + L" из " +
                       duration(totals.totalMinutes);
        paint::label(dc, summary, rect(x, 66, w - x - 24, 23), normal, paint::sub);
        paint::meter(dc, rect(x, 100, w - x - 24, 7), totals.watched, totals.units);
        paint::label(dc, L"Поиск", rect(x, 118, 180, 22), captionFont, paint::sub);
        paint::label(dc, L"Раздел", rect(w - 310, 118, 138, 22), captionFont, paint::sub);
        paint::label(dc, L"Порядок", rect(w - 157, 118, 130, 22), captionFont, paint::sub);
        if (movies.empty() && deleted.empty()) {
            Text s = (!query.empty() || !section.empty()) ? L"По вашему запросу ничего не найдено"
                     : view == View::Favorites            ? L"Здесь появятся избранные проекты"
                     : view == View::Trash                ? L"Корзина пуста"
                                                          : L"Добавьте первый фильм или сериал";
            int top = cardsTop(height);
            paint::label(dc, s, rect(x, top, w - x - 24, std::max(1, height - top - 74)), strong, paint::sub,
                         DT_CENTER);
        }
    }
    void draw(DRAWITEMSTRUCT &d) {
        auto dc = d.hDC;
        RECT r = d.rcItem;
        bool chosen = (d.itemState & ODS_SELECTED) != 0;
        if (d.CtlType == ODT_BUTTON) {
            bool primary = d.CtlID == AddProject, disabled = (d.itemState & ODS_DISABLED) != 0;
            paint::fill(dc, r, d.CtlID == AddCollection || d.CtlID == Manage ? paint::sidebar : paint::page);
            paint::box(dc, r,
                       chosen    ? paint::green
                       : primary ? paint::accent
                                 : paint::surface,
                       primary ? paint::accent : paint::line);
            int light = 299 * GetRValue(paint::accent) + 587 * GetGValue(paint::accent) +
                        114 * GetBValue(paint::accent);
            paint::label(dc, controlText(d.hwndItem), r, normal,
                         disabled ? paint::line
                                  : (primary && !chosen && light > 140000 ? paint::page : paint::ink),
                         DT_CENTER);
        } else if (d.itemID != static_cast<UINT>(-1)) {
            int i = static_cast<int>(d.itemID);
            paint::fill(dc, r, d.CtlID == Nav ? paint::sidebar : paint::page);
            if (d.CtlID == Nav && i < static_cast<int>(nav.size())) {
                InflateRect(&r, -px(3), -px(2));
                if (chosen)
                    paint::box(dc, r, paint::selected, paint::line);
                r.left += px(10);
                Text glyph = i == 0 ? L"▤" : i == 1 ? L"☆" : i == 2 ? L"↶" : L"▸";
                RECT icon = r;
                icon.right = icon.left + px(20);
                paint::label(dc, glyph, icon, strong, paint::accent);
                r.left += px(28);
                r.right -= px(7);
                RECT label = r;
                if (nav[i].view == View::Collection) {
                    label.bottom -= px(6);
                    auto t = collectionTotals[nav[i].id];
                    RECT bar = {r.left, r.bottom - px(6), r.right, r.bottom - px(3)};
                    paint::meter(dc, bar, t.watched, t.units);
                }
                paint::label(dc, nav[i].title, label, normal, paint::ink);
            } else if (d.CtlID == Cards)
                drawCard(dc, r, i, chosen);
        }
        if (d.itemState & ODS_FOCUS) {
            RECT focus = d.rcItem;
            InflateRect(&focus, -3, -3);
            DrawFocusRect(dc, &focus);
        }
    }
    void drawCard(HDC dc, RECT r, int i, bool chosen) {
        r.bottom -= px(7);
        r.right -= px(2);
        paint::box(dc, r, chosen ? paint::selected : paint::surface, chosen ? paint::accent : paint::line);
        if (i < static_cast<int>(deleted.size())) {
            r.left += px(18);
            paint::label(dc, L"Коллекция   /   " + deleted[i].title, r, strong, paint::ink);
            return;
        }
        i -= static_cast<int>(deleted.size());
        if (i < 0 || i >= static_cast<int>(movies.size()))
            return;
        if (compact) {
            const auto &m = movies[i];
            r.left += px(14);
            r.right -= px(14);
            RECT name = r;
            name.right -= px(115);
            paint::label(dc, (m.favorite ? L"★  " : L"") + m.title, name, strong, paint::ink);
            RECT progress = r;
            progress.left = progress.right - px(90);
            paint::label(dc, ratio(m.progress), progress, normal, paint::accent, DT_RIGHT);
            return;
        }
        auto &m = movies[i];
        RECT art = {r.left + px(12), r.top + px(10), r.left + px(64), r.bottom - px(10)};
        paint::box(dc, art, paint::green, paint::line, 8);
        bool hasArt = false;
        if (!m.poster.empty()) {
            if (posters.size() > 150)
                posters.clear();
            auto &image = posters[m.poster];
            if (!image) {
                Gdiplus::Bitmap original((dir / L"posters" / m.poster).c_str());
                if (original.GetLastStatus() == Gdiplus::Ok) {
                    image = std::make_unique<Gdiplus::Bitmap>(104, 136);
                    Gdiplus::Graphics target(image.get());
                    auto hdc = target.GetHDC();
                    paint::poster(hdc, original, {0, 0, 104, 136});
                    target.ReleaseHDC(hdc);
                }
            }
            if (image) {
                paint::poster(dc, *image, art);
                hasArt = true;
            }
        }
        if (!hasArt)
            paint::label(dc, m.series ? L"▤" : L"▶", art, strong, paint::accent, DT_CENTER);
        int left = art.right + px(14), right = r.right - px(16), top = r.top;
        int progressWidth = px(105);
        int col = right - progressWidth - px(12);
        RECT a = {left, top + px(8), col, top + px(34)};
        paint::label(dc, (m.favorite ? L"★  " : L"") + m.title, a, strong, paint::ink);
        Text meta = m.series ? L"Сериал" : L"Фильм";
        if (m.year)
            meta += L"   ·   " + count(m.year);
        if (!m.section.empty())
            meta += L"   ·   " + m.section;
        if (m.rating)
            meta += L"   ·   ★ " + count(m.rating);
        a.top += px(26);
        a.bottom += px(26);
        paint::label(dc, meta, a, captionFont, paint::sub);
        Text line = m.genre;
        if (m.minutes) {
            if (!line.empty())
                line += L"   ·   ";
            line += duration(m.minutes) + (m.series ? L" / серия" : L"");
        }
        a.top += px(19);
        a.bottom += px(19);
        paint::label(dc, line, a, captionFont, paint::sub);
        RECT pr = {right - progressWidth, top + px(16), right, top + px(42)};
        paint::label(dc, ratio(m.progress), pr, normal, paint::accent, DT_RIGHT);
        pr.top = top + px(48);
        pr.bottom = pr.top + px(5);
        paint::meter(dc, pr, m.progress.watched, m.progress.units);
    }
    void chooseView() {
        int i = static_cast<int>(SendMessageW(controls[Nav], LB_GETCURSEL, 0, 0));
        if (i < 0)
            return;
        view = nav[i].view;
        collection = nav[i].id;
        section.clear();
        query.clear();
        SetWindowTextW(controls[Search], L"");
        refresh(true);
    }
    bool newCollection() {
        auto name = collectionDialog(h, L"");
        if (!name)
            return false;
        collection = db.saveCollection(0, *name);
        view = View::Collection;
        section.clear();
        query.clear();
        SetWindowTextW(controls[Search], L"");
        rebuildNav();
        refresh(true);
        return true;
    }
    void menu(bool settings) {
        HMENU popup = CreatePopupMenu();
        auto item = [&](int id, const wchar_t *name, UINT flags = 0) {
            AppendMenuW(popup, MF_STRING | flags, id, name);
        };
        if (settings) {
            item(Stats, L"Статистика библиотеки");
            item(Spoilers, L"Скрывать описания до просмотра", spoilers ? MF_CHECKED : 0);
            item(Compact, L"Компактный список", compact ? MF_CHECKED : 0);
            item(Accent, L"Цвет акцента…");
            if (view == View::Collection) {
                AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
                item(NewSection, L"Новый раздел…");
                if (!section.empty()) {
                    item(RenameSection, L"Переименовать выбранный раздел");
                    item(ClearSection, L"Убрать выбранный раздел");
                }
            }
            if (view == View::Collection) {
                AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
                item(Rename, L"Переименовать коллекцию");
                item(RemoveCollection, L"Убрать коллекцию в корзину");
            }
        } else if (auto m = current()) {
            item(Details, L"Карточка проекта");
            item(Favorite, m->favorite ? L"Убрать из избранного" : L"В избранное");
            bool manual =
                view == View::Collection && order == Order::Timeline && section.empty() && query.empty();
            item(Up, L"Выше в хронологии", manual ? 0 : MF_GRAYED);
            item(Down, L"Ниже в хронологии", manual ? 0 : MF_GRAYED);
            AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
            item(Remove, L"Убрать в корзину");
        }
        RECT r;
        GetWindowRect(controls[settings ? Manage : More], &r);
        int cmd = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_BOTTOMALIGN, r.left, r.top, 0, h, nullptr);
        DestroyMenu(popup);
        if (cmd)
            command(cmd, 0);
    }
    void details(const Movie &m) {
        Text s = (m.series ? L"Сериал" : L"Фильм") + Text(L"    ·    ") + ratio(m.progress) + L"\n" +
                 m.section + L"\n";
        if (!m.description.empty()) {
            bool hidden = spoilers && m.progress.watched < m.progress.units;
            if (!hidden || MessageBoxW(h, L"Описание может содержать спойлеры. Показать его?",
                                       m.title.c_str(), MB_YESNO | MB_DEFBUTTON2) == IDYES)
                s += L"\n" + m.description + L"\n";
        }
        if (!m.note.empty())
            s += L"\nЛичная заметка\n" + m.note;
        MessageBoxW(h, s.c_str(), m.title.c_str(), MB_OK);
    }
    void command(int id, int event) {
        if (id == GuideText)
            return;
        if (id == GuideToggle) {
            db.setPreference(L"guideOpen", !guideOpen);
            guideOpen = !guideOpen;
            SetWindowTextW(controls[GuideToggle], guideCaption());
            layout();
            ShowWindow(controls[GuideText], guideOpen ? SW_SHOW : SW_HIDE);
            return;
        }
        if (id == Nav) {
            if (event == LBN_SELCHANGE)
                chooseView();
            return;
        }
        if (id == Cards) {
            if (event == LBN_SELCHANGE)
                toolbar();
            if (event == LBN_DBLCLK)
                command(view == View::Trash ? Mark : current() && current()->series ? Episodes : Details, 0);
            return;
        }
        if (id == Search) {
            if (event == EN_CHANGE) {
                query = controlText(controls[Search]);
                refresh();
            }
            return;
        }
        if (id == Section || id == Sort) {
            if (event != CBN_SELCHANGE)
                return;
            int n = static_cast<int>(SendMessageW(controls[id], CB_GETCURSEL, 0, 0));
            if (id == Section)
                section = n > 0 ? sections.at(n - 1) : L"";
            else
                order = static_cast<Order>(n);
            refresh();
            return;
        }
        if (id == Manage || id == More) {
            menu(id == Manage);
            return;
        }
        if (id == AddCollection) {
            newCollection();
            return;
        }
        if (id == Compact) {
            compact = !compact;
            db.setPreference(L"compact", compact);
            SendMessageW(controls[Cards], LB_SETITEMHEIGHT, 0, px(compact ? 50 : 94));
            refresh();
            return;
        }
        if (id == Accent) {
            static COLORREF custom[16]{};
            CHOOSECOLORW chooser{sizeof(chooser)};
            chooser.hwndOwner = h;
            chooser.lpCustColors = custom;
            chooser.rgbResult = paint::accent;
            chooser.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&chooser)) {
                db.setPreference(L"accent", chooser.rgbResult);
                paint::accent = chooser.rgbResult;
                RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            }
            return;
        }
        if ((id == NewSection || id == RenameSection || id == ClearSection) && view == View::Collection) {
            Text old = id == NewSection ? L"" : section, newName;
            if (id == ClearSection) {
                if (MessageBoxW(h, L"Убрать раздел? Его проекты останутся в коллекции.", section.c_str(),
                                MB_YESNO | MB_DEFBUTTON2) != IDYES)
                    return;
            } else {
                auto result = collectionDialog(h, old, true);
                if (!result)
                    return;
                newName = *result;
                for (const auto &existing : db.sections(collection))
                    if (existing != old &&
                        CompareStringOrdinal(existing.c_str(), -1, newName.c_str(), -1, TRUE) == CSTR_EQUAL) {
                        MessageBoxW(h, L"Раздел с таким названием уже есть.", L"Раздел", MB_OK);
                        return;
                    }
            }
            db.renameSection(collection, old, newName);
            section = newName;
            refresh(true);
            return;
        }
        if (id == Rename && view == View::Collection) {
            auto name = collectionDialog(h, title());
            if (name)
                db.saveCollection(collection, *name);
            rebuildNav();
            refresh();
            return;
        }
        if (id == RemoveCollection && view == View::Collection) {
            db.trashCollection(collection, true);
            view = View::Trash;
            collection = 0;
            rebuildNav();
            refresh(true);
            return;
        }
        if (id == Spoilers) {
            spoilers = !spoilers;
            db.spoilers(spoilers);
            return;
        }
        if (id == Stats) {
            Totals t;
            int films = 0, series = 0;
            for (auto &m : db.movies(View::All, 0)) {
                t.add(m.progress);
                if (m.series)
                    ++series;
                else
                    ++films;
            }
            Text s = L"Фильмов: " + count(films) + L"     Сериалов: " + count(series) +
                     L"\nПросмотрено фильмов и серий: " + ratio(t) + L"\n\nВремя просмотра: " +
                     duration(t.watchedMinutes) + L"\nОсталось: " +
                     duration(t.totalMinutes - t.watchedMinutes);
            MessageBoxW(h, s.c_str(), L"Статистика библиотеки", MB_OK);
            return;
        }
        if (id == AddProject) {
            if (nav.size() == 3 && !newCollection())
                return;
            Movie m;
            m.collection = collection ? collection : nav[3].id;
            m.section = section;
            if (movieDialog(h, db, m, dir)) {
                view = View::Collection;
                collection = m.collection;
                section.clear();
                query.clear();
                SetWindowTextW(controls[Search], L"");
                rebuildNav();
                refresh(true, m.id);
            }
            return;
        }
        if (id == Mark && view == View::Trash) {
            int i = selected();
            if (i < 0)
                return;
            if (i < static_cast<int>(deleted.size()))
                db.trashCollection(deleted[i].id, false);
            else if (auto m = current())
                db.trashMovie(m->id, false);
            rebuildNav();
            refresh(true);
            return;
        }
        Movie *m = current();
        if (!m || view == View::Trash)
            return;
        switch (id) {
        case Mark:
            db.toggleMovie(m->id);
            break;
        case Episodes:
            if (m->series)
                episodeDialog(h, db, *m);
            break;
        case Edit: {
            Movie copy = *m;
            if (movieDialog(h, db, copy, dir))
                posters.clear();
            break;
        }
        case Details:
            details(*m);
            return;
        case Favorite:
            db.favorite(m->id, !m->favorite);
            break;
        case Remove:
            db.trashMovie(m->id, true);
            break;
        case Up:
        case Down:
            db.move(m->id, id == Up ? -1 : 1);
            break;
        default:
            return;
        }
        refresh(true);
    }
};
LRESULT CALLBACK procedure(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto w = reinterpret_cast<Window *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    try {
        if (msg == WM_CREATE) {
            w = static_cast<Window *>(reinterpret_cast<CREATESTRUCT *>(lp)->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));
            w->init(h);
            return 0;
        }
        if (!w)
            return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_GETMINMAXINFO: {
            auto p = reinterpret_cast<MINMAXINFO *>(lp);
            p->ptMinTrackSize = {w->px(836), w->px(520)};
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED)
                w->layout();
            return 0;
        case WM_COMMAND:
            w->command(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            auto dc = BeginPaint(h, &ps);
            w->background(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MEASUREITEM: {
            auto d = reinterpret_cast<MEASUREITEMSTRUCT *>(lp);
            d->itemHeight = w->px(d->CtlID == Nav ? 40 : w->compact ? 50 : 94);
            return TRUE;
        }
        case WM_DRAWITEM:
            w->draw(*reinterpret_cast<DRAWITEMSTRUCT *>(lp));
            return TRUE;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORSTATIC: {
            auto dc = reinterpret_cast<HDC>(wp);
            int id = GetDlgCtrlID(reinterpret_cast<HWND>(lp));
            SetTextColor(dc, paint::ink);
            SetBkColor(dc, id == Nav ? paint::sidebar : id == Cards ? paint::page : paint::surface);
            return reinterpret_cast<LRESULT>(id == Nav ? w->barBrush : id == Cards ? w->bg : w->panel);
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
    } catch (const std::exception &e) {
        showError(h, e);
        if (msg == WM_CREATE)
            return -1;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
} // namespace
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    std::setlocale(LC_CTYPE, "");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return 1;
    int result = 0;
    try {
        std::filesystem::path dir;
        int argc = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (args && argc == 3 && Text(args[1]) == L"--data-dir")
            dir = std::filesystem::absolute(args[2]);
        if (args)
            LocalFree(args);
        if (dir.empty()) {
            PWSTR base{};
            if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
                throw std::runtime_error("LocalAppData unavailable");
            dir = std::filesystem::path(base) / L"ListOfFilmsDesktop";
            CoTaskMemFree(base);
        }
        std::filesystem::create_directories(dir);
        HANDLE lock = CreateFileW((dir / L"session.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (lock == INVALID_HANDLE_VALUE) {
            DWORD cause = GetLastError();
            MessageBoxW(nullptr,
                        cause == ERROR_SHARING_VIOLATION ? L"Эта библиотека уже открыта в другом окне."
                                                         : L"Не удалось открыть папку библиотеки для записи.",
                        L"List of Films", MB_ICONINFORMATION);
            Gdiplus::GdiplusShutdown(token);
            CoUninitialize();
            return 1;
        }
        std::unique_ptr<void, decltype(&CloseHandle)> session(lock, CloseHandle);
        Catalog db(dir / L"library.sqlite3");
        Window win(db, dir);
        WNDCLASSW cls{};
        cls.hInstance = instance;
        cls.lpszClassName = L"ListOfFilmsCppDesktop";
        cls.lpfnWndProc = procedure;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ID_ICON));
        RegisterClassW(&cls);
        UINT dpi = GetDpiForSystem();
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        auto h = CreateWindowW(
            cls.lpszClassName, L"List of Films — Desktop Edition", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
            CW_USEDEFAULT, CW_USEDEFAULT, std::min<int>(MulDiv(1080, dpi, 96), work.right - work.left),
            std::min<int>(MulDiv(720, dpi, 96), work.bottom - work.top), nullptr, nullptr, instance, &win);
        if (!h)
            throw std::runtime_error("Window creation failed");
        ShowWindow(h, show);
        UpdateWindow(h);
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (msg.wParam == 'F') {
                    SetFocus(win.controls[Search]);
                    SendMessageW(win.controls[Search], EM_SETSEL, 0, -1);
                    continue;
                }
                if (msg.wParam == 'N') {
                    SendMessageW(h, WM_COMMAND, AddProject, 0);
                    continue;
                }
            }
            if (msg.message == WM_KEYDOWN && GetFocus() == win.controls[Cards]) {
                int cmd = msg.wParam == VK_SPACE    ? Mark
                          : msg.wParam == VK_RETURN ? (win.view == View::Trash ? Mark : Details)
                          : msg.wParam == VK_DELETE ? Remove
                                                    : 0;
                if (cmd) {
                    SendMessageW(h, WM_COMMAND, cmd, 0);
                    continue;
                }
            }
            if (!IsDialogMessageW(h, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    } catch (const std::exception &e) {
        showError(nullptr, e);
        result = 1;
    }
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    return result;
}
