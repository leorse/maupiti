// Construction du dossier de données (portage de tools/convert_atari.py et tools/build_pack.py) :
//
//   rooms.txt               une ligne par lieu : « <id> <archive Atari> <lieu PC ou -> »
//   rooms/NN_room.bin       entrée Atari brute : palettes A et B, puis décor (palette C intégrée)
//   rooms/NN_sprites.bin    banque de sprites Atari brute (si présente)
//   rooms/NN_patch.bin      « PTC1 », u16 nb, puis nb × (u16 x, y, l, h + l*h indices de palette Atari) : zones
//                           réservées en noir sur Atari, remplies avec le dessin fixe du décor PC
//   lieux.txt               « <ressource> <lieu> » : n° de ressource décor de la logique -> rang dans rooms.txt
//   ui/*.bin                titre, cadre et barre de menu (images Lankhor, archive Atari 10)
//   font8.fnt, font7.fnt    « FNT1 », u16 hauteur, u16 nb, u16 largeur, nb × (u16 x, largeur, avance), pixels 0/1
//   texts.bin               « TXT1 », u16 nb, puis pour chaque texte : u16 longueur, indices de glyphes
//   atari/arcNN/entryKKK.bin, atari/map.bin    archives Atari (son, médias, animations) et table du chargeur
//   pc/                     logique de la version PC exécutée par src/logic
//   fichiers.txt            « <taille> <chemin> » de tout ce qui précède, écrit en dernier : témoin d'extraction complète
#include "extract.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>

#include "lankhor_image.hpp"
#include "originals.hpp"
#include "pack.hpp"

