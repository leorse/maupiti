// Construction du dossier de données, à partir des seules disquettes Atari :
//
//   rooms.txt               une ligne par lieu : « <id> <archive> »
//   rooms/NN_room.bin       décor : palettes A et B, puis image (palette C intégrée)
//   rooms/NN_sprites.bin    banque de sprites (si présente)
//   ui/*.bin                titre, cadre et barre de menu (images Lankhor, archive 10)
//   atari/arcNN/entryKKK.bin, atari/map.bin    archives (tables, textes, polices, son, animations) et table du chargeur
//   fichiers.txt            « <taille> <chemin> » de tout ce qui précède, écrit en dernier : témoin d'extraction complète
#include "extract.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "originals.hpp"
#include "pack.hpp"
#include "zip.hpp"

namespace maupiti {
namespace fs = std::filesystem;
using namespace originals;

namespace {

constexpr const char* kManifest = "fichiers.txt";
using Files = std::map<std::string, Bytes>;         // chemin relatif au dossier de données -> contenu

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

struct Originals {
    std::optional<Disk> disk1, disk2;
    bool other_format = false;                      // vu aussi : des images ou des archives que le jeu ne lit pas
};

// Un dossier du disque, ou un dossier dans un zip (chemin du zip, dossier interne)
using Folder = std::pair<fs::path, std::string>;
struct Image {
    std::string label;                              // pour les messages
    std::function<Bytes()> read;
};

// Images de disquettes d'Atari ST et archives courantes, sauf .STX et .ZIP
bool is_other_format(const std::string& name) {
    static constexpr std::array<std::string_view, 15> kOther = {".ST", ".STT", ".MSA", ".DIM", ".IPF", ".CTR", ".RAW", ".SCP",
                                                                ".HFE", ".KFX", ".RAR", ".7Z", ".GZ", ".TAR", ".LZH"};
    return std::any_of(kOther.begin(), kOther.end(), [&](std::string_view e) { return name.ends_with(e); });
}

// Les disquettes sont reconnues à leur contenu, dans les dossiers comme dans les zip.
// S'il y a plusieurs jeux de disquettes, celui qui a le moins de pistes abîmées est retenu.
Originals find_originals(const std::vector<fs::path>& sources) {
    Originals out;
    std::map<Folder, std::map<std::string, Image>> dirs;            // dossier -> images .STX
    std::vector<Folder> order;                                      // dossiers, dans l'ordre des sources
    for (const auto& root : sources) {
        std::error_code ec;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        std::set<Folder> found;
        auto add = [&](const Folder& dir, const std::string& name, Image image) {
            if (name.ends_with(".STX")) {
                dirs[dir][name] = std::move(image);
                found.insert(dir);
            } else if (is_other_format(name)) {
                out.other_format = true;
            }
        };
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (!it->is_regular_file(file_ec)) continue;
            const fs::path path = it->path();
            const std::string name = upper(path.filename().string());
            if (!name.ends_with(".ZIP")) {
                add({path.parent_path(), ""}, name, {path.string(), [path] { return read_file(path); }});
                continue;
            }
            try {
                for (const ZipEntry& z : list_zip(path)) {
                    const size_t slash = z.name.rfind('/') + 1;     // 0 : à la racine du zip
                    add({path, z.name.substr(0, slash)}, upper(z.name.substr(slash)),
                        {path.string() + " : " + z.name, [path, z] { return read_zip(path, z); }});
                }
            } catch (const std::runtime_error& e) {
                std::fprintf(stderr, "%s ignoré : %s\n", path.string().c_str(), e.what());
            }
        }
        for (const auto& d : found)
            if (std::find(order.begin(), order.end(), d) == order.end()) order.push_back(d);
    }

