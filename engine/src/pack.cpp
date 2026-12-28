#include <algorithm>
#include "pack.hpp"

#include <fstream>
#include <optional>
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

uint16_t le16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 1 >= d.size()) throw std::runtime_error("fichier tronqué");
    return static_cast<uint16_t>(d[o] | (d[o + 1] << 8));
}

uint16_t be16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 1 >= d.size()) throw std::runtime_error("fichier tronqué");
    return static_cast<uint16_t>((d[o] << 8) | d[o + 1]);
}

Font load_font(const fs::path& p) {
    const auto d = read_file(p);
    if (d.size() < 10 || std::string(d.begin(), d.begin() + 4) != "FNT1") throw std::runtime_error("police invalide");
    Font f;
    f.height = le16(d, 4);
    const int count = le16(d, 6);
    f.atlas_width = le16(d, 8);
    size_t o = 10;
    for (int i = 0; i < count; ++i, o += 6) f.glyphs.push_back({le16(d, o), le16(d, o + 2), le16(d, o + 4)});
    const size_t n = static_cast<size_t>(f.atlas_width) * f.height;
    if (o + n > d.size()) throw std::runtime_error("police tronquée");
    f.bitmap.assign(d.begin() + o, d.begin() + o + n);
    return f;
}

// Police Atari « Maup » (archive 0 : 7 lignes, archive 1 : 8 lignes) : même en-tête que les polices de maup.exe,
// en big-endian ; +0x4E hauteur, +0x50 nombre de glyphes, +0x5C image (long), +0x60 octets par ligne, +0x62
// table (x, largeur) (long), +0x66 avances (long), relatifs au début de l'en-tête (nom « Maup » en +0x1A).
std::optional<Font> load_atari_font(const fs::path& p) {
    if (!fs::exists(p)) return std::nullopt;
    const auto d = read_file(p);
    static const char kName[] = "Maup";
    const auto it = std::search(d.begin(), d.end(), kName, kName + 4);
    if (it == d.end() || it - d.begin() < 0x1A) return std::nullopt;
    const size_t b = static_cast<size_t>(it - d.begin()) - 0x1A;
    auto l32 = [&](size_t o) { return static_cast<size_t>(be16(d, o)) << 16 | be16(d, o + 2); };
    Font f;
    f.height = be16(d, b + 0x4E);
    const int count = be16(d, b + 0x50);
    const size_t bm = b + l32(b + 0x5C), tab = b + l32(b + 0x62), adv = b + l32(b + 0x66);
    const int row = be16(d, b + 0x60);
    if (f.height < 4 || f.height > 16 || count < 50 || count > 200 || bm + static_cast<size_t>(row) * f.height > d.size())
        return std::nullopt;
    f.atlas_width = row * 8;
    for (int i = 0; i < count; ++i)
        f.glyphs.push_back({be16(d, tab + 4 * i), be16(d, tab + 4 * i + 2), be16(d, adv + 2 * i)});
    f.bitmap.resize(static_cast<size_t>(f.atlas_width) * f.height);
    for (int y = 0; y < f.height; ++y)
        for (int x = 0; x < f.atlas_width; ++x)
            f.bitmap[static_cast<size_t>(y) * f.atlas_width + x] = (d[bm + static_cast<size_t>(y) * row + x / 8] >> (7 - x % 8)) & 1;
    return f;
}

