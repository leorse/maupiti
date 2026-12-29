#include "mode_choice.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

#include "jukebox.hpp"
#include "ui.hpp"

namespace maupiti {

namespace {
constexpr double kFadeInMs = 2000, kFadeOutMs = 700;
constexpr int kLeft = 88, kWidth = 144, kHeight = 23;              // un bouton : bambou, fond noir, bambou
constexpr int kTop[2] = {143, 171};
constexpr const char* kLabels[2] = {"voix d'origine", "voix améliorées"};

// l'embarcadère : archive de son décor, banque de sons (table $BAF0) et sa séquence de jour ($BB9C, à 10 h)
constexpr int kPierArchive = 38, kPierBank = 9, kDaySequence = 0;

uint32_t shade(uint32_t argb, double level) {
    auto part = [&](int shift) { return static_cast<uint32_t>((argb >> shift & 0xFF) * level + 0.5) << shift; };
    return 0xFF000000u | part(16) | part(8) | part(0);
}
}  // namespace

void ModeChoice::Bird::load(size_t at) {
    const auto& e = s->path[at];
    entry = at;
    cur = e.start >= 0 ? e.start : e.table;
    delay = e.delay;
    count = e.count;
}

void ModeChoice::Bird::step() {
    if (--delay > 0) return;
    delay = s->path[entry].delay;
    if (--count < 0) {
        size_t next = entry + 1;
        if (next >= s->path.size() || s->path[next].delay == RoomSprite::kMarker) next = 0;
        load(next);
        return;
    }
    const auto& f = s->frames;
    if (static_cast<size_t>(cur) + 1 < f.size() && f[static_cast<size_t>(cur) + 1].row >= 0) ++cur;
    else cur = s->path[entry].table;
}

ModeChoice::ModeChoice(const Pack& pack, AtariMusic* music, Edition selected)
    : pack_(pack), music_(music), selected_(selected) {
    if (!music_) return;
    for (const Room& r : pack_.rooms())
        if (r.atari_archive == kPierArchive)
            for (const auto& w : r.walkers) {
                if (w.path.empty() || w.frames.empty()) continue;
                birds_.push_back({&w});
                birds_.back().load(0);
            }
    music_->volume(0);
    music_->room(kPierBank, kPierArchive);
    music_->call(0x164, kDaySequence);
}

void ModeChoice::update(uint32_t elapsed_ms) {
    const double before = level_;
    const double ms = std::min<uint32_t>(elapsed_ms, 100);          // fenêtre déplacée, première image : pas de saut
    level_ = std::clamp(level_ + (leaving_ ? -ms / kFadeOutMs : ms / kFadeInMs), 0.0, 1.0);
    if (level_ != before) {
        changed_ = true;
        if (music_) music_->volume(level_);
    }
    for (frame_ms_ += ms; frame_ms_ >= 20; frame_ms_ -= 20)
        for (Bird& b : birds_) {
            if (const int sound = b.sound()) music_->call(0x138, static_cast<unsigned>(sound - 1));   // sans effet tant qu'il joue
            b.step();
        }
    if (done() && music_) {
        music_->stop();
        music_->volume(1);
        birds_.clear();
    }
}

void ModeChoice::render(Screen& scr) const {
    Palette pal = *pack_.title().palette;
    auto color = [&](int c) { return shade(st_to_argb(pal[static_cast<size_t>(c)]), level_); };
    scr.clear();
    const Image& ship = pack_.title();
    const Image& bamboo = pack_.menubar();
    auto put = [&](const Image& im, int sx, int sy, int x, int y) {
        const uint8_t v = im.pixels[static_cast<size_t>(sy) * im.width + sx];
        if (v < 16) scr.fill(x, y, 1, 1, color(v));
    };
    for (int y = 0; y < ship.height; ++y)
        for (int x = 0; x < ship.width; ++x) put(ship, x, y, ship.x + x, ship.y + y);
    const Font& f = pack_.font8();
    for (int k = 0; k < 2; ++k) {
        const bool on = k == static_cast<int>(selected_);
        scr.fill(kLeft - 1, kTop[k] - 1, kWidth + 2, kHeight + 2, color(on ? 15 : 0));
        scr.fill(kLeft, kTop[k], kWidth, kHeight, color(0));
        for (int x = 0; x < kWidth; ++x)
            for (int y = 0; y < 3; ++y) {                           // tiges de bambou de la barre de menus
                put(bamboo, 24 + x, y, kLeft + x, kTop[k] + y);
                put(bamboo, 24 + x, y, kLeft + x, kTop[k] + kHeight - 3 + y);
            }
        const auto label = glyphs_from_utf8(kLabels[k]);
        scr.text(f, label, kLeft + (kWidth - text_width(f, label)) / 2, kTop[k] + (kHeight - f.height) / 2 + 1, color(on ? 15 : 12), kWidth);
    }
}

int ModeChoice::at(int x, int y) const {
    for (int k = 0; k < 2; ++k)
        if (x >= kLeft && x < kLeft + kWidth && y >= kTop[k] && y < kTop[k] + kHeight) return k;
    return -1;
}

void ModeChoice::other() {
    if (leaving_) return;
    selected_ = selected_ == Edition::Original ? Edition::Improved : Edition::Original;
    changed_ = true;
}

void ModeChoice::hover(int x, int y) {
    if (const int k = at(x, y); k >= 0 && k != static_cast<int>(selected_)) other();
}

void ModeChoice::click(int x, int y) {
    if (at(x, y) < 0) return;
    hover(x, y);
    accept();
}

void ModeChoice::accept() { leaving_ = true; }

Edition ModeChoice::last(const std::filesystem::path& file) {
    std::string word;
    std::ifstream(file) >> word;
    return word == "ameliorees" ? Edition::Improved : Edition::Original;
}

void ModeChoice::remember(const std::filesystem::path& file, Edition e) {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file);
    f << (e == Edition::Original ? "originales" : "ameliorees") << "\n";
    if (!f) std::fprintf(stderr, "choix non gardé (%s)\n", file.string().c_str());
}

}  // namespace maupiti
