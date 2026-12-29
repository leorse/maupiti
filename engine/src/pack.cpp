#include <algorithm>
#include "pack.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace maupiti {
namespace fs = std::filesystem;

std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("fichier introuvable : " + p.string());
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

namespace {

uint16_t be16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 1 >= d.size()) throw std::runtime_error("fichier tronqué");
    return static_cast<uint16_t>((d[o] << 8) | d[o + 1]);
}

// Police Atari « Maup » (archive 0 : 7 lignes, archive 1 : 8 lignes) : +0x4E hauteur, +0x50 nombre de glyphes, +0x5C image (long), +0x60 octets par ligne, +0x62
// table (x, largeur) (long), +0x66 avances (long), relatifs au début de l'en-tête (nom « Maup » en +0x1A).
Font load_atari_font(const fs::path& p) {
    const auto d = read_file(p);
    static const char kName[] = "Maup";
    const auto it = std::search(d.begin(), d.end(), kName, kName + 4);
    if (it == d.end() || it - d.begin() < 0x1A) throw std::runtime_error("police introuvable : " + p.string());
    const size_t b = static_cast<size_t>(it - d.begin()) - 0x1A;
    auto l32 = [&](size_t o) { return static_cast<size_t>(be16(d, o)) << 16 | be16(d, o + 2); };
    Font f;
    f.height = be16(d, b + 0x4E);
    const int count = be16(d, b + 0x50);
    const size_t bm = b + l32(b + 0x5C), tab = b + l32(b + 0x62), adv = b + l32(b + 0x66);
    const int row = be16(d, b + 0x60);
    if (f.height < 4 || f.height > 16 || count < 50 || count > 200 || bm + static_cast<size_t>(row) * f.height > d.size())
        throw std::runtime_error("police invalide : " + p.string());
    f.atlas_width = row * 8;
    for (int i = 0; i < count; ++i)
        f.glyphs.push_back({be16(d, tab + 4 * i), be16(d, tab + 4 * i + 2), be16(d, adv + 2 * i)});
    f.bitmap.resize(static_cast<size_t>(f.atlas_width) * f.height);
    for (int y = 0; y < f.height; ++y)
        for (int x = 0; x < f.atlas_width; ++x)
            f.bitmap[static_cast<size_t>(y) * f.atlas_width + x] = (d[bm + static_cast<size_t>(y) * row + x / 8] >> (7 - x % 8)) & 1;
    return f;
}

// Textes : longueurs (archive 7, un mot par texte), messages en codes de 5 bits (archive 8 ; 0 = fin ; 30 et 31 : le code
// suivant est lu dans le 2e ou 3e alphabet), alphabets de l'archive 0 ($13EC9 ; Atari $13910)
std::vector<std::vector<uint8_t>> load_atari_texts(const fs::path& atari) {
    constexpr size_t kLibrary = 0xB66C, kAlphabet = 0x13EC9 - kLibrary, kLetters[] = {0, 29, 59}, kAlphabetSize = 88;
    constexpr size_t kTexts = 1589, kPadded = 235;  // ce groupe (noms des objets) commence à une adresse paire
    const auto library = read_file(atari / "arc00" / "entry000.bin"), lengths = read_file(atari / "arc07" / "entry000.bin"),
               body = read_file(atari / "arc08" / "entry000.bin");
    if (library.size() < kAlphabet + kAlphabetSize || library[kAlphabet] != 0x4C) throw std::runtime_error("alphabet Atari introuvable");
    std::vector<std::vector<uint8_t>> texts;
    size_t at = 0;
    for (size_t k = 0; k < kTexts; ++k) {
        const size_t size = be16(lengths, 2 * k);
        if (k == kPadded) at += at % 2;
        if (at + size > body.size()) throw std::runtime_error("textes Atari tronqués");
        size_t bit = 8 * at;
        at += size;
        auto code = [&]() -> size_t {               // 0 (fin) s'il ne reste pas 5 bits
            if (bit + 5 > 8 * at) return 0;
            size_t v = 0;
            for (int n = 0; n < 5; ++n, ++bit) v = v << 1 | ((body[bit >> 3] >> (7 - (bit & 7))) & 1);
            return v;
        };
        auto& glyphs = texts.emplace_back();
        while (size_t c = code()) {
            const size_t base = c >= 30 ? kLetters[c - 29] : 0;
            if (c >= 30 && !(c = code())) break;
            const size_t letter = base + c - 1;
            glyphs.push_back(letter < kAlphabetSize ? library[kAlphabet + letter] : 0);
        }
    }
    return texts;
}

