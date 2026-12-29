// Lecture des objets : pages, livres et carnets (Atari $1C75E ; 0x2E52 de la version PC).
#include <algorithm>
#include <array>

#include "game.hpp"
#include "logic/variables.hpp"

namespace maupiti {

using namespace vars;

namespace {
constexpr int kPaper = 3;                           // archive des documents : page, livre, carnet
constexpr int kPageImage = 0, kBookImage = 1, kNotebookImage = 2;
constexpr int kReading = 0x1B6, kNothingToRead = 0x1B7;
// couleurs de l'Atari (la version PC écrit les pages en 5, les carnets en 0 et sur un point de moins en largeur)
constexpr uint8_t kBlack = 0, kPageInk = 11, kNotebookInk = 5;

// Rang de l'objet dans une liste [nombre - 1][objets], -1 : absent
int rank(const LogicTables& t, int list, int object) {
    for (int k = 0; k <= t.word(list, 0); ++k)
        if (t.word(list + 1, k) == object) return k;
    return -1;
}

// Partie k d'une liste dont les tailles sont des mots : {premier, nombre}
std::array<int, 2> part(const LogicTables& t, int sizes, int k) {
    int first = 0;
    for (int i = 0; i < k; ++i) first += t.word(sizes, i);
    return {first, t.word(sizes, k)};
}
}  // namespace

// Faux : l'objet ne se lit pas. `on_paper` : on fouille, l'objet est posé sur le document
logic::Task<bool> Game::read_object(int object, bool on_paper) {
    const LogicTables& t = pack_.tables();
    GameState s = live();
    s.learn(t, 0x1C2, object);
    set_live(s);
    const int start = ticks();
    if (const int page = rank(t, 0x137, object); page >= 0) {
        open_document(kPageImage);
        // second texte (ou motif, si négatif) : ses lettres ressortent en noir dans le premier
        write_document(t.word(0x139, page), 0x1E, 0x1E, 0xC2, true, kPageInk, static_cast<int16_t>(t.word(0x13A, page)));
        if (on_paper) show_item_on_paper(object, true);
        co_await leaf();
    } else if (const int book = rank(t, 0x13B, object); book >= 0) {
        if (on_paper) show_item_on_paper(object, false);
        co_await read_book(book);
    } else if (const int notebook = rank(t, 0x13F, object); notebook >= 0) {
        open_document(kNotebookImage);
        const auto [first, count] = part(t, 0x141, notebook);
        for (int k = first; k < first + count; ++k)
            write_document(t.word(0x142, k), t.word(0x143, k), t.word(0x144, k), t.word(0x145, k), false, kNotebookInk);
        if (on_paper) show_item_on_paper(object, false);
        co_await leaf();
    } else {
        say(3, kNarration, kNothingToRead, true);
        set_ticks(start);
        co_return false;
    }
    set_ticks(start);
    co_return true;
}

void Game::open_document(int image) {
    load_image(kPaper, image);
    call_service(22, {});
    clear_menu_bar();
    draw_logic_image(ds32(kLoaded));
}

void Game::write_document(int id, int x, int y, int width, bool centred, uint8_t ink, int hidden) {
    text(text_base(ds32(kTextTables) + kEndTexts) + id - 1, x, y, width, centred, ink, 8, hidden);
}

// Montre le document préparé, avec son jingle
void Game::show_document() {
    say(0, kNarration, kReading, false);
    call_service(48, {});
    transition(1, 4, -2, 4, 0x0C, 0x13B, 0xC3);
}

logic::Task<> Game::leaf() {
    show_document();
    call_service(37, {});
    co_await wait_click(false);
    call_service(45, {});
}

// Livre : deux pages à la fois ; « page précédente, page suivante, quitter ». Le bouton droit refait le dernier choix.
logic::Task<> Game::read_book(int book) {
    enum { kPrevious, kNext, kQuit };
    const LogicTables& t = pack_.tables();
    const auto [first, count] = part(t, 0x13D, book);
    int page = 0;
    auto draw = [&](int right_width) {
        draw_logic_image(ds32(kLoaded));
        write_document(t.word(0x13E, first + page), 0x1E, 0x19, 0x5F, true, kBlack);
        write_document(t.word(0x13E, first + page + 1), 0x8A, 0x19, right_width, true, kBlack);
    };
    call_service(22, {});
    load_image(kPaper, kBookImage);
    draw(0x53);
    show_document();
    show_titles(Titles::Book);
    call_service(37, {});
    set_ds16(kLastBookTitle, -1);
    do {
        set_ds16(kBookTitle, -1);
        logic::Host::Input in;
        while (true) {
            in = host_.read_input();
            set_ds16(kMouseX, in.x);
            set_ds16(kMouseY, in.y);
            if (in.y < 0x0C)                        // le titre survolé reste choisi, même si la souris s'en éloigne
                for (int k = kPrevious; k <= kQuit; ++k)
                    if (in.x > t.word(0x14F, 2 * k) && in.x < t.word(0x14F, 2 * k) + t.word(0x14F, 2 * k + 1)) {
                        set_ds16(kBookTitle, k);
                        break;
                    }
            if (in.button) break;
            co_await runner_.next_slice();
        }
        if (in.button == 2 && ds16(kLastBookTitle) != -1) set_ds16(kBookTitle, ds16(kLastBookTitle));
        const int title = ds16(kBookTitle);
        if (title != -1) set_ds16(kLastBookTitle, title);
        const int to = title == kPrevious ? page - 2 : title == kNext ? page + 2 : page;
        if (to == page || to < 0 || to >= count) continue;
        page = to;
        call_service(22, {});
        draw(0x56);
        transition(1, 4, -2, 4, 0x0C, 0x103, 0xAE);
        call_service(37, {});
    } while (ds16(kBookTitle) != kQuit);
    call_service(45, {});
}

// Lettres d'un message caché dans un texte : celles d'un autre texte, dans l'ordre où elles y viennent, ou un motif
// (-1 à -15 : les feuilles que le piano imprime pour un air sans message ; Atari $13A34)
std::vector<uint8_t> Game::hidden_letters(const std::vector<uint8_t>& text, int hidden) {
    static constexpr uint8_t kStart[16] = {98, 34, 9, 78, 66, 14, 69, 12, 72, 76, 10, 3, 24, 0, 88, 0};
    // deux boucles de 64 écarts entre lettres marquées
    static constexpr uint8_t kGaps[2][64] = {
        {4, 1, 2, 2, 0, 1, 3, 2, 4, 1, 2, 2, 0, 1, 1, 3, 1, 1, 1, 1, 2, 1, 2, 1, 2, 1, 1, 3, 2, 0, 2, 1,
         3, 2, 2, 2, 2, 1, 2, 1, 5, 1, 1, 2, 0, 2, 1, 2, 4, 1, 3, 0, 2, 0, 3, 1, 1, 1, 2, 2, 3, 0, 5, 4},
        {1, 2, 1, 0, 3, 1, 0, 2, 3, 1, 0, 1, 2, 3, 1, 3, 2, 0, 1, 1, 1, 1, 2, 1, 2, 1, 1, 2, 0, 0, 1, 0,
         2, 3, 1, 2, 2, 0, 4, 1, 3, 2, 2, 2, 0, 2, 1, 3, 7, 5, 3, 0, 1, 1, 4, 2, 4, 0, 0, 10, 3, 2, 0, 0}};
    constexpr uint8_t kSpace = 0x4C, kTab = 0x4D, kLastGlyph = 0x63;
    std::vector<uint8_t> marks(text.size());
    if (hidden > 0) {
        const auto& letters = pack_.texts()[static_cast<size_t>(text_base(ds32(kTextTables) + kEndTexts) + hidden - 1)];
        size_t next = 0;
        for (size_t k = 0; k < text.size() && next < letters.size(); ++k)
            if (text[k] <= kLastGlyph && text[k] != kTab && text[k] == letters[next]) { marks[k] = 1; ++next; }
        return marks;
    }
    const int start = kStart[-hidden - 1];
    const auto& gaps = kGaps[start > 64];
    size_t at = static_cast<size_t>(start > 64 ? start - 66 : start);
    int left = gaps[at++ % 64];
    for (size_t k = 0; k < text.size(); ++k)
        if (text[k] <= kLastGlyph && text[k] != kTab && text[k] != kSpace && --left < 0) { marks[k] = 1; left = gaps[at++ % 64]; }
    return marks;
}

}  // namespace maupiti
