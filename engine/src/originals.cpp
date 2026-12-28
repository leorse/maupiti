#include "originals.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>

#include "lankhor_image.hpp"

namespace maupiti::originals {
namespace {

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what); }

uint8_t u8(View d, size_t o) {
    if (o >= d.size()) fail("données tronquées");
    return d[o];
}
uint32_t le16(View d, size_t o) { return u8(d, o) | (u8(d, o + 1) << 8); }
uint32_t le32(View d, size_t o) { return le16(d, o) | (le16(d, o + 2) << 16); }
uint32_t be16(View d, size_t o) { return (u8(d, o) << 8) | u8(d, o + 1); }
uint32_t be32(View d, size_t o) { return (be16(d, o) << 16) | be16(d, o + 2); }

View slice(View d, size_t o, size_t n) {
    if (o > d.size() || n > d.size() - o) fail("données tronquées");
    return d.subspan(o, n);
}

// --- pistes -----------------------------------------------------------------------------------------------------

constexpr size_t kRawPerTrack = 5842;
constexpr uint8_t kEscape = 0x07;       // annonce un octet littéral
constexpr int kTracksPerDisk = 160;

struct TrackData {
    int number = 0;                     // cylindre, bit 7 = disquette 2
    uint32_t checksum = 0;
    View raw;
};

// Image « Read Track » : ... A1 A1 ... FE 07 TT 07 CH 07 CL xx <5842 octets bruts>
std::optional<TrackData> parse_track_image(View image) {
    for (size_t i = 0; i < image.size(); ++i) {
        if (image[i] != 0xA1) continue;
        while (i < image.size() && image[i] == 0xA1) ++i;
        if (i + 7 > image.size()) break;
        const View h = image.subspan(i, 7);
        if (h[0] != 0xFE || h[1] != kEscape || h[3] != kEscape || h[5] != kEscape) continue;
        if (i + 8 + kRawPerTrack > image.size()) break;
        return TrackData{h[2], be16(std::array<uint8_t, 2>{h[4], h[6]}, 0), image.subspan(i + 8, kRawPerTrack)};
    }
    return std::nullopt;
}

// --- archives ---------------------------------------------------------------------------------------------------

// Les deux disquettes vues comme un flux linéaire d'octets bruts.
class Stream {
public:
    Stream(const Disk& d1, const Disk& d2) : disks_{&d1, &d2} {}

    // octets décodés correspondant à `length` octets bruts
    Bytes read(size_t pos, size_t length) const {
        Bytes raw;
        while (length > 0) {
            const int logical = static_cast<int>(pos / kRawPerTrack);
            const size_t off = pos % kRawPerTrack, n = std::min(length, kRawPerTrack - off);
            if (logical >= 2 * kTracksPerDisk) fail("position hors des disquettes");
            const auto& tracks = disks_[logical / kTracksPerDisk]->tracks;
            const auto it = tracks.find(logical % kTracksPerDisk);
            if (it == tracks.end()) fail("piste logique " + std::to_string(logical) + " illisible");
            raw.insert(raw.end(), it->second.begin() + off, it->second.begin() + off + n);
            pos += n;
            length -= n;
        }
        Bytes out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == kEscape && i + 1 < raw.size()) ++i;
            out.push_back(raw[i]);
        }
        return out;
    }

private:
    const Disk* disks_[2];
};

struct Entry {
    size_t unpacked = 0, packed = 0, offset = 0;    // tailles ; début depuis celui de l'archive, en octets bruts
};

struct Header {
    bool compressed = false;
    uint8_t marker = 0;                 // marqueur RLE
    std::vector<Entry> entries;
    int min_len = 0;
    std::array<int, 256> lengths{};     // longueurs des codes de Huffman
};