// Animations d'un lieu : entrée 3 de son archive Atari (tools/maupiti/atari/anims.py, docs/architecture.md
// §13). Enregistrements de type 0 : descripteurs (position écran, taille, décalages des images) et une bande
// d'images au format Lankhor.

// Premier plan d'un lieu (Atari $1449A) : x, y (depuis la ligne 12), largeur - 1, hauteur - 1, puis un octet d'état
// et des longueurs alternées caché / visible. Renvoie la position de la suite.
size_t load_front(const std::vector<uint8_t>& d, size_t o, Room& room) {
    auto w = [&](size_t p) -> int { return p + 1 < d.size() ? (d[p] << 8) | d[p + 1] : 0; };
    auto next = [&] { return o < d.size() ? d[o++] : uint8_t{0}; };
    const int x0 = w(o), y0 = 12 + w(o + 2), width = w(o + 4) + 1, height = w(o + 6) + 1;
    o += 8;
    if (room.front.empty()) room.front.assign(320 * 200, 0);
    bool hidden = next() != 0;
    int run = next();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const int X = x0 + x, Y = y0 + y;
            if (hidden && X < 320 && Y < 200) room.front[static_cast<size_t>(Y) * 320 + X] = 1;
            if (--run <= 0) { run = next(); hidden = !hidden; }
        }
    return o & ~size_t{1};                          // une longueur lue d'avance, puis adresse paire
}