namespace maupiti {
namespace fs = std::filesystem;
using namespace originals;

namespace {

constexpr const char* kManifest = "fichiers.txt";
using Files = std::map<std::string, Bytes>;         // chemin relatif au dossier de données -> contenu

uint16_t le16(View d, size_t o) {
    if (o + 2 > d.size()) throw std::runtime_error("données tronquées");
    return static_cast<uint16_t>(d[o] | (d[o + 1] << 8));
}
uint16_t be16(View d, size_t o) {
    const uint16_t v = le16(d, o);
    return static_cast<uint16_t>((v << 8) | (v >> 8));
}
void put16(Bytes& out, size_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}
Bytes tag(const char* name) { return Bytes(name, name + 4); }
Bytes to_bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

template <class... A> std::string format(const char* fmt, A... args) {
    char b[64];
    std::snprintf(b, sizeof b, fmt, args...);
    return b;
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// --- recherche des fichiers d'origine ---------------------------------------------------------------------------

const std::vector<std::string> kPcFiles = {"MAUP.EXE", "MAUPITI1.EXE", "G1.CON", "G2.CON", "G3.CON", "G4.CON",
                                           "G5.CON",   "G6.CON",       "DEMOFR.MAU"};

struct Originals {
    std::optional<Disk> disk1, disk2;
    std::map<std::string, Bytes> pc;                // par nom en majuscules
    std::vector<std::string> pc_missing = kPcFiles;
};

// Les disquettes sont reconnues à leur contenu, la version PC aux noms de ses fichiers (casse indifférente).
// S'il y a plusieurs jeux de disquettes, celui qui a le moins de pistes abîmées est retenu.
Originals find_originals(const std::vector<fs::path>& sources) {
    std::map<fs::path, std::map<std::string, fs::path>> dirs;       // dossier -> fichiers utiles
    std::vector<fs::path> order;                                    // dossiers, dans l'ordre des sources
    for (const auto& root : sources) {
        std::error_code ec;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        std::set<fs::path> found;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (!it->is_regular_file(file_ec)) continue;
            const std::string name = upper(it->path().filename().string());
            if (!name.ends_with(".STX") && std::find(kPcFiles.begin(), kPcFiles.end(), name) == kPcFiles.end()) continue;
            const fs::path dir = it->path().parent_path();
            dirs[dir][name] = it->path();
            found.insert(dir);
        }
        for (const auto& d : found)
            if (std::find(order.begin(), order.end(), d) == order.end()) order.push_back(d);
    }

    Originals out;
    int best = -1;
    std::optional<Disk> spare[2];                   // disquettes trouvées seules dans leur dossier
    for (const auto& dir : order) {
        const auto& files = dirs[dir];
        std::vector<std::string> missing;
        for (const auto& n : kPcFiles)
            if (!files.contains(n)) missing.push_back(n);
        if (missing.size() < out.pc_missing.size()) {
            out.pc_missing = missing;
            out.pc.clear();
            for (const auto& n : kPcFiles)
                if (const auto f = files.find(n); f != files.end()) out.pc[n] = read_file(f->second);
        }
        std::optional<Disk> pair[2];
        for (const auto& [name, path] : files) {
            if (!name.ends_with(".STX")) continue;
            try {
                Disk d = read_disk(read_file(path));
                auto& slot = pair[d.number - 1];
                if (!slot || d.bad_tracks < slot->bad_tracks) slot = std::move(d);
            } catch (const std::runtime_error& e) {
                std::fprintf(stderr, "%s ignoré : %s\n", path.string().c_str(), e.what());
            }
        }
        if (pair[0] && pair[1]) {
            const int bad = pair[0]->bad_tracks + pair[1]->bad_tracks;
            if (best < 0 || bad < best) {
                best = bad;
                out.disk1 = std::move(pair[0]);
                out.disk2 = std::move(pair[1]);
            }
        } else {
            for (int i = 0; i < 2; ++i)
                if (pair[i] && (!spare[i] || pair[i]->bad_tracks < spare[i]->bad_tracks)) spare[i] = std::move(pair[i]);
        }
    }
    if (best < 0) {
        out.disk1 = std::move(spare[0]);
        out.disk2 = std::move(spare[1]);
    }
    return out;
}

// --- correspondance entre lieux Atari et PC ---------------------------------------------------------------------

using Geometry = std::vector<std::array<int, 4>>;   // x, y, largeur, hauteur de chaque sprite

struct PcRoom {
    std::string path;
    int group = 0, rank = 0;                        // Gn.CON, rang du lieu dans le fichier
    View data;
    Geometry sprites;
};

struct AtariRoom {
    int archive = 0;
    const PcRoom* pc = nullptr;
};

Geometry geometry(View bank) {
    Geometry g;
    for (const Image& im : decode_image_run(bank)) g.push_back({im.x, im.y, im.width, im.height});
    return g;
}

// Proportion de sprites de même place et de même taille, à quelques pixels près.
double geometry_score(const Geometry& a, const Geometry& b) {
    if (a.empty() || b.empty()) return 0;
    const auto near = std::count_if(a.begin(), a.end(), [&](const auto& s) {
        return std::any_of(b.begin(), b.end(), [&](const auto& t) {
            return std::abs(s[0] - t[0]) <= 4 && std::abs(s[1] - t[1]) <= 4 && std::abs(s[2] - t[2]) <= 6 &&
                   std::abs(s[3] - t[3]) <= 6;
        });
    });
    return static_cast<double>(near) / static_cast<double>(std::max(a.size(), b.size()));
}

Image room_image(View room) { return decode_image(room.subspan(64)); }

// Nombre de couleurs communes aux palettes A, B et C, + 20 si les décors ont la même taille.
int palette_score(View a, View b) {
    const Image ia = room_image(a), ib = room_image(b);
    int same = ia.width == ib.width && ia.height == ib.height ? 20 : 0;
    for (size_t i = 0; i < 32; ++i) same += be16(a, 2 * i) == be16(b, 2 * i);
    for (size_t i = 0; i < 16; ++i) same += (*ia.palette)[i] == (*ib.palette)[i];
    return same;
}

void collect_pc_rooms(const Node& node, int group, std::vector<PcRoom>& out) {
    for (const Node& c : node.children) {
        if (c.kind == Kind::Room) {
            const bool bank = node.children.size() > 1 && node.children[1].kind == Kind::Images;
            out.push_back({c.path, group, 0, c.data, bank ? geometry(node.children[1].data) : Geometry{}});
        }
        collect_pc_rooms(c, group, out);
    }
}

std::vector<PcRoom> read_pc_rooms(const Originals& src) {
    std::vector<PcRoom> all;
    for (int g = 1; g <= 6; ++g) {
        const std::string name = "G" + std::to_string(g);
        const Bytes& con = src.pc.at(name + ".CON");
        std::vector<PcRoom> rooms;
        collect_pc_rooms(parse_con(name, con), g, rooms);
        // les vues pointent dans le fichier : l'ordre des adresses est celui du fichier
        std::sort(rooms.begin(), rooms.end(), [](const PcRoom& a, const PcRoom& b) { return a.data.data() < b.data.data(); });
        for (size_t i = 0; i < rooms.size(); ++i) rooms[i].rank = static_cast<int>(i);
        all.insert(all.end(), rooms.begin(), rooms.end());
    }
    return all;
}

std::vector<AtariRoom> match_rooms(const Archives& atari, const std::vector<PcRoom>& pc_rooms) {
    std::vector<AtariRoom> rooms;
    for (const auto& [arc, entries] : atari.entries)
        if (const auto e = entries.find(0); e != entries.end() && classify(e->second) == Kind::Room) rooms.push_back({arc});

    // 1) géométrie des sprites : identique (score 1) = correspondance sûre, doublons permis ; sinon appariement
    //    unique, meilleurs scores d'abord
    std::vector<std::tuple<double, int, std::string, AtariRoom*, const PcRoom*>> pairs;
    for (AtariRoom& r : rooms) {
        const auto& entries = atari.entries.at(r.archive);
        const auto bank = entries.find(1);
        if (bank == entries.end()) continue;
        const Geometry geo = geometry(bank->second);
        for (const PcRoom& p : pc_rooms)
            if (const double s = geometry_score(geo, p.sprites); s >= 0.5) pairs.emplace_back(s, r.archive, p.path, &r, &p);
    }
    std::sort(pairs.rbegin(), pairs.rend());
    std::set<const PcRoom*> used;
    for (const auto& [score, arc, path, room, pc] : pairs) {
        if (room->pc || (score < 1.0 && used.contains(pc))) continue;
        room->pc = pc;
        used.insert(pc);
    }
    // 2) décors sans sprites : palettes communes et taille identique
    for (AtariRoom& r : rooms) {
        if (r.pc) continue;
        std::tuple<int, std::string, const PcRoom*> top{23, "", nullptr};
        for (const PcRoom& p : pc_rooms)
            if (!used.contains(&p))
                top = std::max(top, {palette_score(atari.entries.at(r.archive).at(0), p.data), p.path, &p});
        r.pc = std::get<2>(top);
        if (r.pc) used.insert(r.pc);
    }
    return rooms;
}

// --- zones réservées des décors Atari ---------------------------------------------------------------------------

using Rgb = std::array<int, 3>;
int distance2(const Rgb& a, const Rgb& b) {
    int d = 0;
    for (int i = 0; i < 3; ++i) d += (a[i] - b[i]) * (a[i] - b[i]);
    return d;
}

std::array<Rgb, 17> palette_a(View room) {
    std::array<Rgb, 17> pal{};
    for (size_t i = 0; i < 16; ++i) {
        const int w = be16(room, 2 * i);
        pal[i] = {((w >> 8) & 7) * 255 / 7, ((w >> 4) & 7) * 255 / 7, (w & 7) * 255 / 7};
    }
    pal[16] = {255, 0, 255};                        // pixel non dessiné
    return pal;
}

struct Zone { int x, y, w, h; };

// Rectangles presque entièrement noirs (100 pixels au moins, 95 % de remplissage).
std::vector<Zone> black_zones(const Image& im, const std::array<bool, 17>& black) {
    std::vector<Zone> out;
    std::vector<bool> seen(im.pixels.size());
    for (int start = 0; start < static_cast<int>(im.pixels.size()); ++start) {
        if (!black[im.pixels[start]] || seen[start]) continue;
        std::vector<int> stack{start};
        seen[start] = true;
        int x0 = im.width, y0 = im.height, x1 = 0, y1 = 0, count = 0;
        while (!stack.empty()) {
            const int x = stack.back() % im.width, y = stack.back() / im.width;
            stack.pop_back();
            ++count;
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            y0 = std::min(y0, y); y1 = std::max(y1, y);
            for (const auto& [nx, ny] : {std::pair{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}}) {
                if (nx < 0 || nx >= im.width || ny < 0 || ny >= im.height) continue;
                const int k = ny * im.width + nx;
                if (seen[k] || !black[im.pixels[k]]) continue;
                seen[k] = true;
                stack.push_back(k);
            }
        }
        const int w = x1 - x0 + 1, h = y1 - y0 + 1;
        if (count >= 100 && count >= 0.95 * w * h && w >= 6 && h >= 6) out.push_back({x0, y0, w, h});
    }
    return out;
}

// Remplit les zones noires réservées d'un décor Atari avec le décor PC quand celui-ci y montre un objet.
// Renvoie le contenu de NN_patch.bin, vide s'il n'y a rien à remplir.
Bytes make_patches(View atari, View pc) {
    const Image im = room_image(atari), ref = room_image(pc);
    if (im.width != ref.width || im.height != ref.height) return {};
    const auto pal = palette_a(atari), ref_pal = palette_a(pc);
    std::array<bool, 17> black{};
    for (size_t i = 0; i < 16; ++i) black[i] = (be16(atari, 2 * i) & 0x777) == 0;
    auto at = [&](int x, int y) { return im.pixels[static_cast<size_t>(y) * im.width + x]; };
    auto ref_at = [&](int x, int y) -> const Rgb& { return ref_pal[ref.pixels[static_cast<size_t>(y) * ref.width + x]]; };

    Bytes patches;
    size_t n = 0;
    for (const Zone& z : black_zones(im, black)) {
        auto count = [&](int y0, auto&& test) {
            int c = 0;
            for (int y = 0; y < z.h; ++y)
                for (int x = 0; x < z.w; ++x) c += test(z.x + x, y0 + y);
            return c;
        };
        const int area = z.w * z.h;
        const int lit = count(z.y, [&](int x, int y) { const Rgb& c = ref_at(x, y); return c[0] + c[1] + c[2] > 120; });
        if (lit < 0.3 * area) continue;             // le PC est sombre aussi : vraie ombre
        // mur de référence : bande de même hauteur sous la zone, sinon au-dessus, si elle n'est pas noire
        int wall = -1;
        for (int y : {z.y + z.h, z.y - z.h})
            if (wall < 0 && y >= 0 && y + z.h <= im.height &&
                count(y, [&](int px, int py) { return black[at(px, py)]; }) < 0.1 * area)
                wall = y;
        if (wall < 0) continue;
        ++n;
        for (int v : {z.x, z.y, z.w, z.h}) put16(patches, static_cast<size_t>(v));
        for (int y = 0; y < z.h; ++y)
            for (int x = z.x; x < z.x + z.w; ++x) {
                // premier plan : pixels PC nettement différents du mur PC (l'objet) ; fond : mur Atari
                const Rgb& fg = ref_at(x, z.y + y);
                uint8_t v = at(x, wall + y);
                if (distance2(fg, ref_at(x, wall + y)) > 80 * 80)
                    v = static_cast<uint8_t>(std::min_element(pal.begin(), pal.begin() + 16, [&](const Rgb& a, const Rgb& b) {
                                                 return distance2(fg, a) < distance2(fg, b);
                                             }) - pal.begin());
                patches.push_back(v);
            }
    }
    if (!n) return {};
    Bytes out = tag("PTC1");
    put16(out, n);
    out.insert(out.end(), patches.begin(), patches.end());
    return out;
}

// --- maup.exe : polices, alphabet, numéros de ressource ---------------------------------------------------------

constexpr size_t kDataSeg = 0x80 * 16 + 0xA420;     // début du segment de données dans maup.exe

// Police (en-tête de type GEM, docs/formats.md) ; les octets de chaque mot de l'image sont inversés sur PC.
Bytes read_font(View exe, size_t offset) {
    const View d = exe.subspan(kDataSeg + offset);
    const size_t height = le16(d, 0x4E), count = le16(d, 0x50), bitmap = le16(d, 0x5C), row = le16(d, 0x60),
                 table = le16(d, 0x62), advances = le16(d, 0x66);
    if (height < 4 || height > 16 || count < 50 || count > 200 || row % 2) throw std::runtime_error("maup.exe : police inattendue");
    Bytes out = tag("FNT1");
    for (size_t v : {height, count, row * 8}) put16(out, v);
    for (size_t i = 0; i < count; ++i)
        for (size_t o : {table + 4 * i, table + 4 * i + 2, advances + 2 * i}) put16(out, le16(d, o));
    for (size_t y = 0; y < height; ++y)
        for (size_t x = 0; x < row * 8; ++x) out.push_back((le16(d, bitmap + y * row + x / 16 * 2) >> (15 - x % 16)) & 1);
    return out;
}

// Textes : codes de 5 bits (0 = fin ; 30 et 31 : le code suivant est lu dans le 2e ou 3e alphabet).
Bytes read_texts(View exe, View g3) {
    constexpr size_t kTexts = 1589, kTable = 172, kLetters = 29;
    const View alphabet = exe.subspan(kDataSeg + 0x429, 3 * kLetters);
    if (alphabet[0] != 0x4C || std::set<uint8_t>(alphabet.begin(), alphabet.end()).size() != alphabet.size())
        throw std::runtime_error("maup.exe : alphabet introuvable (autre version du jeu ?)");
    const Node root = parse_con("G3", g3);
    if (root.children.size() <= 11 || root.children[11].data.size() < kTable + 2 * kTexts + 4)
        throw std::runtime_error("G3.CON : textes introuvables");
    const View bank = root.children[11].data, body = bank.subspan(kTable + 2 * kTexts);
    size_t pos = le16(body, 0);
    Bytes out = tag("TXT1");
    put16(out, kTexts);
    for (size_t i = 0; i < kTexts; ++i) {
        if (i == 235) ++pos;                        // octet de bourrage : ce groupe commence à une adresse paire
        const size_t len = be16(bank, kTable + 2 * i);
        if (pos + len > body.size()) throw std::runtime_error("G3.CON : textes tronqués");
        const View msg = body.subspan(pos, len);
        pos += len;
        size_t bit = 0;
        auto code = [&]() -> size_t {               // 0 (fin) s'il ne reste pas 5 bits
            if (bit + 5 > 8 * msg.size()) return 0;
            size_t v = 0;
            for (int k = 0; k < 5; ++k, ++bit) v = (v << 1) | ((msg[bit >> 3] >> (7 - (bit & 7))) & 1);
            return v;
        };
        Bytes glyphs;
        while (size_t c = code()) {
            size_t base = 0;
            if (c >= 30) {
                base = kLetters * (c - 29);
                c = code();
                if (!c) break;
            }
            const size_t k = base + c - 1;
            glyphs.push_back(k < alphabet.size() ? alphabet[k] : 0);
        }
        put16(out, glyphs.size());
        out.insert(out.end(), glyphs.begin(), glyphs.end());
    }
    return out;
}

// Numéros de ressource des décors : maup.exe les range par fichier Gn.CON (listes terminées par FFFF en DS:0xA44).
std::map<std::pair<int, int>, int> resource_numbers(View exe) {
    std::map<std::pair<int, int>, int> out;
    int group = 1, rank = 0;
    for (size_t i = 0; i < 68 && group <= 6; ++i) {
        const int v = le16(exe, kDataSeg + 0xA44 + 2 * i);
        if (v == 0xFFFF) { ++group; rank = 0; }
        else out[{group, rank++}] = v;
    }
    return out;
}

// --- assemblage -------------------------------------------------------------------------------------------------

Files build(const Originals& src) {
    const Archives atari = read_archives(*src.disk1, *src.disk2);
    auto entry = [&](int arc, int k) -> const Bytes* {
        const auto a = atari.entries.find(arc);
        if (a == atari.entries.end()) return nullptr;
        const auto e = a->second.find(k);
        return e == a->second.end() ? nullptr : &e->second;
    };
    const Bytes& exe = src.pc.at("MAUP.EXE");
    if (exe.size() < kDataSeg + 0x2000) throw std::runtime_error("maup.exe : fichier trop court");
    Files out;

    const auto pc_rooms = read_pc_rooms(src);
    const auto rooms = match_rooms(atari, pc_rooms);
    const auto resources = resource_numbers(exe);
    std::string rooms_txt, lieux_txt;
    for (size_t i = 0; i < rooms.size(); ++i) {
        const AtariRoom& r = rooms[i];
        const std::string prefix = format("rooms/%02d_", static_cast<int>(i));
        const Bytes& room = *entry(r.archive, 0);
        out[prefix + "room.bin"] = room;
        if (const Bytes* sprites = entry(r.archive, 1)) out[prefix + "sprites.bin"] = *sprites;
        rooms_txt += std::to_string(i) + " " + std::to_string(r.archive) + " " + (r.pc ? r.pc->path : "-") + "\n";
        if (!r.pc) continue;
        if (Bytes patch = make_patches(room, r.pc->data); !patch.empty()) out[prefix + "patch.bin"] = std::move(patch);
        if (const auto res = resources.find({r.pc->group, r.pc->rank}); res != resources.end())
            lieux_txt += std::to_string(res->second) + " " + std::to_string(i) + "\n";
    }
    if (lieux_txt.empty()) throw std::runtime_error("aucun lieu reconnu dans les fichiers d'origine");
    out["rooms.txt"] = to_bytes(rooms_txt);
    out["lieux.txt"] = to_bytes(lieux_txt);

    const char* ui[3] = {"ui/frame.bin", "ui/menubar.bin", "ui/title.bin"};
    for (int k = 0; k < 3; ++k) {
        const Bytes* e = entry(10, k);
        if (!e) throw std::runtime_error("disquettes Atari : interface illisible (archive 10)");
        out[ui[k]] = *e;
    }

    // son (pilote, banques), polices (0, 1), médias, lieux (ambiance : entrée 2 ; animations : entrée 3)
    out["atari/map.bin"] = atari.map;
    std::vector<int> wanted = {0, 1, 2, 3, 4, 5, 9, 10, 11, 12, 13, 14, 15, 18, 19, 20, 21, 22, 23, 54, 55, 60, 61, 62, 63, 64};
    for (int arc = 24; arc <= 52; ++arc) wanted.push_back(arc);
    for (int arc : wanted) {
        const auto a = atari.entries.find(arc);
        if (a == atari.entries.end()) {
            std::fprintf(stderr, "Archive Atari %d illisible\n", arc);
            continue;
        }
        for (const auto& [k, data] : a->second) out[format("atari/arc%02d/entry%03d.bin", arc, k)] = data;
    }

    // logique PC (docs/architecture.md §14)
    out["pc/maupiti1.img"] = unlzexe(src.pc.at("MAUPITI1.EXE"));
    out["pc/maup.img"] = Bytes(exe.begin() + std::min<size_t>(le16(exe, 8) * 16, exe.size()), exe.end());
    for (const auto& [name, data] : src.pc)
        if (!name.ends_with(".EXE")) out["pc/" + name] = data;

    out["font8.fnt"] = read_font(exe, 0x1522);
    out["font7.fnt"] = read_font(exe, 0x1F11);
    out["texts.bin"] = read_texts(exe, src.pc.at("G3.CON"));
    return out;
}

// --- dossier de données -----------------------------------------------------------------------------------------

bool has_size(const fs::path& p, uintmax_t size) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && fs::file_size(p, ec) == size && !ec;
}

constexpr const char* kTables = "atari/arc09/entry000.bin";
constexpr const char* kStartState = "atari/arc23/entry000.bin";

bool complete(const fs::path& data) {
    std::ifstream f(data / kManifest);
    uintmax_t size = 0;
    std::string name;
    int needed = 2;                                 // données d'une version antérieure du jeu : à refaire
    for (; f >> size >> name;) {
        if (!has_size(data / name, size)) return false;
        if (name == kTables || name == kStartState) --needed;
    }
    return needed == 0;
}

void write(const fs::path& p, const Bytes& content) {
    // fichier déjà identique (ex. original en lecture seule rangé là par le joueur) : ne pas y toucher
    if (has_size(p, content.size()) && read_file(p) == content) return;
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    f.close();
    if (!f) throw std::runtime_error("écriture impossible : " + p.string());
}

void write_all(const fs::path& data, const Files& files) {
    std::error_code ec;
    fs::remove(data / kManifest, ec);               // une extraction interrompue sera reprise au lancement suivant
    std::string manifest;
    for (const auto& [name, content] : files) {
        const fs::path p = data / name;
        fs::create_directories(p.parent_path(), ec);
        if (ec) throw std::runtime_error("création impossible : " + p.parent_path().string());
        write(p, content);
        manifest += std::to_string(content.size()) + " " + name + "\n";
    }
    write(data / kManifest, to_bytes(manifest));
}

}  // namespace