class BitReader {                       // bits de poids fort d'abord
public:
    explicit BitReader(View d) : d_(d) {}
    unsigned bit() {
        // un nombre impair d'octets est complété par un zéro (le chargeur lit des mots de 16 bits)
        const size_t byte = pos_ >> 3;
        if (byte >= d_.size() + (d_.size() & 1)) fail("fin des données compressées");
        const unsigned b = byte < d_.size() ? (d_[byte] >> (7 - (pos_ & 7))) & 1 : 0;
        ++pos_;
        return b;
    }
    unsigned bits(int n) {
        unsigned v = 0;
        while (n-- > 0) v = (v << 1) | bit();
        return v;
    }

private:
    View d_;
    size_t pos_ = 0;
};

Header parse_header(View h) {
    Header r;
    r.compressed = u8(h, 0) != 0;
    r.marker = u8(h, 1);
    size_t p = 2;
    for (;; p += 4) {
        const uint32_t v = be32(h, p);
        if (v == 0xFFFFFFFF) break;
        r.entries.push_back({v >> 16, v & 0xFFFF, 0});
        if (r.entries.size() > 200) fail("table des entrées trop longue");
    }
    p += 4;
    if (!r.compressed) return r;
    ++p;
    const int params = u8(h, p++), field = params >> 3;
    r.min_len = params & 7;
    if (field == 0) fail("paramètres Huffman invalides");
    const size_t table = static_cast<size_t>(256 * field + 31) / 32 * 4;
    BitReader br(slice(h, p, table));
    for (int& l : r.lengths) {
        const int v = static_cast<int>(br.bits(field));
        l = v ? v + r.min_len - 1 : 0;
    }
    size_t offset = be16(h, p + table);
    for (Entry& e : r.entries) {
        e.offset = offset;
        offset += e.packed;
    }
    return r;
}

// Huffman canonique (codes les plus longs numérotés à partir de 0), puis RLE :
// marqueur n (n < 2) -> n+1 fois le marqueur ; marqueur n v -> n+1 fois v.
Bytes decompress(const Header& h, View packed, size_t size) {
    if (!h.compressed) return {packed.begin(), packed.begin() + std::min(size, packed.size())};
    std::vector<int> order;
    for (int s = 0; s < 256; ++s)
        if (h.lengths[s]) order.push_back(s);
    if (order.empty()) fail("table de Huffman vide");
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return h.lengths[a] > h.lengths[b]; });
    const int max_len = h.lengths[order.front()];
    std::map<std::pair<int, unsigned>, uint8_t> codes;
    unsigned code = 0;
    int len = max_len;
    for (int s : order) {
        for (; len != h.lengths[s]; --len) code >>= 1;
        codes[{len, code++}] = static_cast<uint8_t>(s);
    }
    BitReader br(packed);
    auto symbol = [&]() -> uint8_t {
        int l = h.min_len;
        for (unsigned v = br.bits(l);; v = (v << 1) | br.bit(), ++l) {
            if (const auto it = codes.find({l, v}); it != codes.end()) return it->second;
            if (l >= max_len) fail("code Huffman invalide");
        }
    };
    Bytes out;
    out.reserve(size + 256);
    while (out.size() < size) {
        const uint8_t s = symbol();
        if (s != h.marker) {
            out.push_back(s);
            continue;
        }
        const int n = symbol();
        out.insert(out.end(), n + 1, n < 2 ? h.marker : symbol());
    }
    out.resize(size);
    return out;
}

struct LoaderTables {
    Bytes map;                          // n° d'archive demandé -> rang dans `positions`
    std::vector<uint32_t> positions;    // positions brutes des archives sur le flux
};