// Sprites d'un enregistrement de type 2, 6 ou 10 (Atari $12A10, $12A24, $12A30), à la position `r`
void load_walkers(const std::vector<uint8_t>& d, size_t r, Room& room, int& slot) {
    auto w = [&](size_t p) -> int { return p + 1 < d.size() ? (d[p] << 8) | d[p + 1] : 0xFFFF; };
    auto sw = [&](size_t p) { return static_cast<int>(static_cast<int16_t>(w(p))); };
    std::vector<RoomSprite> sprites;
    std::vector<std::vector<int>> images;           // emplacements dans la bande (octets, 160 par ligne)
    size_t o = r + 6;
    for (; o + 1 < d.size() && !(w(o) & 0x8000); o += 2) {
        size_t p = o + static_cast<size_t>(w(o));
        RoomSprite s;
        s.slot = slot++;
        s.loops = w(p) != 0;
        s.x = sw(p + 8);
        s.y = sw(p + 10);
        s.height = w(p + 14) + 1;
        for (p += 16; p + 1 < d.size() && w(p) != 0xFFFF; p += 14)
            s.path.push_back({w(p), w(p + 2), sw(p + 4), sw(p + 6), sw(p + 8), sw(p + 10), sw(p + 12)});
        p += 2;
        // tables : décalages comptés depuis les entrées recopiées par le jeu (18 octets chacune, puis un mot long)
        const int tables_at = static_cast<int>(s.path.size()) * 18 + 4;
        for (; p + 3 < d.size(); p += 4) {
            const bool end = w(p) & 0x8000;
            s.frames.push_back({end ? -1 : w(p) / 10, end ? 0 : w(p + 2)});
            if (end && w(p + 4) & 0x8000) break;
        }
        bool ok = !s.path.empty() && s.path[0].delay != RoomSprite::kMarker;
        for (auto& e : s.path) {
            if (e.delay == RoomSprite::kMarker) continue;
            e.table = (e.table - tables_at) / 4;
            e.start = e.start > 0 ? (e.start - tables_at) / 4 : -1;
            const int n = static_cast<int>(s.frames.size());
            if (e.table < 0 || e.table >= n || e.start >= n || s.frames[static_cast<size_t>(e.table)].row < 0) ok = false;
        }
        auto& list = images.emplace_back();
        for (p += 8; p + 1 < d.size() && !(w(p) & 0x8000); p += 4) list.push_back(w(p));
        sprites.push_back(std::move(s));
        if (!ok) sprites.back().path.clear();
    }
    o += 2;
    size_t at = o + static_cast<size_t>(w(o));
    at = w(at) == 0xFFFF ? at + 2 : load_front(d, at, room);
    if (at >= d.size()) return;
    Image strip;
    try {
        strip = decode_image(std::span<const uint8_t>(d).subspan(at));
    } catch (const std::exception&) {
        return;
    }
    // $10D36 : les images sont mises bout à bout ; la couleur 4 y est transparente
    auto rows = std::make_shared<std::vector<std::array<uint8_t, 16>>>();
    for (size_t k = 0; k < sprites.size(); ++k)
        for (const int off : images[k])
            for (int y = 0; y < sprites[k].height; ++y) {
                auto& row = rows->emplace_back();
                for (int x = 0; x < 16; ++x) {
                    const int sx = off % 160 / 8 * 16 + x - strip.x, sy = off / 160 + y - strip.y;
                    uint8_t v = 16;
                    if (sx >= 0 && sy >= 0 && sx < strip.width && sy < strip.height)
                        v = strip.pixels[static_cast<size_t>(sy) * strip.width + sx];
                    row[static_cast<size_t>(x)] = v == 4 || v == strip.transparent || v > 15 ? 16 : v;
                }
            }
    for (auto& s : sprites) {
        if (s.path.empty()) continue;
        s.rows = rows;
        room.walkers.push_back(std::move(s));
    }
}