bool ensure_data(const fs::path& data, const std::vector<fs::path>& sources) {
    if (complete(data)) return false;
    const Originals src = find_originals(sources);
    if (!src.disk1 || !src.disk2 || !src.pc_missing.empty()) {
        // paquet fabriqué par tools/build_pack.py (sans témoin) : utilisable tel quel
        std::error_code ec;
        if (!fs::exists(data / kManifest, ec) && fs::exists(data / "rooms.txt", ec)) return false;
        std::string msg = "Les données du jeu ne sont pas extraites dans « " + data.string() +
                          " » et il manque des fichiers d'origine pour le faire :\n";
        if (!src.disk1) msg += "\n - disquette 1 de la version Atari ST (image .STX)";
        if (!src.disk2) msg += "\n - disquette 2 de la version Atari ST (image .STX)";
        if (!src.pc_missing.empty()) {
            msg += "\n - version PC :";
            for (const auto& n : src.pc_missing) msg += " " + n;
        }
        msg += "\n\nDossiers parcourus :";
        for (const auto& s : sources) msg += "\n - " + fs::absolute(s, ec).lexically_normal().string();
        throw std::runtime_error(msg);
    }
    if (const int bad = src.disk1->bad_tracks + src.disk2->bad_tracks)
        std::fprintf(stderr, "Attention : %d piste(s) abîmée(s) sur les disquettes, des données seront fausses\n", bad);
    write_all(data, build(src));
    return true;
}

}  // namespace maupiti