// Animations d'un lieu : entrée 3 de son archive Atari (tools/maupiti/atari/anims.py, docs/architecture.md
// §13). Enregistrements de type 0 : descripteurs (position écran, taille, décalages des images) et une bande
// d'images au format Lankhor.
void load_anims(const std::vector<uint8_t>& d, Room& room) {
    auto w = [&](size_t o) -> unsigned { return o + 1 < d.size() ? (d[o] << 8) | d[o + 1] : 0xFFFF; };
    std::vector<size_t> records;
    for (size_t o = 0; o + 1 < d.size(); o += 2) {
        const unsigned v = w(o);
        if (v == 0) break;
        records.push_back(v - 2);
    }
    const Image& bg = room.image;
    for (size_t r : records) {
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
        for (size_t p : descs) {
            Anim a;
            // programme : entrées de 4 mots jusqu'à FFFF (FFFE = fin de segment)
            std::vector<unsigned> raw;
            while (p + 7 < d.size() && w(p) != 0xFFFF) {
                raw.push_back(w(p));
                a.program.push_back({-1, static_cast<int>(w(p + 2)), static_cast<int>(w(p + 4)),
                                     static_cast<int>(w(p + 6))});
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
        if (!(ss >> r.id >> r.atari_archive >> r.pc_node)) continue;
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
        std::snprintf(name, sizeof name, "%02d_patch.bin", r.id);
        if (fs::exists(dir / "rooms" / name)) {
            const auto p = read_file(dir / "rooms" / name);
            if (p.size() >= 6 && std::equal(p.begin(), p.begin() + 4, "PTC1")) {
                size_t pos = 6;
                const int n = p[4] | (p[5] << 8);
                for (int k = 0; k < n && pos + 8 <= p.size(); ++k) {
                    auto u16 = [&](size_t o) { return p[o] | (p[o + 1] << 8); };
                    Image im;
                    im.x = r.image.x + u16(pos);
                    im.y = r.image.y + u16(pos + 2);
                    im.width = u16(pos + 4);
                    im.height = u16(pos + 6);
                    pos += 8;
                    const size_t len = static_cast<size_t>(im.width) * im.height;
                    if (pos + len > p.size()) break;
                    im.pixels.assign(p.begin() + pos, p.begin() + pos + len);
                    pos += len;
                    r.patches.push_back(std::move(im));
                }
            }
        }
        std::snprintf(name, sizeof name, "arc%02d/entry003.bin", r.atari_archive);
        if (fs::exists(dir / "atari" / name)) load_anims(read_file(dir / "atari" / name), r);
        rooms_.push_back(std::move(r));
    }
    frame_ = decode_image_run(read_file(dir / "ui" / "frame.bin"));
    menubar_ = decode_image(read_file(dir / "ui" / "menubar.bin"));
    title_ = decode_image(read_file(dir / "ui" / "title.bin"));
    if (std::ifstream lf(dir / "lieux.txt"); lf) {
        int res = 0, room = 0;
        while (lf >> res >> room) lieux_.emplace_back(res, room);
    }
    start_ = GameState::from_atari(read_file(dir / "atari" / "arc23" / "entry000.bin"));
    tables_ = LogicTables(read_file(dir / "atari" / "arc09" / "entry000.bin"));
    // polices Atari si présentes (comme la version Atari), sinon celles de maup.exe
    if (auto f = load_atari_font(dir / "atari" / "arc01" / "entry000.bin")) font8_ = std::move(*f);
    else font8_ = load_font(dir / "font8.fnt");
    if (auto f = load_atari_font(dir / "atari" / "arc00" / "entry000.bin")) font7_ = std::move(*f);
    else font7_ = load_font(dir / "font7.fnt");
    const auto t = read_file(dir / "texts.bin");
    if (t.size() < 6 || std::string(t.begin(), t.begin() + 4) != "TXT1") throw std::runtime_error("textes invalides");
    const int n = le16(t, 4);
    size_t o = 6;
    for (int i = 0; i < n; ++i) {
        const int len = le16(t, o);
        o += 2;
        if (o + len > t.size()) throw std::runtime_error("textes tronqués");
        texts_.emplace_back(t.begin() + o, t.begin() + o + len);
        o += len;
    }
}

int Pack::room_for_resource(int res) const {
    for (const auto& [r, room] : lieux_)
        if (r == res) return room;
    return -1;
}

}  // namespace maupiti
