#include "zip.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <span>
#include <stdexcept>

namespace maupiti {
namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kMaxSize = 64u << 20;            // bien plus qu'une disquette : au-delà, le fichier n'en est pas une

[[noreturn]] void fail(const char* what) { throw std::runtime_error(what); }

uint32_t le16(const Bytes& d, size_t o) {
    if (o + 2 > d.size()) fail("zip tronqué");
    return static_cast<uint32_t>(d[o] | d[o + 1] << 8);
}
uint32_t le32(const Bytes& d, size_t o) { return le16(d, o) | le16(d, o + 2) << 16; }

Bytes read_at(std::ifstream& f, uint64_t pos, size_t n) {
    Bytes out(n);
    f.clear();
    f.seekg(static_cast<std::streamoff>(pos));
    f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(n));
    if (static_cast<size_t>(f.gcount()) != n) fail("zip tronqué");
    return out;
}

// --- deflate (RFC 1951) -----------------------------------------------------------------------------------------

class Bits {                            // bits de poids faible d'abord
public:
    explicit Bits(const Bytes& d) : d_(d) {}
    unsigned get(int n) {
        unsigned v = 0;
        for (int i = 0; i < n; ++i, ++pos_) {
            if (pos_ >> 3 >= d_.size()) fail("données compressées tronquées");
            v |= static_cast<unsigned>(d_[pos_ >> 3] >> (pos_ & 7) & 1) << i;
        }
        return v;
    }
    void align() { pos_ = (pos_ + 7) & ~size_t{7}; }

private:
    const Bytes& d_;
    size_t pos_ = 0;
};

class Huffman {                         // code canonique, d'après les longueurs
public:
    explicit Huffman(std::span<const uint8_t> lengths) {
        for (const uint8_t l : lengths) ++count_[l];
        count_[0] = 0;
        int left = 1;
        std::array<int, 16> next{};
        for (size_t l = 1; l < 16; ++l) {
            left = left * 2 - count_[l];
            if (left < 0) fail("table de Huffman invalide");
            next[l] = next[l - 1] + count_[l - 1];
        }
        symbols_.resize(lengths.size());
        for (size_t s = 0; s < lengths.size(); ++s)
            if (lengths[s]) symbols_[static_cast<size_t>(next[lengths[s]]++)] = static_cast<int>(s);
    }
    int read(Bits& in) const {
        int code = 0, first = 0, index = 0;
        for (size_t l = 1; l < 16; ++l) {
            code |= static_cast<int>(in.get(1));
            if (code - first < count_[l]) return symbols_[static_cast<size_t>(index + code - first)];
            index += count_[l];
            first = (first + count_[l]) * 2;
            code *= 2;
        }
        fail("code de Huffman invalide");
    }

private:
    std::array<int, 16> count_{};
    std::vector<int> symbols_;
};