    int best = -1;
    std::optional<Disk> spare[2];                   // disquettes trouvées seules dans leur dossier
    for (const auto& dir : order) {
        const auto& files = dirs[dir];
        std::optional<Disk> pair[2];
        for (const auto& [name, image] : files) {
            try {
                Disk d = read_disk(image.read());
                auto& slot = pair[d.number - 1];
                if (!slot || d.bad_tracks < slot->bad_tracks) slot = std::move(d);
            } catch (const std::runtime_error& e) {
                std::fprintf(stderr, "%s ignoré : %s\n", image.label.c_str(), e.what());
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

// --- assemblage -------------------------------------------------------------------------------------------------

Files build(const Originals& src) {
    const Archives atari = read_archives(*src.disk1, *src.disk2);
    auto entry = [&](int arc, int k) -> const Bytes* {
        const auto a = atari.entries.find(arc);
        if (a == atari.entries.end()) return nullptr;
        const auto e = a->second.find(k);
        return e == a->second.end() ? nullptr : &e->second;
    };
    Files out;

    std::string rooms;
    int count = 0;
    for (const auto& [arc, entries] : atari.entries) {
        const auto room = entries.find(0);
        if (room == entries.end() || !is_room(room->second)) continue;
        const std::string prefix = format("rooms/%02d_", count);
        out[prefix + "room.bin"] = room->second;
        if (const Bytes* sprites = entry(arc, 1)) out[prefix + "sprites.bin"] = *sprites;
        rooms += std::to_string(count++) + " " + std::to_string(arc) + "\n";
    }
    if (!count) throw std::runtime_error("disquettes Atari : aucun lieu lisible");
    out["rooms.txt"] = to_bytes(rooms);

    const char* ui[3] = {"ui/frame.bin", "ui/menubar.bin", "ui/title.bin"};
    for (int k = 0; k < 3; ++k) {
        const Bytes* e = entry(10, k);
        if (!e) throw std::runtime_error("disquettes Atari : interface illisible (archive 10)");
        out[ui[k]] = *e;
    }

    // polices et alphabet (0, 1), textes (7, 8), tables (9), état de départ (23), son (pilote, banques), médias, voix (16 sons des phonèmes, 17 script phonétique), lieux (ambiance : entrée 2 ; animations : entrée 3)
    out["atari/map.bin"] = atari.map;
    std::vector<int> wanted = {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 54, 55, 60, 61, 62, 63, 64};
    for (int arc = 24; arc <= 52; ++arc) wanted.push_back(arc);
    for (int arc : wanted) {
        const auto a = atari.entries.find(arc);
        if (a == atari.entries.end()) {
            std::fprintf(stderr, "Archive Atari %d illisible\n", arc);
            continue;
        }
        for (const auto& [k, data] : a->second) out[format("atari/arc%02d/entry%03d.bin", arc, k)] = data;
    }

    return out;
}

// --- dossier de données -----------------------------------------------------------------------------------------

bool has_size(const fs::path& p, uintmax_t size) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && fs::file_size(p, ec) == size && !ec;
}

// fichiers absents des données extraites par une version antérieure du jeu
constexpr std::array kNeeded = {"atari/arc07/entry000.bin", "atari/arc08/entry000.bin", "atari/arc09/entry000.bin",
                                "atari/arc16/entry000.bin", "atari/arc17/entry000.bin", "atari/arc23/entry000.bin"};

bool complete(const fs::path& data) {
    std::ifstream f(data / kManifest);
    uintmax_t size = 0;
    std::string name;
    size_t needed = kNeeded.size();
    for (; f >> size >> name;) {
        if (!has_size(data / name, size)) return false;
        if (std::find(kNeeded.begin(), kNeeded.end(), name) != kNeeded.end()) --needed;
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
    if (!src.disk1 || !src.disk2) {
        std::error_code ec;
        std::string msg = "Les données du jeu ne sont pas extraites dans « " + data.string() +
                          " » et il manque des fichiers d'origine pour le faire :\n";
        if (!src.disk1) msg += "\n - disquette 1 de la version Atari ST (image .STX)";
        if (!src.disk2) msg += "\n - disquette 2 de la version Atari ST (image .STX)";
        msg += "\n\nDossiers parcourus :";
        for (const auto& s : sources) msg += "\n - " + fs::absolute(s, ec).lexically_normal().string();
        throw MissingDisks(msg, src.other_format);
    }
    if (const int bad = src.disk1->bad_tracks + src.disk2->bad_tracks)
        std::fprintf(stderr, "Attention : %d piste(s) abîmée(s) sur les disquettes, des données seront fausses\n", bad);
    write_all(data, build(src));
    return true;
}

}  // namespace maupiti
