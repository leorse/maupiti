#include "intro.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "lankhor_image.hpp"

namespace maupiti {

namespace {

std::vector<uint8_t> slurp(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

uint32_t be32(const std::vector<uint8_t>& d, size_t o) {
    return o + 3 < d.size() ? (uint32_t{d[o]} << 24) | (uint32_t{d[o + 1]} << 16) | (uint32_t{d[o + 2]} << 8) | d[o + 3] : 0;
}
unsigned be16(const std::vector<uint8_t>& d, size_t o) { return o + 1 < d.size() ? (d[o] << 8) | d[o + 1] : 0; }

// adresses Atari : programme de démarrage (archive 1) et bibliothèque du moteur (archive 0)
constexpr uint32_t kBoot = 0x73DE8, kScript = 0x7483E, kTexts = 0x74722, kLengths = 0x74808;
constexpr uint32_t kLib = 0xB66C, kAlphabet = 0x13EC9, kPattern = 0xE08E;
constexpr int kAlphabetLen = 88;

// textes compressés sur 5 bits ($13910) : code v de 1 à 29 -> $13EC8 + v ; après 0x1E -> $13EE5 + v, après 0x1F ->
// $13F03 + v (un octet plus loin que dans maup.exe, où le 3e alphabet suit directement le 2e)
std::vector<uint8_t> decode_text(const uint8_t* p, size_t n, const uint8_t* alphabet) {
    std::vector<uint8_t> out;
    size_t bit = 0;
    auto rd = [&]() {
        unsigned v = 0;
        for (int k = 0; k < 5; ++k, ++bit) v = (v << 1) | ((p[bit >> 3] >> (7 - (bit & 7))) & 1);
        return v;
    };
    while (bit + 5 <= n * 8) {
        unsigned v = rd(), base = 0;
        if (v == 0x1E || v == 0x1F) {
            if (bit + 5 > n * 8) break;
            base = v == 0x1E ? 29 : 59;
            v = rd();
        }
        if (v == 0) break;
        const unsigned idx = base + v - 1;
        out.push_back(idx < kAlphabetLen ? alphabet[idx] : 0);
    }
    return out;
}

}  // namespace

Intro::Intro(const Pack& pack, const std::filesystem::path& atari_dir) : pack_(pack) {
    const auto boot = slurp(atari_dir / "arc01" / "entry000.bin");
    const auto lib = slurp(atari_dir / "arc00" / "entry000.bin");
    if (boot.size() < kScript - kBoot + 4 || lib.size() < kAlphabet - kLib + kAlphabetLen) return;
    // script : mots longs (commande, arguments) jusqu'à une valeur négative
    static constexpr int kArgs[6] = {0, 3, 2, 2, 1, 0};
    for (size_t o = kScript - kBoot; o + 4 <= boot.size();) {
        const int32_t code = static_cast<int32_t>(be32(boot, o));
        o += 4;
        if (code < 0 || code % 4 || code / 4 > 5) break;
        Op op{code / 4, 0, 0, 0};
        int* args[3] = {&op.a, &op.b, &op.c};
        for (int k = 0; k < kArgs[op.code]; ++k, o += 4) *args[k] = static_cast<int32_t>(be32(boot, o));
        script_.push_back(op);
    }
    // textes : longueurs (mots) jusqu'à 0, données à la suite les unes des autres
    const uint8_t* alphabet = lib.data() + (kAlphabet - kLib);
    size_t pos = kTexts - kBoot;
    for (size_t o = kLengths - kBoot; be16(boot, o) != 0 && pos < boot.size(); o += 2) {
        const size_t n = std::min<size_t>(be16(boot, o), boot.size() - pos);
        texts_.push_back(decode_text(boot.data() + pos, n, alphabet));
        pos += n;
    }
    for (int k = 0; k < 32; ++k) pattern_[k] = static_cast<uint16_t>(be16(lib, kPattern - kLib + 4 * k));
    for (int e = 0; e <= 4; ++e) {
        char name[32];
        std::snprintf(name, sizeof name, "entry%03d.bin", e);
        const auto d = slurp(atari_dir / "arc10" / name);
        try {
            auto list = d.empty() ? std::vector<Image>{} : decode_image_run(d);
            images_.push_back(list.empty() ? Image{} : std::move(list[0]));
        } catch (const std::exception&) {
            images_.push_back(Image{});
        }
    }
    const Image& bg = images_[2];
    if (bg.width != kScreenW || bg.height != kScreenH || !bg.palette || script_.empty()) return;
    pal_ = *bg.palette;
    clean_.assign(bg.pixels.begin(), bg.pixels.end());
    for (auto& v : clean_) v &= 15;
    work_ = clean_;
    screen_.assign(clean_.size(), 0);              // écran effacé ($740FC), palette de l'image
    start_dissolve(0, 0, kScreenW - 1, kScreenH - 1);   // apparition de l'image ($B6CC mode 5, tout l'écran)
    ok_ = true;
}

void Intro::start_dissolve(int x1, int y1, int x2, int y2) {
    dx1_ = x1 & ~15;                               // colonnes arrondies aux blocs de 16 points
    dx2_ = ((x2 + 1) + 15) & ~15;
    dy1_ = y1;
    dy2_ = std::min(y2, kScreenH - 1);
    step_ = 0;
    dissolving_ = true;
    wait_us_ = 0;
}

// $DE9E : par bloc de 16 lignes, la ligne j du bloc prend au pas s le masque $E08E[s + j] (un point de plus par
// groupe de 16) ; le pas s'ajoute à ce qui est déjà recopié
void Intro::dissolve_step() {
    for (int y = dy1_; y <= dy2_; ++y) {
        const uint16_t m = pattern_[static_cast<size_t>(step_ + (y - dy1_) % 16) & 31];
        for (int x = dx1_; x < dx2_; ++x)
            if (m & (0x8000 >> (x & 15))) screen_[static_cast<size_t>(y) * kScreenW + x] = work_[static_cast<size_t>(y) * kScreenW + x];
    }
    ++step_;
    changed_ = true;
    // durée d'un pas : la boucle $DFB0 coûte 206 cycles par ligne et par groupe de 16 points (8 MHz) ; $DD6E
    // (palette, 1 ou 2 fois) est négligeable et n'attend pas la trame
    wait_us_ += (dx2_ - dx1_) / 16.0 * (dy2_ - dy1_ + 1) * 206 / 8.0;
    if (step_ >= 16) {
        dissolving_ = false;
        if (!music_started_) {                      // fin de l'apparition de l'image : le pilote son repart
            music_started_ = true;
            if (start_music) start_music();
        }
    }
}

void Intro::glyphs(const std::vector<uint8_t>& g, int x, int y, uint8_t color) {
    const Font& f = pack_.font8();
    for (uint8_t c : g) {
        if (c == 0 || c > f.glyphs.size()) continue;
        const Glyph& gl = f.glyphs[c - 1];
        if (c != 0x4C)
            for (int jy = 0; jy < f.height; ++jy)
                for (int ix = 0; ix < gl.w; ++ix) {
                    const int X = x + ix, Y = y + jy;
                    if (X >= 0 && Y >= 0 && X < kScreenW && Y < kScreenH &&
                        f.bitmap[static_cast<size_t>(jy) * f.atlas_width + gl.x + ix])
                        work_[static_cast<size_t>(Y) * kScreenW + X] = color;
                }
        x += gl.advance;
    }
}

// $7404A : texte centré sur 319 points ($13818, alignement 1) dessiné trois fois : noir en (1, y) et (0, y),
// couleur 15 en (0, y - 1)
void Intro::draw_text(int n, int y) {
    if (n < 1 || n > static_cast<int>(texts_.size())) return;
    const auto& g = texts_[static_cast<size_t>(n - 1)];
    const Font& f = pack_.font8();
    int w = 0;
    for (uint8_t c : g)
        if (c > 0 && c <= f.glyphs.size()) w += f.glyphs[c - 1].advance;
    const int off = std::max(0, 0x13F - w) / 2;
    glyphs(g, 1 + off, y, 0);
    glyphs(g, off, y, 0);
    glyphs(g, off, y - 1, 15);
}

void Intro::draw_image(const Image& im, int dx, int dy) {
    for (int y = 0; y < im.height; ++y)
        for (int x = 0; x < im.width; ++x) {
            const uint8_t v = im.pixels[static_cast<size_t>(y) * im.width + x];
            if (v > 15 || v == im.transparent) continue;
            const int X = im.x + dx + x, Y = im.y + dy + y;
            if (X >= 0 && Y >= 0 && X < kScreenW && Y < kScreenH) work_[static_cast<size_t>(Y) * kScreenW + X] = v;
        }
}

void Intro::update(uint32_t elapsed_ms) {
    if (!ok_) return;
    wait_us_ -= elapsed_ms * 1000.0;
    clock_ms_ += elapsed_ms;
    if (music_wait_) {
        music_waited_us_ += elapsed_ms * 1000.0;
        if (score_position ? score_position() == music_mark_ : music_waited_us_ < 1e6) return;
        music_wait_ = false;
        wait_us_ = 0;
    }
    while (wait_us_ <= 0) {
        if (dissolving_) { dissolve_step(); continue; }
        if (pc_ >= script_.size()) { wait_us_ = 0; return; }
        const Op& op = script_[pc_++];
        static const bool trace = std::getenv("MAUPITI_DEBUG") != nullptr;
        if (trace) {
            static const char* kNames[6] = {"restaure", "image", "révèle", "texte", "attente", "musique"};
            std::fprintf(stderr, "générique %6.2f s : %s %d %d %d\n", clock_ms_ / 1000, kNames[op.code], op.a, op.b, op.c);
        }
        switch (op.code) {
        case 0: work_ = clean_; break;
        case 1: if (op.a >= 0 && op.a < static_cast<int>(images_.size())) draw_image(images_[static_cast<size_t>(op.a)], op.b, op.c); break;
        case 2: start_dissolve(48, op.a, 0x10F, op.b); break;
        case 3: draw_text(op.a, op.b); break;
        case 4: wait_us_ += op.a * 18 / 8.0; break;   // boucle subq.l / bgt : 18 cycles à 8 MHz
        case 5:                                     // $73F92 : attente de l'événement suivant de la partition
            music_wait_ = true;
            music_mark_ = score_position ? score_position() : 0;
            music_waited_us_ = 0;
            wait_us_ = 0;
            return;
        }
    }
}

void Intro::render(Screen& scr) const {
    auto& px = const_cast<std::vector<uint32_t>&>(scr.pixels());
    for (size_t i = 0; i < screen_.size() && i < px.size(); ++i) px[i] = st_to_argb(pal_[screen_[i] & 15]);
}

}  // namespace maupiti