void inflate_codes(Bits& in, const Huffman& literals, const Huffman& distances, Bytes& out, size_t size) {
    static constexpr int kLength[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr int kLengthBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr int kDistance[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    for (;;) {
        const int s = literals.read(in);
        if (s == 256) return;
        if (s < 256) {
            if (out.size() >= size) fail("données compressées trop longues");
            out.push_back(static_cast<uint8_t>(s));
            continue;
        }
        if (s > 285) fail("longueur invalide");
        const size_t n = static_cast<size_t>(kLength[s - 257]) + in.get(kLengthBits[s - 257]);
        const int d = distances.read(in);
        if (d > 29) fail("distance invalide");
        const size_t back = static_cast<size_t>(kDistance[d]) + in.get(d < 2 ? 0 : d / 2 - 1);
        if (back > out.size() || n > size - out.size()) fail("données compressées incohérentes");
        for (size_t i = 0; i < n; ++i) out.push_back(out[out.size() - back]);
    }
}

Bytes inflate(const Bytes& packed, size_t size) {
    Bits in(packed);
    Bytes out;
    out.reserve(size);
    for (bool last = false; !last;) {
        last = in.get(1) != 0;
        const unsigned type = in.get(2);
        if (type == 0) {
            in.align();
            const unsigned n = in.get(16);
            if ((in.get(16) ^ 0xFFFF) != n || n > size - out.size()) fail("bloc invalide");
            for (unsigned i = 0; i < n; ++i) out.push_back(static_cast<uint8_t>(in.get(8)));
        } else if (type == 1) {
            std::array<uint8_t, 288> l{};
            for (size_t i = 0; i < l.size(); ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            std::array<uint8_t, 30> d{};
            d.fill(5);
            inflate_codes(in, Huffman(l), Huffman(d), out, size);
        } else if (type == 2) {
            const size_t nl = in.get(5) + 257, nd = in.get(5) + 1, nc = in.get(4) + 4;
            static constexpr size_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::array<uint8_t, 19> c{};
            for (size_t i = 0; i < nc; ++i) c[kOrder[i]] = static_cast<uint8_t>(in.get(3));
            const Huffman codes(c);
            std::vector<uint8_t> l;
            while (l.size() < nl + nd) {
                const int s = codes.read(in);
                if (s < 16) {
                    l.push_back(static_cast<uint8_t>(s));
                    continue;
                }
                if (s == 16 && l.empty()) fail("longueurs invalides");
                const uint8_t v = s == 16 ? l.back() : 0;
                const size_t n = s == 16 ? 3 + in.get(2) : s == 17 ? 3 + in.get(3) : 11 + in.get(7);
                l.insert(l.end(), n, v);
            }
            if (l.size() != nl + nd) fail("longueurs invalides");
            const std::span<const uint8_t> all(l);
            inflate_codes(in, Huffman(all.first(nl)), Huffman(all.subspan(nl)), out, size);
        } else {
            fail("bloc invalide");
        }
    }
    return out;
}

uint32_t crc32(const Bytes& d) {
    uint32_t c = ~0u;
    for (const uint8_t b : d) {
        c ^= b;
        for (int i = 0; i < 8; ++i) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}
}  // namespace

std::vector<ZipEntry> list_zip(const std::filesystem::path& zip) {
    std::ifstream f(zip, std::ios::binary | std::ios::ate);
    if (!f) fail("lecture impossible");
    const auto size = static_cast<uint64_t>(f.tellg());
    // la table des matières est à la fin, suivie d'un commentaire facultatif de 65535 octets au plus
    const Bytes tail = read_at(f, size - std::min<uint64_t>(size, 22 + 65535), static_cast<size_t>(std::min<uint64_t>(size, 22 + 65535)));
    size_t e = tail.size();
    for (size_t i = tail.size() < 22 ? 0 : tail.size() - 21; i-- > 0;)
        if (le32(tail, i) == 0x06054B50) { e = i; break; }
    if (e == tail.size()) fail("ce n'est pas un zip complet");
    const uint32_t length = le32(tail, e + 12);
    if (length > size) fail("zip incohérent");
    const Bytes dir = read_at(f, le32(tail, e + 16), length);
    std::vector<ZipEntry> out;
    size_t p = 0;
    for (uint32_t n = le16(tail, e + 10); n > 0; --n) {
        if (le32(dir, p) != 0x02014B50) fail("zip incohérent");
        const size_t name = le16(dir, p + 28), skip = name + le16(dir, p + 30) + le16(dir, p + 32);
        if (p + 46 + name > dir.size()) fail("zip tronqué");
        ZipEntry z;
        z.name.assign(dir.begin() + static_cast<std::ptrdiff_t>(p + 46), dir.begin() + static_cast<std::ptrdiff_t>(p + 46 + name));
        std::replace(z.name.begin(), z.name.end(), '\\', '/');
        z.encrypted = le16(dir, p + 8) & 1;
        z.method = static_cast<int>(le16(dir, p + 10));
        z.crc = le32(dir, p + 16);
        z.packed = le32(dir, p + 20);
        z.size = le32(dir, p + 24);
        z.offset = le32(dir, p + 42);
        if (!z.name.empty() && z.name.back() != '/') out.push_back(std::move(z));
        p += 46 + skip;
    }
    return out;
}

std::vector<uint8_t> read_zip(const std::filesystem::path& zip, const ZipEntry& entry) {
    if (entry.encrypted) fail("protégé par un mot de passe");
    if (entry.size > kMaxSize || entry.packed > kMaxSize) fail("trop gros pour une disquette");
    std::ifstream f(zip, std::ios::binary);
    if (!f) fail("lecture impossible");
    const Bytes head = read_at(f, entry.offset, 30);
    if (le32(head, 0) != 0x04034B50) fail("zip incohérent");
    Bytes data = read_at(f, uint64_t{entry.offset} + 30 + le16(head, 26) + le16(head, 28), entry.packed);
    if (entry.method == 8) data = inflate(data, entry.size);
    else if (entry.method != 0) fail("compression non reconnue");
    if (data.size() != entry.size || crc32(data) != entry.crc) fail("contenu abîmé");
    return data;
}

}  // namespace maupiti