// Tables du chargeur (chargé en $148E8), repérées par le code de la routine $15002 :
//   lea MAP.l,a2 (45F9 xxxxxxxx) ; cmpi.w #$1d,d0 (0C40 001D) ; ... ; move.b (a2,d0.w),d0 (1032 0000) ;
//   lea POS(pc),a2 (45FA dddd) ; lsl.w #2,d0 (E548)
LoaderTables find_tables(View loader) {
    constexpr uint32_t kBase = 0x148E8;
    for (size_t i = 6; i + 4 <= loader.size(); ++i) {
        if (be32(loader, i) != 0x0C40001D || be16(loader, i - 6) != 0x45F9) continue;
        for (size_t j = i; j + 10 <= loader.size(); ++j) {
            if (be32(loader, j) != 0x10320000) continue;
            if (be16(loader, j + 4) != 0x45FA || be16(loader, j + 8) != 0xE548) break;
            const size_t map_at = be32(loader, i - 4) - kBase;
            const size_t pos_at = j + 6 + static_cast<int16_t>(be16(loader, j + 6));
            LoaderTables t;
            for (size_t p = pos_at; p + 4 <= loader.size() && be32(loader, p) != 0xFFFFFFFF; p += 4)
                t.positions.push_back(be32(loader, p));
            // la table MAP s'arrête là où commence la suivante
            for (size_t q = map_at; q < pos_at && u8(loader, q) < t.positions.size(); ++q) t.map.push_back(loader[q]);
            return t;
        }
    }
    fail("tables du chargeur Atari introuvables (autre version du jeu ?)");
}

// --- conteneurs PC ----------------------------------------------------------------------------------------------

// Table de n décalages u32 (le premier vaut 4n) ; vide si le bloc n'est pas un conteneur.
std::vector<size_t> container_offsets(View b) {
    if (b.size() < 8) return {};
    const size_t first = le32(b, 0);
    if (first % 4 || first < 4 || first > 4 * 400 || first > b.size()) return {};
    std::vector<size_t> offs;
    for (size_t o = 0; o < first; o += 4) {
        const size_t v = le32(b, o);
        if (v > b.size() || (!offs.empty() && v < offs.back())) return {};
        offs.push_back(v);
    }
    return offs;
}

Node parse_node(std::string path, View data, size_t offset, int depth) {
    Node node{std::move(path), offset, data, Kind::Container, {}};
    const auto offs = depth < 64 ? container_offsets(data) : std::vector<size_t>{};
    if (offs.empty()) {
        node.kind = classify(data);
        return node;
    }
    for (size_t i = 0; i < offs.size(); ++i) {
        const size_t end = i + 1 < offs.size() ? offs[i + 1] : data.size();
        node.children.push_back(parse_node(node.path + "/" + std::to_string(i), data.subspan(offs[i], end - offs[i]),
                                           offset + offs[i], depth + 1));
    }
    return node;
}

}  // namespace

Disk read_disk(View d) {
    constexpr int kSectorBlock = 0x01, kImage = 0x40, kImageSync = 0x80;     // drapeaux de piste Pasti
    if (d.size() < 16 || le32(d, 0) != 0x00595352) fail("pas une image de disquette STX");     // "RSY\0"
    Disk disk;
    std::map<int, TrackData> found;
    size_t pos = 16;
    for (int t = 0; t < d[10]; ++t) {
        const size_t block = le32(d, pos), fuzzy = le32(d, pos + 4);
        const int nsec = static_cast<int>(le16(d, pos + 8)), flags = static_cast<int>(le16(d, pos + 10));
        const int num = u8(d, pos + 14), logical = (num & 0x7F) + (num >> 7) * 80;
        size_t q = pos + 16;
        if (flags & kSectorBlock) {
            const size_t descs = q;
            q += 16 * static_cast<size_t>(nsec) + fuzzy;
            const size_t track_data = q;
            if (flags & kImage) {
                if (flags & kImageSync) q += 2;
                if (const auto track = parse_track_image(slice(d, q + 2, le16(d, q)))) found[logical] = *track;
            }
            if (logical == 0)
                for (int n = 1; n <= 9; ++n)
                    for (int i = 0; i < nsec; ++i) {
                        const size_t s = descs + 16 * static_cast<size_t>(i);
                        if (u8(d, s + 10) != n) continue;
                        const View sec = slice(d, track_data + le32(d, s), size_t{128} << (u8(d, s + 11) & 3));
                        disk.boot.insert(disk.boot.end(), sec.begin(), sec.end());
                        break;
                    }
        } else if (logical == 0) {      // piste standard : secteurs de 512 octets à la suite
            const View sec = slice(d, q, 512 * static_cast<size_t>(std::min(nsec, 9)));
            disk.boot.assign(sec.begin(), sec.end());
        }
        if (block < 16) fail("image STX incohérente");
        pos += block;
    }
    if (found.empty()) fail("aucune piste au format Lankhor");
    const auto second = std::count_if(found.begin(), found.end(), [](const auto& t) { return t.second.number & 0x80; });
    disk.number = 2 * static_cast<size_t>(second) > found.size() ? 2 : 1;
    for (const auto& [logical, t] : found) {
        uint32_t sum = 0;
        for (uint8_t b : t.raw) sum += b;
        if ((sum & 0xFFFF) != t.checksum || t.number != (logical % 80 | (disk.number == 2 ? 0x80 : 0))) ++disk.bad_tracks;
        disk.tracks[logical] = Bytes(t.raw.begin(), t.raw.end());
    }
    return disk;
}