void load_anims(const std::vector<uint8_t>& d, Room& room) {
    auto w = [&](size_t o) -> unsigned { return o + 1 < d.size() ? (d[o] << 8) | d[o + 1] : 0xFFFF; };
    std::vector<size_t> records;
    for (size_t o = 0; o + 1 < d.size(); o += 2) {
        const unsigned v = w(o);
        if (v == 0) break;
        records.push_back(v - 2);
    }
    for (size_t r : records) {                      // type 14 : éléments mobiles ($1262E, docs/architecture.md §13)
        if (r + 6 > d.size() || w(r) != 0x0E) continue;
        size_t o = r + 4;
        for (; !(w(o) & 0x8000); o += 2) room.movers.push_back(w(o));
        for (o += 2; !(w(o) & 0x8000); o += 2) {
            const int hour = static_cast<int>(w(o));
            for (o += 2; !(w(o) & 0x8000); o += 4) room.moves.push_back({hour, static_cast<int>(w(o)), static_cast<int>(w(o + 2))});
        }
    }
    const Image& bg = room.image;
    int slot = 0;
    for (size_t r : records) {
        if (r + 8 <= d.size() && (w(r) == 2 || w(r) == 6 || w(r) == 10)) load_walkers(d, r, room, slot);
        if (r + 8 > d.size() || w(r) != 0) continue;
        const unsigned work_size = w(r + 2);
        size_t o = r + 6;
        std::vector<size_t> descs;
        while (o + 1 < d.size()) {
            const unsigned v = w(o);
            o += 2;
            if (v & 0x8000) break;
            descs.push_back(o - 2 + v);
        }
        const int first_slot = slot;
        slot += static_cast<int>(descs.size());
        const size_t img_at = o + w(o);
        if (img_at >= d.size()) continue;
        Image strip;
        try {
            strip = decode_image(std::span<const uint8_t>(d).subspan(img_at));
        } catch (const std::exception&) {
            continue;
        }
        // espace de travail du jeu : comme l'écran, 160 octets par ligne ; chaque emplacement reçoit d'abord le
        // décor à l'écran ($128C8), puis la bande est décodée par-dessus à sa position (strip.x, strip.y)
        constexpr int row_bytes = 160;
        auto work = std::make_unique<Image>();
        work->width = 320;
        work->height = std::max<int>(static_cast<int>(work_size / row_bytes) + 1, strip.y + strip.height);
        std::vector<Anim> anims;
        struct Slot { int wx, wy, sx, sy, w, h; };
        std::vector<Slot> slots;
        for (const size_t& desc : descs) {
            size_t p = desc;
            Anim a;
            a.slot = first_slot + static_cast<int>(&desc - descs.data());
            // programme : entrées de 4 mots jusqu'à FFFF (FFFE = fin de segment)
            std::vector<unsigned> raw;
            while (p + 7 < d.size() && w(p) != 0xFFFF) {
                raw.push_back(w(p));
                a.program.push_back({-1, static_cast<int>(w(p + 2)), static_cast<int>(w(p + 4)),
                                     static_cast<int16_t>(w(p + 6))});       // négatif : jouée une fois
                p += 8;
            }
            p += 2;
            // tables : recopiées par le jeu juste après les entrées (10 octets chacune) et un mot long FFFFFFFF ;
            // le premier mot d'une entrée en est le décalage depuis le début des entrées recopiées
            const unsigned tables_at = static_cast<unsigned>(a.program.size()) * 10 + 4;
            while (p + 1 < d.size() && !(w(p) == 0xFFFF && !a.tables.empty() && a.tables.back() == 0xFFFF)) {
                a.tables.push_back(static_cast<uint16_t>(w(p)));
                p += 2;
            }
            p += 2;
            for (size_t k = 0; k < a.program.size(); ++k) {
                if (raw[k] == 0xFFFE || raw[k] < tables_at || (raw[k] - tables_at) % 2) continue;
                const size_t t = (raw[k] - tables_at) / 2;
                if (t < a.tables.size()) a.program[k].table = static_cast<int>(t);
            }
            if (p + 5 >= d.size()) continue;
            const unsigned scr = w(p), wb = w(p + 2), h = w(p + 4);
            p += 6;
            a.x = static_cast<int>((scr % row_bytes) / 8 * 16);
            a.y = static_cast<int>(scr / row_bytes);
            a.width = static_cast<int>((wb + 1) * 16);
            a.height = static_cast<int>(h + 1);
            std::vector<Image> frames;
            for (; p + 1 < d.size() && !(w(p) & 0x8000); p += 2) {
                const unsigned off = w(p);
                const int wx = static_cast<int>(off % row_bytes) / 8 * 16, wy = static_cast<int>(off / row_bytes);
                slots.push_back({wx, wy, a.x, a.y, a.width, a.height});
                work->height = std::max(work->height, wy + a.height);
                // visionneuse : seuls les emplacements couverts par la bande sont des images ; les autres sont des
                // tampons de sauvegarde du fond
                const int fx = wx - strip.x, fy = wy - strip.y;
                if (fy >= strip.height || fx >= strip.width || fy + static_cast<int>(h) < 0) continue;
                Image f;
                f.x = a.x;
                f.y = a.y;
                f.width = a.width;
                f.height = a.height;
                f.transparent = strip.transparent;
                f.pixels.assign(static_cast<size_t>(f.width) * f.height, 16);
                for (int y = 0; y < f.height; ++y)
                    for (int x = 0; x < f.width; ++x) {
                        const int sx = fx + x, sy = fy + y;
                        if (sx >= 0 && sy >= 0 && sx < strip.width && sy < strip.height)
                            f.pixels[static_cast<size_t>(y) * f.width + x] =
                                strip.pixels[static_cast<size_t>(sy) * strip.width + sx];
                    }
                frames.push_back(std::move(f));
            }
            if (!frames.empty()) room.anims.push_back(std::move(frames));
            if (!a.program.empty()) anims.push_back(std::move(a));
        }
        work->pixels.assign(static_cast<size_t>(work->width) * work->height, 0);
        auto put = [&](int x, int y, uint8_t v) {
            if (x >= 0 && y >= 0 && x < work->width && y < work->height)
                work->pixels[static_cast<size_t>(y) * work->width + x] = v;
        };
        for (const Slot& s : slots)
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x) {
                    const int bx = s.sx + x - bg.x, by = s.sy + y - bg.y;
                    uint8_t v = 0;
                    if (bx >= 0 && by >= 0 && bx < bg.width && by < bg.height) {
                        v = bg.pixels[static_cast<size_t>(by) * bg.width + bx];
                        if (v > 15) v = 0;
                    }
                    put(s.wx + x, s.wy + y, v);
                }
        for (int y = 0; y < strip.height; ++y)
            for (int x = 0; x < strip.width; ++x) {
                const uint8_t v = strip.pixels[static_cast<size_t>(y) * strip.width + x];
                if (v != strip.transparent && v <= 15) put(strip.x + x, strip.y + y, v);
            }
        for (Anim& a : anims) {
            a.work = work.get();
            room.programs.push_back(std::move(a));
        }
        room.workspaces.push_back(std::move(work));
    }
}

}  // namespace

