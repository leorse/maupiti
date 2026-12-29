#include "screen_effect.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace maupiti {
namespace {

constexpr double kCyclesPerMs = 8010.613;           // 68000 d'un ST PAL
constexpr size_t kPatternPlace = 0xE08E - 0xB66C;   // dans la bibliothèque
constexpr int kMixes = 24;                          // huit crans par composante

}  // namespace

EffectPatterns::EffectPatterns(const std::filesystem::path& dir) {
    std::ifstream f(dir / "arc00/entry000.bin", std::ios::binary);
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    constexpr size_t count = kPatterns * 2 * kRows;
    if (d.size() < kPatternPlace + 4 * count) return;
    // un mot long par ligne : le même mot pour les plans pairs et impairs
    for (size_t k = 0; k < count; ++k) words_.push_back(static_cast<uint16_t>(d[kPatternPlace + 4 * k] << 8 | d[kPatternPlace + 4 * k + 1]));
}

uint16_t EffectPatterns::mask(int effect, int pass, int row) const {
    const int k = (pass + row) % kRows;
    if (effect < kPatterns) return word(effect, k);
    return static_cast<uint16_t>(word(effect - kPatterns, 2 * k) | word(effect - kPatterns, 2 * k + 1));
}

ScreenEffect::ScreenEffect(int mode, int effect, Box box, const Pixels& before, const Pixels& after, const Palette& from, const Palette& to,
                           const EffectPatterns& patterns)
    : mode_(mode), effect_(std::clamp(effect, 0, 2 * EffectPatterns::kPatterns - 1)), box_(box), shown_(before), after_(after), from_(from), to_(to),
      colours_(from), patterns_(&patterns) {
    box_.x2 = std::min(box_.x2, kScreenW - 1);
    box_.y2 = std::min(box_.y2, kScreenH - 1);
    switch (mode) {
    case kFadeIn: from_ = colours_ = {}; steps_ = kMixes; break;
    case kFadeOut: to_ = {}; steps_ = kMixes; break;
    case kOpenFrame:
    case kCloseFrame: steps_ = std::min(box_.x2 - box_.x1, box_.y2 - box_.y1) / 2 + 1; break;
    case kDissolveWithColours:
    case kDissolve:
        if (mode == kDissolve) to_ = from_;
        box_.x1 &= ~15;
        columns_ = (box_.x2 >> 4) + 1 - (box_.x1 >> 4);
        bands_ = (box_.y2 - box_.y1 + 16) / 16;
        if (patterns.ok() && columns_ > 0 && bands_ > 0) { steps_ = bands_ * (effect_ < EffectPatterns::kPatterns ? 16 : 8); break; }
        shown_ = after_;
        [[fallthrough]];
    default: colours_ = to_;
    }
}

int ScreenEffect::inset() const {
    // un cadre sur deux, puis les autres
    const int first = steps_ - steps_ / 2, k = step_ < first ? 2 * step_ : 2 * (step_ - first) + 1;
    return mode_ == kOpenFrame ? steps_ - 1 - k : k;
}

double ScreenEffect::wait() const {
    if (done()) return 0;
    // durées relevées sur la routine d'origine
    if (mode_ == kFadeIn || mode_ == kFadeOut) return 15.573;
    if (mode_ == kOpenFrame || mode_ == kCloseFrame) {
        const double height = (box_.y2 - box_.y1 - 2 * inset() - 1) / 198.0;     // de 0 (au centre) à 1 (tout l'écran)
        return mode_ == kOpenFrame ? 4.376 + 11.523 * height : 3.279 + 8.21 * height;
    }
    const int pass = step_ / bands_, band = step_ % bands_, rows = std::min(16, box_.y2 - box_.y1 + 1 - 16 * band);
    double cycles = columns_ * (202.0 * rows + 56) + 50;
    if (band == bands_ - 1) cycles += 4720.0 * (effect_ >= EffectPatterns::kPatterns ? 3 : pass % 2 ? 1 : 2) + 300;
    return cycles / kCyclesPerMs;
}

void ScreenEffect::mix(int calls) {
    mixed_ += calls;
    for (size_t k = 0; k < colours_.size(); ++k) {
        int c = 0;
        for (int part = 0; part < 3; ++part) {      // rouge, vert, bleu
            const int shift = 8 - 4 * part, done = std::min((mixed_ + 2 - part) / 3, 8);
            c |= ((from_[k] >> shift & 7) * (8 - done) + (to_[k] >> shift & 7) * done) / 8 << shift;
        }
        colours_[k] = static_cast<uint16_t>(c);
    }
}

void ScreenEffect::outline(int inset) {
    const int x1 = box_.x1 + inset, y1 = box_.y1 + inset, x2 = box_.x2 - inset, y2 = box_.y2 - inset;
    auto plot = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= kScreenW || y >= kScreenH) return;
        const size_t o = static_cast<size_t>(y) * kScreenW + static_cast<size_t>(x);
        // l'ouverture ajoute ses points à un écran noir ; la fermeture n° 1 noircit
        if (mode_ == kOpenFrame && effect_ > 1) shown_[o] |= after_[o];
        else shown_[o] = effect_ == 1 ? uint8_t{0} : after_[o];
    };
    for (int x = x1; x <= x2; ++x) { plot(x, y1); plot(x, y2); }
    for (int y = y1; y <= y2; ++y) { plot(x1, y); plot(x2, y); }
}

void ScreenEffect::advance() {
    if (done()) return;
    if (mode_ == kFadeIn || mode_ == kFadeOut) mix(1);
    else if (mode_ == kOpenFrame || mode_ == kCloseFrame) outline(inset());
    else {
        const int pass = step_ / bands_, band = step_ % bands_;
        for (int row = 0; row < 16 && band * 16 + row <= box_.y2 - box_.y1; ++row) {
            const uint16_t mask = patterns_->mask(effect_, pass, row);
            const size_t at = static_cast<size_t>(box_.y1 + band * 16 + row) * kScreenW + static_cast<size_t>(box_.x1);
            for (int x = 0; x < columns_ * 16; ++x)
                if (mask & 0x8000 >> x % 16) shown_[at + static_cast<size_t>(x)] = after_[at + static_cast<size_t>(x)];
        }
        // couleurs, à la fin de chaque passage : 24 crans en tout
        if (band == bands_ - 1) mix(effect_ >= EffectPatterns::kPatterns ? 3 : pass % 2 ? 1 : 2);
    }
    ++step_;
}

}  // namespace maupiti