Archives read_archives(const Disk& disk1, const Disk& disk2) {
    if (disk1.boot.size() <= 512) fail("chargeur absent de la disquette 1");
    const LoaderTables tables = find_tables(View(disk1.boot).subspan(512));
    const Stream stream(disk1, disk2);
    Archives out;
    out.map = tables.map;
    for (size_t idx = 0; idx < tables.positions.size(); ++idx) {
        const size_t pos = tables.positions[idx];
        // une archive ou une entrée illisible est ignorée : l'archive 65 (inutilisée) l'est toujours ;
        // l'absence de données nécessaires est signalée à la construction du paquet
        try {
            const Header h = parse_header(stream.read(pos, 1000));
            for (size_t k = 0; k < h.entries.size(); ++k) {
                const Entry& e = h.entries[k];
                if (!e.unpacked) continue;
                try {
                    out.entries[static_cast<int>(idx)][static_cast<int>(k)] =
                        decompress(h, stream.read(pos + e.offset, e.packed), e.unpacked);
                } catch (const std::runtime_error&) {
                }
            }
        } catch (const std::runtime_error&) {
        }
    }
    return out;
}

Kind classify(View b) {
    if (b.size() >= 6 && b[4] == 0xC6 && b[5] == 0xE3) return Kind::Huf;
    if (b.size() > 100 && b[64] == 0) {
        try {
            const View img = b.subspan(64);
            const size_t n = image_size(img);
            if (n <= img.size() && decode_image(img.first(n)).width >= 200) return Kind::Room;
        } catch (const std::runtime_error&) {
        }
    }
    return decode_image_run(b).empty() ? Kind::Unknown : Kind::Images;
}

Node parse_con(const std::string& name, View data) { return parse_node(name, data, 0, 0); }

Bytes unlzexe(View exe) {
    if (exe.size() < 0x20 || be32(exe, 0x1C) != 0x4C5A3931) fail("MAUPITI1.EXE : pas un exécutable LZEXE 0.91");
    const View src = exe.subspan(std::min<size_t>(le16(exe, 8) * 16, exe.size()));
    size_t p = 0;
    auto byte = [&]() -> unsigned { return u8(src, p++); };
    auto word = [&]() { const unsigned lo = byte(); return lo | (byte() << 8); };
    unsigned buf = word(), count = 16;
    auto bit = [&]() {
        const unsigned b = buf & 1;
        buf >>= 1;
        if (--count == 0) { buf = word(); count = 16; }
        return b;
    };
    Bytes out;
    for (;;) {
        if (bit()) {
            out.push_back(static_cast<uint8_t>(byte()));
            continue;
        }
        size_t len, back;                           // copie de `len` octets pris `back` octets plus tôt
        if (!bit()) {
            const unsigned hi = bit();
            len = hi * 2 + bit() + 2;
            back = 256 - byte();
        } else {
            const unsigned lo = byte(), hi = byte();
            back = 0x2000 - (((hi & 0xF8) << 5) | lo);
            len = hi & 7;
            if (len == 0) {
                len = byte();
                if (len == 0) return out;
                if (len == 1) continue;             // changement de segment
                ++len;
            } else {
                len += 2;
            }
        }
        if (back > out.size()) fail("MAUPITI1.EXE : données compressées incohérentes");
        for (; len > 0; --len) out.push_back(out[out.size() - back]);
    }
}

}  // namespace maupiti::originals