Pack::Pack(const fs::path& dir) {
    std::ifstream list(dir / "rooms.txt");
    if (!list) throw std::runtime_error("paquet introuvable : " + (dir / "rooms.txt").string());
    std::string line;
    while (std::getline(list, line)) {
        std::istringstream ss(line);
        Room r;
        if (!(ss >> r.id >> r.atari_archive)) continue;
        char name[32];
        std::snprintf(name, sizeof name, "%02d_room.bin", r.id);
        const auto d = read_file(dir / "rooms" / name);
        for (int i = 0; i < 16; ++i) {
            r.pal_a[i] = be16(d, 2 * i);
            r.pal_b[i] = be16(d, 32 + 2 * i);
        }
        r.image = decode_image(std::span<const uint8_t>(d).subspan(64));
        std::snprintf(name, sizeof name, "%02d_sprites.bin", r.id);
        if (fs::exists(dir / "rooms" / name)) {
            const auto s = read_file(dir / "rooms" / name);
            r.sprites = decode_image_run(s);
        }
        std::snprintf(name, sizeof name, "arc%02d/entry003.bin", r.atari_archive);
        if (fs::exists(dir / "atari" / name)) load_anims(read_file(dir / "atari" / name), r);
        rooms_.push_back(std::move(r));
    }
    frame_ = decode_image_run(read_file(dir / "ui" / "frame.bin"));
    menubar_ = decode_image(read_file(dir / "ui" / "menubar.bin"));
    title_ = decode_image(read_file(dir / "ui" / "title.bin"));
    const auto archives = read_file(dir / "atari" / "map.bin");
    for (int res = 0; res <= LogicTables::kRooms && res < static_cast<int>(archives.size()); ++res)
        for (size_t k = 0; k < rooms_.size(); ++k)
            if (rooms_[k].atari_archive == archives[static_cast<size_t>(res)]) lieux_.emplace_back(res, static_cast<int>(k));
    start_ = GameState::from_atari(read_file(dir / "atari" / "arc23" / "entry000.bin"));
    tables_ = LogicTables(read_file(dir / "atari" / "arc09" / "entry000.bin"));
    font8_ = load_atari_font(dir / "atari" / "arc01" / "entry000.bin");
    font7_ = load_atari_font(dir / "atari" / "arc00" / "entry000.bin");
    texts_ = load_atari_texts(dir / "atari");
}

int Pack::room_for_resource(int res) const {
    for (const auto& [r, room] : lieux_)
        if (r == res) return room;
    return -1;
}

}  // namespace maupiti
