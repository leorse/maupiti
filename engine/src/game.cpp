#include "game.hpp"
#include "logic/legacy.hpp"

#include <optional>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "jukebox.hpp"
#include "lighting.hpp"

namespace maupiti {

namespace {
constexpr uint32_t kDescriptor1 = 0x9FF00;     // descripteurs rendus par les services 1 et 6 (zone libre)
constexpr uint32_t kDescriptor6 = 0x9FF10;
constexpr double kTickMs = 2020.0 / 36;        // Host::tick ajoute 2 tous les 36 appels ; Atari : toutes les 101 trames ($10646)
constexpr uint64_t kInstrPerMs = 4000;         // vitesse d'exécution de la logique
// couleur transparente de la planche des menus et du curseur : 2 pour maup.exe, dans son ordre VGA (bits
// inversés) ; c'est la couleur 4 dans l'ordre Atari de nos images
constexpr uint8_t kSkinClear = 4;
constexpr int kLogicTables = 0x2A;             // ressource des tables de la logique (archive Atari 9)
// endroits de la logique où elle attend un clic (adresse de retour, voir Host::on_poll)
constexpr uint16_t kWaitMain = 0xE544, kWaitPerson = 0xDCA5, kWaitTalk = 0x8CB1;
}  // namespace

Game::Game(const Pack& pack, const std::filesystem::path& pack_dir, AtariMusic* music)
    : pack_(pack), host_(pack_dir / "atari"), music_(music), atari_dir_(pack_dir / "atari") {
    {   // ressource n -> archive (table du chargeur Atari)
        std::ifstream f(atari_dir_ / "map.bin", std::ios::binary);
        atari_map_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    if (!host_.ok()) { error_ = host_.error(); return; }
    host_.on_service = [this](int n, const std::vector<uint16_t>& w) {
        if (const char* t = std::getenv("MAUPITI_SONS");                 // diagnostic : services du son (all : tous)
            t && ((n >= 43 && n <= 51) || (t[0] == 'a' && n != 3 && n != 4 && n != 5 && n != 22 && n != 37))) {
            std::fprintf(stderr, "son %d :", n);
            for (uint16_t x : w) std::fprintf(stderr, " %04X", x);
            std::fputc(10, stderr);
        }
        if (n != 2) return service(n, w);
        // menus : maup.exe les dessine aussi directement à l'écran (pas de recopie ensuite)
        dirty_ = {kScreenW, kScreenH, -1, -1};
        const uint32_t r = service(n, w);
        if (dirty_[2] >= 0) flip(dirty_[0], dirty_[1], dirty_[2], dirty_[3]);
        return r;
    };
    host_.on_load = [this](int id, int sub, uint32_t dest, uint32_t size) {
        // un nouveau bloc remplace ceux qu'il recouvre
        for (auto it = loaded_.begin(); it != loaded_.end();)
            it = (it->first < dest + size && dest < it->first + it->second.size) ? loaded_.erase(it) : std::next(it);
        loaded_[dest] = {id, sub, size};
        if (id == 0x28 && sub == 0) text_table_ = dest;   // table des longueurs des textes (base des n°)
        if (id == kLogicTables) summon_in_tables(dest, size);
        last_res_ = id;                                     // [0x65F] de maup.exe : dernière ressource chargée
    };
    host_.new_game = [this]() { return (from ? *from : pack_.start_state()).to_logic(); };
    host_.on_poll = [this](uint16_t where, uint32_t frame) { on_wait(where, frame); };
    host_.tick_per_read = false;
    patterns_ = EffectPatterns(atari_dir_);
    ok_ = true;
}

bool Game::start() {
    if (!ok_) return false;
    if (!original_logic) {
        bridge_.run(run_game());
        bridge_.step();                             // jusqu'à l'écran de départ
        return true;
    }
    if (!host_.load_reference(reference)) { error_ = host_.error(); return false; }
    // bruitages que la version PC ignore : l'Atari les joue
    bridge_.fill_stub(legacy::kBankSound, [this](int n) { bank_sound(n); });
    bridge_.fill_stub(legacy::kEffectSound, [this](int n) { effect_sound(n); });
    if (!host_.boot()) { error_ = host_.error(); return false; }
    host_.run_slice(20'000'000);
    return true;
}

void Game::update(uint32_t elapsed_ms) {
    if (!ok_) return;
    tick_acc_ += static_cast<double>(elapsed_ms) * time_scale;
    while (tick_acc_ >= kTickMs) {
        tick_acc_ -= kTickMs;
        if (!clock_stopped && !(frozen_ && effects_.empty())) host_.tick();
        ++ticks_;
    }
    // animations du décor : une étape par trame de l'Atari (50 Hz), même quand la logique attend
    anim_acc_ += elapsed_ms;
    if (anim_acc_ > 500) anim_acc_ = 500;
    for (; anim_acc_ >= 20; anim_acc_ -= 20)
    {
        if (decor_step()) changed_ = true;
        if (cursor_tick() && mouse_x_ >= 0 && cursor_drawn()) changed_ = true;
    }
    // la logique voit la souris bouger (menus qui s'ouvrent au survol), sauf si un clic attend d'être lu : il garde sa place
    if (mouse_moved_ && host_.input && host_.idle() && !host_.be16(host_.input)) {
        host_.set_be16(host_.input + 2, static_cast<uint16_t>(mouse_x_));
        host_.set_be16(host_.input + 4, static_cast<uint16_t>(mouse_y_));
        mouse_moved_ = false;
    }
    // vitesse d'un PC de l'époque (environ 4 millions d'instructions par seconde) : la logique compte aussi
    // sur la durée de ses boucles
    if (effect_step(elapsed_ms)) return;            // transition d'écran
    clock_ms_ += elapsed_ms;
    if (markers_moving_) {                          // déplacement des marqueurs : la logique attend la fin
        // maup.exe avance chaque marqueur d'un point par pas (axe principal), environ 8 ms par pas
        const double step = elapsed_ms / 8.0;
        bool done = true;
        for (auto& m : markers_) {
            const double dx = m.tx - m.x, dy = m.ty - m.y;
            const double d = std::max(std::abs(dx), std::abs(dy));
            if (d <= step) { m.x = m.tx; m.y = m.ty; }
            else { m.x += dx * step / d; m.y += dy * step / d; done = false; }
        }
        changed_ = true;
        if (!done) return;
        markers_moving_ = false;
        for (auto& m : markers_) m.pending = false;
    }
    if (swoon_step(elapsed_ms)) return;             // étourdissement
    if (speaking_) {                                // réplique en cours : la logique attend (au moins 1 s)
        const bool busy = voice_busy ? voice_busy() : false;
        if (lips_.active())
            show_face(lips_.picture(voice_position && ((frozen_ && busy) || (voice_shape && voice_shape())) ? voice_position() : static_cast<double>(clock_ms_ - speak_start_)));
        if (busy || clock_ms_ - speak_start_ < speak_min_) return;
        speaking_ = false;
        if (std::exchange(frozen_, false) && music_) music_->freeze(false);
        lips_.stop();
        show_face(0);
    }
    if (original_logic) host_.run_slice(static_cast<uint64_t>(std::min<uint32_t>(elapsed_ms, 100)) * kInstrPerMs);
    else bridge_.step();
}

void Game::click(int x, int y, int button) { host_.click(x, y, button); }

GameState Game::live() {
    const auto& m = host_.cpu().mem;
    return GameState::from_logic(std::span(m).subspan(host_.zone(), GameState::kLogicSize));
}

void Game::set_live(const GameState& s) {
    const auto d = s.to_logic();                    // les derniers octets n'appartiennent pas à GameState
    std::copy(d.begin(), d.begin() + 0x99B, host_.cpu().mem.begin() + host_.zone());
}

// Convocations du mode de test : le personnage est dans ce lieu à cette demi-heure (table horaire de la logique)
void Game::summon_in_tables(uint32_t dest, uint32_t size) {
    uint32_t base = dest;                           // sur PC, 8 octets d'en-tête avant la table des tailles
    if (host_.be16(base) != 516 * 2) base += 8;
    if (host_.be16(base) != 516 * 2 || size < 0x1000) return;
    for (const auto& s : summons)
        host_.cpu().wb(base + host_.be16(base) + (s.half_hour - GameTime::kFirst) * LogicTables::kPersons + s.person,
                       static_cast<uint8_t>(s.room));
}

// Écran d'interrogatoire (0x8A43) : paramètres dans son cadre de pile
void Game::read_talk(uint32_t frame) {
    auto& cpu = host_.cpu();
    auto arg = [&](int k) { return static_cast<int16_t>(cpu.rw(frame + k)); };
    talk_.active = true;
    talk_.person = arg(0x16);
    talk_.question = arg(0x1A);
    talk_.item = arg(0x18);
    if (talk_.question >= 1 && talk_.question <= 5) talk_.item %= LogicTables::kStride[talk_.question];
    talk_.text = arg(0x1C) > 0 ? 1137 + arg(0x1C) : -1;         // -1 : il se tait
    talk_.mood = arg(0x10);
    const uint32_t soothed = x86::Cpu::lin(static_cast<uint16_t>(arg(0x0A)), static_cast<uint16_t>(arg(0x08)));
    talk_.refuses = arg(0x12) != 0 && talk_.mood > 3 && static_cast<int16_t>(cpu.rw(soothed)) < 0x3E7;
    talk_.pressure = static_cast<int16_t>(cpu.rw(host_.zone() - 0x166 + 0x88));
}

// Réplique en cours de diction : la logique attend sa fin dans 0x1773, appelé par l'écran d'interrogatoire ;
// on remonte les cadres jusqu'à lui pour afficher la question sans attendre
void Game::find_talk() {
    auto& cpu = host_.cpu();
    const uint16_t ss = cpu.s[x86::SS];
    auto word = [&](int at) { return cpu.rw(x86::Cpu::lin(ss, static_cast<uint16_t>(at))); };
    uint16_t bp = cpu.r[x86::BP];
    for (int k = 0; k < 8; ++k) {
        const uint16_t back = word(bp + 2), up = word(bp);     // appel proche
        if (back > 0x8C02 && back <= 0x8C58) return read_talk(x86::Cpu::lin(ss, up));
        if (up <= bp) return;
        bp = up;
    }
}

void Game::on_wait(uint16_t where, uint32_t frame) {
    if (where == kWaitTalk) read_talk(frame);
    // mode de test : interroger quelqu'un, comme un joueur qui clique sur son nom puis sur « Interroger »
    if (interrogate >= 0 && where == kWaitMain && host_.idle()) {
        const auto at = pack_.tables().person_click(interrogate);
        host_.click(at[0], at[1]);
    } else if (interrogate >= 0 && where == kWaitPerson) {
        const auto at = pack_.tables().question_click();
        host_.click(at[0], at[1]);
        interrogate = -1;
    }
}

const Game::Loaded* Game::loaded_at(uint32_t addr, uint32_t* base) const {
    auto it = loaded_.upper_bound(addr);
    if (it == loaded_.begin()) return nullptr;
    --it;
    if (addr >= it->first + it->second.size) return nullptr;
    if (base) *base = it->first;
    return &it->second;
}

// Curseurs animés de la bibliothèque Atari : images 16x16 tirées de la planche (table $12F1A : 22 images, puis les
// 6 marqueurs de la carte en 16x12), séquences par forme ($12F52 → $12F64, -1 = boucle)
namespace {
constexpr int kCursorImage[28][2] = {
    {240, 0}, {256, 0}, {272, 0}, {288, 0}, {304, 0},                     // 0-3 main, 4 loupe
    {240, 16}, {256, 16}, {272, 16}, {288, 16}, {304, 16},                // 5-8 flèche, 9 souris d'attente
    {240, 32}, {256, 32}, {272, 32}, {288, 32}, {304, 32},                // 10-14 souris d'attente
    {0, 48}, {16, 48}, {32, 48}, {48, 48}, {64, 48}, {240, 48}, {256, 48},
    {128, 36}, {144, 36}, {160, 36}, {176, 36}, {192, 36}, {208, 36}};    // 22-27 marqueurs (12 lignes)
const std::vector<int> kCursorSeq[9] = {
    {20}, {0, 1, 2, 3, 2, 1}, {4}, {5, 6, 7, 8, 7, 6}, {9, 10, 11, 10, 9, 10, 11, 12, 13, 14, 13, 12, 11, 10},
    {15, 16, 17, 18, 19, 18, 17, 16}, {21}, {22, 23, 24, 23}, {25, 26, 27, 26}};
}  // namespace

void Game::render(Screen& scr) const {
    if (!swoon_.steps.empty()) return render_swoon(scr);
    auto& px = const_cast<std::vector<uint32_t>&>(scr.pixels());
    const ScreenEffect::Pixels& screen = displayed();
    const Palette& pal = effects_.empty() ? lit_ : effects_.front().effect->palette();
    for (size_t i = 0; i < screen.size(); ++i) px[i] = st_to_argb(pal[screen[i] & 15]);
    const std::vector<uint8_t>* front = current_room_ >= 0 ? &pack_.rooms()[current_room_].front : nullptr;
    if (front && front->empty()) front = nullptr;
    // animations du décor : par bloc de 16 pixels d'une ligne, seulement si l'écran y montre l'image de départ
    for (const auto& run : anims_) {
        const Anim& a = *run.a;
        for (int y = 0; y < a.height; ++y)
            for (int bx = 0; bx < a.width; bx += 16) {
                if (!anim_block_shown(run, y, bx)) continue;
                for (int x = bx; x < bx + 16; ++x) {
                    const int X = a.x + x, Y = a.y + y;
                    if (X < run.clip[0] || X >= run.clip[2] || Y < run.clip[1] || Y >= run.clip[3]) continue;
                    if (front && (*front)[static_cast<size_t>(Y) * kScreenW + X]) continue;
                    px[static_cast<size_t>(Y) * kScreenW + X] = st_to_argb(pal[a.pixel(run.frame, x, y) & 15]);
                }
            }
    }
    // sprites mobiles, le premier par-dessus les autres ; par ligne, seulement là où l'écran montre le décor
    for (size_t n = walkers_.size(); n-- > 0;) {
        const Walker& k = walkers_[n];
        if (!k.alive || k.x < 0 || current_room_ < 0) continue;
        const Room& r = pack_.rooms()[current_room_];
        const int first = k.s->frames[static_cast<size_t>(k.cur)].row;
        const int x2 = std::min(r.image.x + r.image.width, kScreenW), y2 = std::min(r.image.y + r.image.height, kScreenH);
        for (int y = 0; y < k.s->height; ++y) {
            const int Y = k.y + y;
            const auto row = static_cast<size_t>(first + y);
            if (Y < r.image.y || Y >= y2 || row >= k.s->rows->size()) continue;
            const auto& line = (*k.s->rows)[row];
            const size_t at = static_cast<size_t>(Y) * kScreenW;
            bool shown = true;
            for (int X = std::max(k.x, r.image.x); X < std::min(k.x + 16, x2) && shown; ++X) shown = screen[at + X] == scene_[at + X];
            if (!shown) continue;
            for (int X = std::max(k.x, r.image.x); X < std::min(k.x + 16, x2); ++X) {
                const uint8_t v = line[static_cast<size_t>(X - k.x)];
                if (v < 16 && (r.front.empty() || !r.front[at + X])) px[at + X] = st_to_argb(pal[v]);
            }
        }
    }
    for (size_t k = 0; k < markers_.size(); ++k) {  // formes 7 et 8 de la planche (128,36) et (176,36), 16x12
        const Marker& m = markers_[k];
        if (!m.shown || (in_transition() && !effects_.front().markers[k])) continue;
        const int sx = k == 0 ? 128 : 176, sy = 36, x0 = static_cast<int>(m.x), y0 = static_cast<int>(m.y);
        // couleur transparente : 2 pour maup.exe, mais la planche PC n'en a pas (fond 4) : celle du coin
        const uint8_t clear = skin_[static_cast<size_t>(sy) * kScreenW + sx];
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 16; ++x) {
                const uint8_t v = skin_[static_cast<size_t>(sy + y) * kScreenW + sx + x];
                const int X = x0 + x, Y = y0 + y;
                if (v == kSkinClear || v == clear || X < 0 || Y < 0 || X >= kScreenW || Y >= kScreenH) continue;
                px[static_cast<size_t>(Y) * kScreenW + X] = st_to_argb(pal_[v & 15]);
            }
    }
    if (mouse_x_ >= 0 && (in_transition() ? effects_.front().cursor : cursor_drawn())) {   // curseur Atari : image courante de l'animation, 16x16
        const int sx = kCursorImage[cursor_image_][0], sy = kCursorImage[cursor_image_][1];
        const int rows = cursor_image_ >= 22 ? 12 : 16;
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < 16; ++x) {
                const uint8_t v = skin_[static_cast<size_t>(sy + y) * kScreenW + sx + x];
                const int X = mouse_x_ + x, Y = mouse_y_ + y;
                if (v == kSkinClear || X >= kScreenW || Y >= kScreenH) continue;
                px[static_cast<size_t>(Y) * kScreenW + X] = st_to_argb(pal_[v & 15]);
            }
    }
}

bool Game::cursor_tick() {
    // une trame (Atari $1055E, à chaque VBL) : l'image affichée est celle du rang courant, puis le compteur
    // décroît ; à 0 il repart de la vitesse et le rang avance (retour au début en fin de séquence)
    if (cursor_shape_ < 0 || cursor_shape_ > 8) return false;
    const auto& seq = kCursorSeq[cursor_shape_];
    if (cursor_step_ >= static_cast<int>(seq.size())) cursor_step_ = 0;
    const int shown = seq[cursor_step_];
    if (--cursor_count_ <= 0) {
        cursor_count_ = cursor_speed_;
        if (++cursor_step_ >= static_cast<int>(seq.size())) cursor_step_ = 0;
    }
    const bool c = shown != cursor_image_;
    cursor_image_ = shown;
    return c;
}

void Game::context_music() {
    // moteur Atari $BA48 : code de la table $BAF0 pour le contexte ; la cabine (0x19) joue sa banque la
    // première fois, puis alterne les banques 0x1E / 0x21 ; $FE : banques 0x22-0x26 à tour de rôle ;
    // $FF : banques 0x27, 0x1F, 0x28, 0x29 ; $FD, $FC : la musique en cours continue
    cabin_jingle_ = false;
    room_code_ = -1;
    jingle_on_ = search_sound_ = false;
    if (!music_ || music_context_ < 0) return;
    if (music_context_ == 0x19 && cabin_started_) {
        static constexpr int kCabin[2] = {0x21, 0x1E};
        cabin_toggle_ ^= 1;
        cabin_jingle_ = true;
        sound([n = kCabin[cabin_toggle_]](AtariMusic& m) { m.effect(n, 0x148, 0x44); });
        return;
    }
    if (music_context_ == 0x19) cabin_started_ = true;
    const int code = music_->music_code(music_context_);
    if (code < 0) return;
    if (code == 0xFE) {
        map_cycle_ = map_cycle_ >= 4 ? 0 : map_cycle_ + 1;
        sound([n = 0x22 + map_cycle_](AtariMusic& m) { m.effect(n); });
    } else if (code == 0xFF) {
        static constexpr int kCycle[4] = {0x27, 0x1F, 0x28, 0x29};
        ff_cycle_ = ff_cycle_ >= 3 ? 0 : ff_cycle_ + 1;
        sound([n = kCycle[ff_cycle_]](AtariMusic& m) { m.effect(n); });
    } else if (code < 0x80) {
        // pas de morceau : la banque n'est qu'un jeu de sons pour l'ambiance du lieu
        const int arc = music_context_ < 30 && music_context_ < static_cast<int>(atari_map_.size())
                            ? atari_map_[music_context_] : -1;
        room_code_ = code >= 0x14 ? code - 0x14 : code;
        sound([n = room_code_, arc](AtariMusic& m) { m.room(n, arc); });
    }
}

// Zones animées et sprites d'un lieu, dans l'état de l'heure qu'il est ($12614)
void Game::start_decor(int room, int resource) {
    const Room& r = pack_.rooms()[static_cast<size_t>(room)];
    anims_.clear();
    walkers_.clear();
    start_anims(r);
    current_room_ = room;
    current_room_res_ = resource;
    scene_.assign(work_.begin(), work_.end());
    for (const RoomSprite& s : r.walkers) {
        if (!moving_sprites) break;
        Walker k;
        k.s = &s;
        k.path = s.path;
        k.x = s.x;
        k.y = s.y;
        walker_load(k, 0);
        walkers_.push_back(std::move(k));
    }
    place_movers();
}

void Game::start_anims(const Room& r) {
    // $128C8 puis $12816 : chaque animation commence sur la première image de la table de sa première entrée
    for (const Anim& a : r.programs) {
        if (a.program.empty() || a.program[0].table < 0 || !a.work) continue;
        AnimRun run;
        run.a = &a;
        run.loop = a.program.size() > 1 && a.program[1].table >= 0 ? 1 : 0;
        anim_load(run, 0);
        run.frame = a.tables[static_cast<size_t>(run.table)];
        // sur l'Atari, le masque de l'écran ($12EF2) protège l'interface : l'animation reste dans le décor
        run.clip[0] = r.image.x;
        run.clip[1] = r.image.y;
        run.clip[2] = r.image.x + r.image.width;
        run.clip[3] = r.image.y + r.image.height;
        run.base.resize(static_cast<size_t>(a.width) * a.height);
        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x) {
                const uint8_t v = a.pixel(run.frame, x, y);
                run.base[static_cast<size_t>(y) * a.width + x] = v;
                const int X = a.x + x, Y = a.y + y;
                if (X >= run.clip[0] && X < run.clip[2] && Y >= run.clip[1] && Y < run.clip[3]) plot(X, Y, v);
            }
        if (std::getenv("MAUPITI_DEBUG")) {
            std::fprintf(stderr, "animation (%d,%d) %dx%d, tables", a.x, a.y, a.width, a.height);
            for (uint16_t t : a.tables) std::fprintf(stderr, " %04x", t);
            std::fprintf(stderr, "\n  programme");
            for (const auto& e : a.program) std::fprintf(stderr, " [%d %d %d %d]", e.table, e.delay, e.pause, e.repeat);
            std::fprintf(stderr, "\n");
        }
        anims_.push_back(std::move(run));
    }
    changed_ = true;
}

bool Game::anim_block_shown(const AnimRun& run, int y, int bx) const {
    const Anim& a = *run.a;
    bool any = false;                               // au moins un pixel dans le décor
    for (int x = bx; x < bx + 16; ++x) {
        const int X = a.x + x, Y = a.y + y;
        if (X >= kScreenW || Y >= kScreenH || x >= a.width) return false;
        if (X < run.clip[0] || X >= run.clip[2] || Y < run.clip[1] || Y >= run.clip[3]) continue;   // hors décor
        any = true;
        if (displayed()[static_cast<size_t>(Y) * kScreenW + X] != run.base[static_cast<size_t>(y) * a.width + x])
            return false;
    }
    return any;
}

void Game::anim_load(AnimRun& run, size_t entry) {
    const Anim::Entry& e = run.a->program[entry];
    run.entry = entry;
    run.table = run.cur = std::max(e.table, 0);
    run.c1 = run.r1 = e.delay;
    run.c2 = run.r2 = e.pause;
    run.c3 = run.r3 = e.repeat;
}

int Game::kept_movers(int resource) {
    static constexpr int kKept[] = {0, 1, 5, 11, 15, 19, 25, 27, 29};       // table $10E54
    if (std::find(std::begin(kKept), std::end(kKept), resource) == std::end(kKept)) return -1;
    return resource == 1 ? 0 : resource;            // les lieux 1 et 2 partagent les leurs : le même ventilateur, vu des deux pièces
}

int Game::decor_step() {
    // dans l'ordre de l'entrée 3 ; un sprite qui disparaît arrête la trame ($12E4E) : les suivants attendent la prochaine
    int changed = 0;
    size_t a = 0, w = 0;
    while (a < anims_.size() || w < walkers_.size()) {
        if (w == walkers_.size() || (a < anims_.size() && anims_[a].a->slot < walkers_[w].s->slot)) {
            changed += anim_step(anims_[a++]);
            continue;
        }
        Walker& k = walkers_[w++];
        const bool before = k.alive;
        changed += walker_step(k);
        if (before && !k.alive) break;
    }
    return changed;
}

void Game::run_segment(int mover, int segment, bool chained) {
    // $10F2A, $10F56 : segments 0 fermé, 1 ouvert, 2 se ferme, 3 s'ouvre. Le premier commence à son entrée 0 et se répète
    // depuis la 1. chained (d2 non nul) : les autres commencent à leur entrée 1 et se répètent depuis la 2, et l'image en
    // cours finit sa table avant ; sinon ils commencent tout de suite, à leur entrée 0 (la position de départ).
    const Room& r = pack_.rooms()[current_room_];
    if (mover < 0 || mover >= static_cast<int>(r.movers.size())) return;
    for (auto& run : anims_) {
        const int index = run.a->slot;
        if (index >= 16 || !(r.movers[mover] >> index & 1)) continue;
        const auto& program = run.a->program;
        size_t at = 0;
        for (int k = 0; k < segment && at < program.size(); ++at) k += program[at].table < 0;
        if (segment && chained) ++at;
        if (at >= program.size() || program[at].table < 0) continue;
        const int before = run.table, cur = run.cur;
        const unsigned next = cur < static_cast<int>(run.a->tables.size()) ? run.a->tables[static_cast<size_t>(cur)] : 0;
        const bool unfinished = next > 0 && next < 0x8000;
        anim_load(run, at);
        run.loop = at + 1;
        if (chained) run.cur = unfinished ? cur : before;       // ($10F9E : finie, elle repasse une fois)
    }
    for (auto& k : walkers_) {                      // sprites ($10FC4)
        if (k.s->slot >= 16 || !(r.movers[mover] >> k.s->slot & 1)) continue;
        if (current_room_res_ == 18) {              // lieu 19 : les gouttes ralentissent avec l'heure
            for (const size_t n : {size_t{1}, size_t{5}})
                if (n < k.path.size()) k.path[n].delay = live().half_hour - 0x11;
            continue;
        }
        size_t at = 0;
        for (int n = 0; n < (segment & 3) && at < k.path.size(); ++at) n += k.path[at].delay == RoomSprite::kMarker;
        if (at >= k.path.size() || k.path[at].delay == RoomSprite::kMarker) continue;
        k.loop = at;                                // pris en fin de segment courant…
        if (!chained) walker_load(k, at);           // … ou tout de suite
    }
}

void Game::walker_load(Walker& k, size_t entry) {
    const auto& e = k.path[entry];
    k.entry = entry;
    k.cur = e.start >= 0 ? e.start : e.table + (k.cur - k.table);
    k.table = e.table;
    if (k.cur >= static_cast<int>(k.s->frames.size()) || k.s->frames[static_cast<size_t>(k.cur)].row < 0) k.cur = k.table;
    k.delay = e.delay;
    k.period = e.period;
    k.count = e.count;
}

bool Game::walker_step(Walker& k) {
    if (!k.alive) return false;
    // $1096A : la piste d'ambiance de l'image, comme pour les animations (sans effet tant qu'elle joue)
    if (const int sound = k.s->frames[static_cast<size_t>(k.cur)].sound; sound && music_ && !in_transition() && scene_shown()) music_->call(0x138, sound - 1);
    if (--k.delay > 0) return false;
    const auto& e = k.path[k.entry];
    k.delay = e.delay;
    if (--k.period <= 0) {
        k.period = e.period;
        k.x += e.dx;
        k.y += e.dy;
        if (--k.count < 0) {                        // entrée suivante ; en fin de segment, son début ou plus rien
            size_t next = k.entry + 1;
            if (next >= k.path.size() || k.path[next].delay == RoomSprite::kMarker) {
                if (!k.s->loops) { k.alive = false; return true; }
                next = k.loop;
            }
            walker_load(k, next);
            return true;
        }
    }
    if (k.s->frames[static_cast<size_t>(k.cur) + 1].row < 0) k.cur = k.table; else ++k.cur;
    return true;
}

bool Game::scene_shown() const {
    if (current_room_ < 0 || talk_.active || scene_.size() != screen_.size()) return false;
    const Image& im = pack_.rooms()[current_room_].image;
    int same = 0, all = 0;
    for (int y = im.y; y < std::min(im.y + im.height, kScreenH); y += 8)
        for (int x = im.x; x < std::min(im.x + im.width, kScreenW); x += 4, ++all)
            same += screen_[static_cast<size_t>(y) * kScreenW + x] == scene_[static_cast<size_t>(y) * kScreenW + x];
    return same * 2 > all;
}

void Game::place_movers() {
    const Room& r = pack_.rooms()[current_room_];
    movers_hour_ = live().half_hour;
    std::vector<Mover> now(r.movers.size());
    const int store = kept_movers(current_room_res_);
    int last = 0;                                   // $10E2A : ceux d'après le dernier nommé par l'horaire restent au départ
    for (const auto& m : r.moves)
        if (m.half_hour <= movers_hour_ && m.mover < static_cast<int>(now.size())) {
            now[m.mover] = {m.state, m.half_hour};
            last = std::max(last, m.mover);
        }
    for (size_t k = 0; k < now.size(); ++k) {
        if (store >= 0 && k < movers_[0].size()) {
            Mover& kept = movers_[static_cast<size_t>(store)][k];
            if (kept.half_hour < now[k].half_hour) kept.state = now[k].state;
            now[k].state = kept.state;
        }
        if (static_cast<int>(k) <= last) run_segment(static_cast<int>(k), now[k].state & 1);
    }
    for (auto& run : anims_) {                      // $12816 : première image de l'état obtenu
        run.cur = run.table;
        run.frame = run.a->tables[static_cast<size_t>(run.table)];
    }
}

void Game::move_with_time(int half_hour, int step) {
    if (current_room_ < 0 || current_room_ >= static_cast<int>(pack_.rooms().size()) || half_hour <= movers_hour_) return;
    const int from = movers_hour_;
    movers_hour_ = half_hour;
    // $10E30 ne choisit pas d2, il reçoit ce que l'appelant y a laissé : le mélange des couleurs ($D3AA) quand la lumière
    // change, sinon le dessin de l'horloge ($1A610), nul sauf si l'aiguille des minutes est entre la demie et l'heure.
    const bool chained = light_changing(current_room_res_, {half_hour, step}) || (half_hour % 2 && step > 0);
    if (current_room_res_ == 18) run_segment(0, 0);
    const int store = kept_movers(current_room_res_);
    for (const auto& m : pack_.rooms()[current_room_].moves) {
        if (m.half_hour <= from || m.half_hour > half_hour) continue;
        if (store >= 0 && m.mover < static_cast<int>(movers_[0].size())) {
            Mover& kept = movers_[static_cast<size_t>(store)][m.mover];
            if (((kept.state ^ m.state) & 1) == 0) continue;
            kept.state = m.state;
        }
        run_segment(m.mover, m.state, chained);
    }
}

void Game::toggle_mover(int mover) {
    const int store = kept_movers(current_room_res_);
    if (current_room_ < 0 || store < 0 || mover < 0 || mover >= static_cast<int>(movers_[0].size())) return;
    Mover& kept = movers_[static_cast<size_t>(store)][mover];
    kept.state = (kept.state & 1) ^ 1;
    kept.half_hour = live().half_hour;
    run_segment(mover, kept.state | 2);
}

bool Game::anim_step(AnimRun& run) {
    // Atari $12CDE : délai entre deux images, puis pause après la table, puis répétitions, puis entrée suivante
    // (en fin de segment : retour à l'entrée 1)
    const Anim& a = *run.a;
    if (--run.c1 > 0) return false;
    if (run.c1 == 0) {
        if (run.cur >= static_cast<int>(a.tables.size())) return false;
        const unsigned v = a.tables[static_cast<size_t>(run.cur)];
        // $BC8A : bruitage de l'animation, seulement si elle se voit (pas sous la carte, une lettre...) : la
        // banque du lieu peut avoir été remplacée par une autre musique
        bool shown = false;
        for (int y = 0; y < a.height && !shown; ++y)
            for (int bx = 0; bx < a.width && !shown; bx += 16) shown = anim_block_shown(run, y, bx);
        if ((v & 15) && shown) {
            if (music_) music_->call(0x138, (v & 15) - 1);
            static const bool trace = std::getenv("MAUPITI_SONS") != nullptr;
            if (trace) std::fprintf(stderr, "animation : piste %u\n", (v & 15) - 1);
        }
        const bool changed = v != run.frame;
        run.frame = v;
        ++run.cur;
        if (run.cur < static_cast<int>(a.tables.size()) && a.tables[static_cast<size_t>(run.cur)] != 0xFFFF)
            run.c1 = run.r1;
        return changed;
    }
    if (--run.c2 > 0) return false;
    if (--run.c3 >= 0) {
        run.cur = run.table;
        run.c1 = run.r1;
        run.c2 = run.r2;
        return false;
    }
    size_t next = run.entry + 1;
    if (next >= a.program.size() || a.program[next].table < 0) next = run.loop;
    anim_load(run, next);
    return false;
}

void Game::stop_effects() {
    jingle_on_ = false;
    sound([](AtariMusic& m) { m.call(0x17E, 0); });
}

void Game::hour_sound(int h) {
    // Atari $BB12 (h = demi-heures depuis le 30.01 à 12 h, comme le service 46 de la version PC)
    if (!music_ || music_->lib(0xBB8E) < 0) return;
    const int ctx = music_context_;
    const int code = music_->music_code(ctx);
    if (code < 0 || code >= 0x80) return;           // carte, interrogatoire… ($BC84)
    // séquence de la banque du lieu : table $BB8E[code] -> liste $BB9C de couples (seuil, séquence)
    if (room_code_ >= 0 && room_code_ < 14) {
        const int off = music_->lib(0xBB8E + room_code_);
        const unsigned list = (static_cast<unsigned>(music_->lib(0xBB9C + off)) << 24 |
                               music_->lib(0xBB9D + off) << 16 | music_->lib(0xBB9E + off) << 8 |
                               music_->lib(0xBB9F + off));
        const int hh = h >= 0x30 ? h - 0x30 : h;
        unsigned a = list;
        for (int guard = 0; guard < 32 && music_->lib(a) >= 0 && hh >= music_->lib(a); ++guard) a += 2;
        const int seq = music_->lib(a + 1);
        if (seq >= 0 && seq < 0x80) sound([seq](AtariMusic& m) { m.call(0x164, static_cast<unsigned>(seq)); });
    }
    // heures marquantes ($BBFC : 5 couples heure, bruitage - 14), une seule fois : bruitage dans les lieux 0-6, 12
    bool special = false;
    for (int k = 0; k < 5; ++k)
        if (music_->lib(0xBBFC + 2 * k) == h) {
            special = true;
            if (!special_done_[k] && (ctx <= 6 || ctx == 12) && ctx >= 0) {
                special_done_[k] = true;
                const int level = music_->lib(0xB99E + ctx);
                sound([n = music_->lib(0xBBFD + 2 * k) + 14, level](AtariMusic& m) { m.call(0x148, static_cast<unsigned>(n), level & 0xFF); });
            }
        }
    // sinon, une fois sur 8 : bruitage d'ambiance suivant de la liste $BC5E
    if (!special) {
        rng_ = rng_ * 1103515245u + 12345u;
        if ((rng_ >> 16) % 8 == 0) {
            random_fx_ = random_fx_ >= 5 ? 0 : random_fx_ + 1;
            sound([n = music_->lib(0xBC5E + random_fx_)](AtariMusic& m) { m.call(0x144, static_cast<unsigned>(n)); });
        }
    }
    // échantillon 0x83 ($B906 : volume de la table $B92A du lieu), une seule fois, à l'heure 0x45
    if (h == 0x45 && !sample83_done_ && ctx >= 0 && ctx < 34) {
        sample83_done_ = true;
        if (const int v = music_->lib(0xB92A + ctx); v > 0)
            sound([v](AtariMusic& m) { m.call(0x14C, 0, v & 0xFF); });
    }
}

std::vector<Image> Game::atari_entry(int arc, int entry) const {
    char name[64];
    std::snprintf(name, sizeof name, "arc%02d/entry%03d.bin", arc, entry);
    std::ifstream f(atari_dir_ / name, std::ios::binary);
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    try { return d.empty() ? std::vector<Image>{} : decode_image_run(d); } catch (const std::exception&) { return {}; }
}

// Marque des coups sur le visage du personnage interrogé (Atari $1226E : dernière des trois images de chacun)
void Game::draw_bruise(bool shown) {
    if (interlocutor_ < 0 || interlocutor_ >= LogicTables::kPersons) return;
    const auto images = atari_entry(15, 3 * interlocutor_ + 3);
    if (images.empty()) return;
    const auto [x, y] = FacePictures::corner(interlocutor_);
    draw_image(images[0], x - 0x120, y);
    if (shown) flip(images[0].x + x - 0x120, y, images[0].x + x - 0x120 + images[0].width - 1, images[0].y + y + images[0].height - 1);
    if (shown) face_.bruise(images);
}

// Prépare les neuf images du visage, à partir de celui qui vient d'être dessiné (Atari $120C2)
void Game::prepare_face(bool beaten) {
    const auto [x, y] = FacePictures::corner(interlocutor_);
    std::vector<uint8_t> strip;
    for (int j = 0; j < FacePictures::kHeight; ++j)
        for (int i = 0; i < FacePictures::kWidth; ++i) strip.push_back(work_[static_cast<size_t>(y + j) * kScreenW + x + i]);
    face_.build(strip, atari_entry(15, 3 * interlocutor_ + 2));
    if (beaten) face_.bruise(atari_entry(15, 3 * interlocutor_ + 3));
    face_shown_ = 0;
}

void Game::start_lips(int reply, int pitch) {
    const int expressions = std::exchange(expressions_, -1);
    lips_.stop();
    if (expressions < 0 || quick_speech || !face_.ready()) return;
    if (!script_) script_.emplace(atari_dir_);
    lips_.start(script_->read(reply, pitch, expressions), voice_shape ? voice_shape() : nullptr);
}

// Comme l'original, directement à l'écran : le tampon de travail garde le visage au repos
void Game::show_face(int picture) {
    if (picture == face_shown_ || !face_.ready() || interlocutor_ < 0) return;
    face_shown_ = picture;
    const auto [x, y] = FacePictures::corner(interlocutor_);
    for (int j = 0; j < FacePictures::kHeight; ++j)
        for (int i = 0; i < FacePictures::kWidth; ++i) screen_[static_cast<size_t>(y + j) * kScreenW + x + i] = face_.at(picture, i, j);
    changed_ = true;
}

// Service 18 (Atari $D424). modes 2 et 3 : tout l'écran ; 4 et 5 : rectangle (x arrondis à 16) ; 0, 1, 6 : couleurs seules
void Game::screen_transition(int mode, int effect, ScreenEffect::Box box) {
    const bool instant = quick_speech || !transitions;
    ScreenEffect::Pixels before{};
    if (!instant && !closed_) before = screen_;
    if (mode == ScreenEffect::kOpenFrame || mode == ScreenEffect::kCloseFrame) flip(0, 0, kScreenW - 1, kScreenH - 1);
    else if (mode == ScreenEffect::kDissolve || mode == ScreenEffect::kDissolveWithColours)
        flip(box.x1 & 0xFFF0, box.y1, (box.x2 & 0xFFF0) + 15, std::min(box.y2, kScreenH - 1));
    const Palette from = lit_;
    // les cadres et la trame du mode 5 gardent les couleurs de l'écran
    if (mode == ScreenEffect::kFadeOut) lit_ = {};
    else if (mode == ScreenEffect::kFadeIn || mode == ScreenEffect::kDissolveWithColours || mode == ScreenEffect::kColours) lit_ = pal_;
    changed_ = true;
    if (instant) return;
    if (mode != ScreenEffect::kColours) closed_ = mode == ScreenEffect::kCloseFrame && effect == 1;
    if (mode == ScreenEffect::kOpenFrame || mode == ScreenEffect::kCloseFrame) box = {0, 0, kScreenW - 1, kScreenH - 1};
    Pending p;
    p.effect.emplace(mode, effect, box, before, screen_, from, pal_, patterns_);
    p.cursor = cursor_drawn();
    for (size_t k = 0; k < p.markers.size(); ++k) p.markers[k] = markers_[k].shown;
    effects_.push_back(std::move(p));
}

bool Game::effect_step(uint32_t elapsed_ms) {
    if (effects_.empty()) return false;
    effect_ms_ += std::min<uint32_t>(elapsed_ms, 100);
    changed_ = true;
    while (!effects_.empty()) {
        if (auto& e = effects_.front().effect) {
            if (!e->done()) {
                if (effect_ms_ < e->wait()) return true;
                effect_ms_ -= e->wait();
                e->advance();
                continue;
            }
            effects_.pop_front();
        } else {
            const auto action = std::move(effects_.front().action);
            effects_.pop_front();
            action();
        }
    }
    effect_ms_ = 0;
    return false;
}

void Game::after_effects(std::function<void()> action) {
    if (effects_.empty()) return action();
    Pending p;
    p.action = std::move(action);
    effects_.push_back(std::move(p));
}

void Game::sound(std::function<void(AtariMusic&)> play) {
    if (music_) after_effects([this, play = std::move(play)] { play(*music_); });
}

void Game::flip(int x1, int y1, int x2, int y2) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    x1 = std::max(x1, 0); y1 = std::max(y1, 0);
    x2 = std::min(x2, kScreenW - 1); y2 = std::min(y2, kScreenH - 1);
    for (int y = y1; y <= y2; ++y)
        for (int x = x1; x <= x2; ++x) {
            const size_t o = static_cast<size_t>(y) * kScreenW + x;
            screen_[o] = work_[o];
        }
    changed_ = true;
}

void Game::fill(int x1, int y1, int x2, int y2, uint8_t c) {
    for (int y = y1; y <= y2; ++y)
        for (int x = x1; x <= x2; ++x) plot(x, y, c);
    changed_ = true;
}

void Game::line(int x0, int y0, int x1, int y1, uint8_t c) {
    const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    changed_ = true;
}

void Game::draw_image(const Image& im, int dx, int dy, const uint8_t* colours) {
    for (int y = 0; y < im.height; ++y)
        for (int x = 0; x < im.width; ++x) {
            const uint8_t v = im.pixels[static_cast<size_t>(y) * im.width + x];
            if (v == im.transparent || v > 15) continue;
            plot(im.x + dx + x, im.y + dy + y, colours ? colours[v] : v);
        }
    changed_ = true;
}

int Game::text_width(int id, int /*height*/) const {
    if (id < 0 || id >= static_cast<int>(pack_.texts().size())) return 0;
    const Font& f = text_font();
    int wsum = 0;
    for (uint8_t g : pack_.texts()[id])
        if (g > 0 && g <= f.glyphs.size()) wsum += f.glyphs[g - 1].advance;
    return wsum;
}

// Barre d'une ligne de menu (maup.exe 0159:015B) : bord gauche (tuile 16x12 n° `tile` de la planche, ligne 0
// ou 24 selon le style), milieux (tuile en x = 128), bord droit (ligne 12 ou 36) ; couleur transparente : kSkinClear.
void Game::menu_bar(int x, int y, int width, int style, int tile) {
    auto blit = [&](int sx, int sy, int wdt, int dx) {
        for (int j = 0; j < 12; ++j)
            for (int i = 0; i < wdt; ++i) {
                const uint8_t v = skin_[static_cast<size_t>(sy + j) * kScreenW + sx + i];
                if (v != kSkinClear) plot(dx + i, y + j, v);
            }
    };
    const int row = style ? 24 : 0;
    int cx = x;
    blit(tile * 16, row, 16, cx);
    cx += 16;
    const int mid = std::max(0, width - 6);
    for (int k = 0; k < mid / 16; ++k, cx += 16) blit(128, row, 16, cx);
    if (mid % 16) { blit(128, row, mid % 16, cx); cx += mid % 16; }
    blit(tile * 16, row + 12, 16, cx);
    changed_ = true;
}

void Game::text(int id, int x, int y, int width, int align, uint8_t color, int height, int hidden) {
    if (id < 0 || id >= static_cast<int>(pack_.texts().size())) return;
    // texte posé en haut d'un rectangle qui vient d'être effacé (barre du bas…) : centré verticalement dans ce
    // rectangle, comme la version Atari
    int box = 0;
    if (y == last_fill_[1] && x >= last_fill_[0] && x <= last_fill_[2]) box = last_fill_[3] - last_fill_[1] + 1;
    // dans un panneau (service 10), une ligne un peu trop longue pour la largeur demandée tient sur une ligne
    // jusqu'aux bords intérieurs du panneau (même centre) : sinon elle recouvrirait la ligne suivante, que la
    // logique place juste dessous (le nombre du pourcentage d'indices)
    if (align > 0 && y >= last_panel_[1] && y <= last_panel_[3] && x >= last_panel_[0] && x + width <= last_panel_[2] + 1) {
        const Font& f = text_font();
        int total = 0;
        auto t = pack_.texts()[id];
        while (!t.empty() && t.back() == 0x4C) t.pop_back();                     // espaces finales
        for (uint8_t g : t)
            if (g > 0 && g <= f.glyphs.size() && g != 0x65) total += f.glyphs[g - 1].advance;
        const int centre = x + width / 2;
        const int half = std::min(centre - last_panel_[0], last_panel_[2] - centre) - 2;
        if (total > width && total <= 2 * half) { x = centre - half; width = 2 * half; }
        if (std::getenv("MAUPITI_DEBUG"))
            std::fprintf(stderr, "panneau : texte %d total %d largeur %d demi %d\n", id, total, width, half);
    }
    const auto& glyphs = pack_.texts()[id];
    glyph_text(glyphs, x, y, width, align, color, height, box, hidden ? hidden_letters(glyphs, hidden) : std::vector<uint8_t>{});
}

void Game::glyph_text(const std::vector<uint8_t>& glyphs, int x, int y, int width, int align, uint8_t color,
                      int height, int box, const std::vector<uint8_t>& marks) {
    const Font& f = text_font();
    constexpr uint8_t kSpace = 0x4C, kTab = 0x4D, kNewline = 0x65;
    auto adv = [&](uint8_t g) {
        if (g == 0 || g > f.glyphs.size()) return 0;
        return f.glyphs[g - 1].advance * (g == kTab ? 5 : 1);       // tabulation : 5 avances
    };
    // mise en page de la version Atari ($13B4E) : somme des avances depuis le début de la ligne ; dès qu'elle
    // atteint la largeur, la ligne s'arrête au dernier espace (largeur retenue : celle d'avant l'espace + 2) et
    // la suivante repart juste après, remesurée depuis zéro ; sans espace, coupure après 19 caractères
    struct Line { size_t from, to; int width; };
    std::vector<Line> lines;
    const std::vector<uint8_t>& g = glyphs;
    size_t start = 0;
    while (start <= g.size()) {
        int sum = 0, before_space = 0;
        size_t space = std::string::npos, k = start;
        bool broken = false;
        for (; k < g.size(); ++k) {
            const uint8_t c = g[k];
            if (c == kNewline) break;
            if (c == kSpace) { space = k; before_space = sum; }
            sum += adv(c);
            if (sum >= width) {
                if (space != std::string::npos) lines.push_back({start, space, before_space + 2}), start = space + 1;
                else lines.push_back({start, std::min(start + 19, g.size()), sum}), start += 20;
                broken = true;
                break;
            }
        }
        if (broken) continue;
        if (k > start || k < g.size()) lines.push_back({start, k, sum});
        if (k >= g.size()) break;
        start = k + 1;                              // après le retour à la ligne
    }
    if (std::getenv("MAUPITI_DEBUG"))
        std::fprintf(stderr, "texte : %zu lignes, x %d y %d largeur %d hauteur %d, glyphes %zu, alignement %d\n", lines.size(), x, y, width, height,
                     glyphs.size(), align);
    int ly = y;
    const int line_h = height > 0 ? height : f.height;  // hauteur de ligne demandée ($13F50)
    if (box > 0) ly += std::max(0, (box - static_cast<int>(lines.size()) * line_h) / 2);
    for (const Line& l : lines) {
        // $13BFC : centré = (largeur - largeur de la ligne) / 2 ; justifié = l'écart restant réparti entre les
        // caractères (lignes coupées seulement)
        int gx = x, extra = 0, gaps = 0;
        const bool last = l.to >= g.size() || g[l.to] == kNewline;
        if (align > 0) gx += std::max(0, width - l.width) / 2;
        else if (align < 0 && !last && l.to - l.from > 2) {
            extra = std::max(0, width - l.width);
            gaps = static_cast<int>(l.to - l.from) - 2;
        }
        int n = 0;
        for (size_t k = l.from; k < l.to; ++k, ++n) {
            const uint8_t c = g[k];
            if (c == 0 || c > f.glyphs.size()) continue;
            const Glyph& gl = f.glyphs[c - 1];
            if (c != kSpace && c != kTab)
                for (int jy = 0; jy < f.height; ++jy)
                    for (int ix = 0; ix < gl.w; ++ix)
                        if (f.bitmap[static_cast<size_t>(jy) * f.atlas_width + gl.x + ix]) plot(gx + ix, ly + jy, marks.empty() || !marks[k] ? color : 0);
            gx += adv(c);
            if (gaps > 0 && n < gaps) gx += extra / gaps + (n < extra % gaps ? 1 : 0);
        }
        ly += line_h;
    }
    changed_ = true;
}

uint32_t Game::service(int n, const std::vector<uint16_t>& w) {
    auto& cpu = host_.cpu();
    if (std::getenv("MAUPITI_TRACE") && n != 3 && n != 4 && n != 5 && n != 15 && n != 31 && n != 32 && n != 33) {
        std::fprintf(stderr, "[%d] t=%llu", n, static_cast<unsigned long long>(clock_ms_));
        for (size_t i = 0; i < w.size() && i < 32; ++i) std::fprintf(stderr, " %04X", w[i]);
        std::fputc(10, stderr);
    }
    auto arg = [&](size_t i) -> int { return i < w.size() ? static_cast<int16_t>(w[i]) : 0; };
    switch (n) {
    case 1: case 6: {                               // emplacement du n-ième élément d'une table de tailles
        const int count = arg(0);
        uint32_t a = ptr(w, 2), sum = 0;
        const uint32_t d = n == 1 ? kDescriptor1 : kDescriptor6;
        if (n == 1) {                               // tailles sur un octet ; descripteur de 4 octets
            for (int k = 0; k < count; ++k) sum += cpu.rb(a++);
            cpu.wb(d, count ? (sum >> 8) & 0xFF : 0);
            cpu.wb(d + 1, count ? sum & 0xFF : 0);
            cpu.wb(d + 2, 0);
            cpu.wb(d + 3, cpu.rb(a));
        } else {                                    // tailles sur un mot ; descripteur de 8 octets
            for (int k = 0; k < count; ++k, a += 2) sum += host_.be16(a);
            cpu.wb(d, 0);
            cpu.wb(d + 1, count ? (sum >> 16) & 0xFF : 0);
            host_.set_be16(d + 2, count ? sum & 0xFFFF : 0);
            host_.set_be16(d + 4, 0);
            cpu.wb(d + 6, cpu.rb(a));
            cpu.wb(d + 7, cpu.rb(a + 1));
        }
        return d;
    }
    case 2: {                                       // liste de textes (menus), comme maup.exe 0493:1108
        // n° des textes : octets à w14:w15 + 1, pas de 2 ; nombre w16 ; x w20 ; y w18 ; couleur w24 ; style w12 ;
        // les w22 premiers éléments sont alignés à droite (finissent en x), les suivants partent de x ;
        // chaque ligne est une barre de tuiles de 12 pixels (planche du service 23), texte 2 pixels plus bas
        const uint32_t list = ptr(w, 14);
        const int count = arg(16), x = arg(20), y = arg(18), right = std::max(0, arg(22));
        const int style = arg(12) ? 1 : 0;
        const uint8_t color = static_cast<uint8_t>(arg(24) & 15);
        if (ptr(w, 6) == 0xFFFFF) {                 // sans table de textes : le nombre w8:w9 (argent du joueur)
            menu_number(static_cast<int>((static_cast<uint32_t>(w[9]) << 16) | w[8]), x, y, style, color);
            return 0;
        }
        std::vector<int> ids;
        for (int k = 0; k < count; ++k) ids.push_back(cpu.rb(list + 1 + 2 * k));
        menu_lines(ids, text_base(ptr(w, 6)) - 1, x, y, right, style, color);
        return 0;
    }
    case 9:                                         // texte (paramètres sur 32 bits : n° à partir de 1)
        if (std::getenv("MAUPITI_FONT")) {
            uint32_t base = 0;
            const Loaded* l = loaded_at(ptr(w, 16), &base);
            std::fprintf(stderr, "police %05X : bloc %05X ressource %d/%d taille %u\n", ptr(w, 16), base, l ? l->id : -1,
                         l ? l->sub : -1, l ? l->size : 0);
        }
        if (ptr(w, 22) == 0xFFFFF) {                // sans table de textes : le nombre w24 (somme, pourcentage d'indices)
            if (std::getenv("MAUPITI_DEBUG")) {
                std::fprintf(stderr, "nombre :");
                for (const uint16_t v : w) std::fprintf(stderr, " %X", v);
                std::fprintf(stderr, "\n");
            }
            std::vector<uint8_t> digits;
            for (const char c : std::to_string(w.size() > 25 ? static_cast<int32_t>(static_cast<uint32_t>(w[25]) << 16 | w[24]) : 0))
                digits.push_back(static_cast<uint8_t>(0x35 + (c - '0')));             // glyphes '0'…'9'
            glyph_text(digits, arg(14), arg(12), arg(10), arg(4), vga_color(arg(6)), arg(8));
            // dessiné à l'écran même (DS:0xB4), et non dans l'écran de travail : la somme qu'on propose, à chaque
            // « Plus » ou « Moins »
            const uint32_t ds = host_.zone() - 0x166;
            if (ptr(w, 18) == x86::Cpu::lin(cpu.rw(ds + 0xB6), cpu.rw(ds + 0xB4))) {
                const int right = arg(4) ? arg(14) + arg(10) : arg(14) + 8 * static_cast<int>(digits.size());
                flip(arg(14), arg(12), right, arg(12) + 8);
            }
            return 0;
        }
        // le n° est relatif au groupe désigné par p11 (entrée de la table des longueurs) : répliques = 1138…
        {   // la version PC écrit les pages en 5 et les carnets en 0, l'Atari en 11 et en 5
            const bool document = ptr(w, 22) == text_table_ + kEndTexts;
            const int width = arg(10) + (document && !arg(4) ? 1 : 0);
            const uint8_t ink = document && arg(6) == 10 ? 11 : document && !arg(4) ? 5 : vga_color(arg(6));
            text(text_base(ptr(w, 22)) + arg(0) - 1, arg(14), arg(12), width, arg(4), ink, arg(8), arg(1));
        }
        // dessiné à l'écran même (DS:0xB4) : nom de l'objet suivant, quand on choisit quoi donner ou montrer
        if (const uint32_t ds = host_.zone() - 0x166; ptr(w, 18) == x86::Cpu::lin(cpu.rw(ds + 0xB6), cpu.rw(ds + 0xB4)))
            flip(arg(14), arg(12), arg(14) + arg(10), arg(12) + 8);
        return 0;
    case 10: {                                      // panneau (maup.exe 0159:0490) : tuiles 16x36 de la planche
        // x w4, y w6, largeur w8 ; w10 = 0 : tuiles gauche (160,0), milieu (144,0), droite (176,0) ;
        // sinon (208,0), (192,0), (224,0) ; couleur transparente comme les menus
        const int x0 = arg(4), y0 = arg(6), width = arg(8), mid_sx = arg(10) ? 192 : 144;
        auto blit = [&](int sx, int wdt, int dx) {
            for (int j = 0; j < 36; ++j)
                for (int i = 0; i < wdt; ++i) {
                    const uint8_t v = skin_[static_cast<size_t>(j) * kScreenW + sx + i];
                    if (v != kSkinClear) plot(dx + i, y0 + j, v);
                }
        };
        int cx = x0;
        blit(mid_sx + 16, 16, cx);
        cx += 16;
        const int mid = std::max(0, width - 0x22);
        for (int k = 0; k < mid / 16; ++k, cx += 16) blit(mid_sx, 16, cx);
        if (mid % 16) { blit(mid_sx, mid % 16, cx); cx += mid % 16; }
        blit(mid_sx + 32, 16, cx);
        flip(x0, y0, cx + 15, y0 + 35);
        last_panel_ = {x0, y0, cx + 15, y0 + 35};
        return 0;
    }
    case 12:                                        // forme du curseur w2, vitesse w0 (Atari $10158 : $12F18, $12F0C)
        cursor_shape_ = arg(2);
        cursor_speed_ = arg(0);
        cursor_step_ = cursor_count_ = 0;
        cursor_tick();
        changed_ = true;
        return 0;
    case 22:                                        // cacher le curseur (compteur [0x656])
        --cursor_hide_;
        changed_ = true;
        return 0;
    case 37:                                        // montrer le curseur (02DB:0AAF : +1, plafonné à 0)
        cursor_hide_ = std::min(cursor_hide_ + 1, 0);
        changed_ = true;
        return 0;
    case 20: {                                      // loupe x2 (maup.exe 0493:13EF)
        // rectangle source (x1 w4, y1 w6, x2 w8, y2 w10) de l'écran de travail, largeur x2 - x1 + 2, recopié dans
        // le tampon w2:w3 puis redessiné point par point en 2x2 à partir de (w12, w14) ; le cadre de la loupe
        // (image d'interface) est posé ensuite par le service 14. maup.exe dessine encore dans le tampon les
        // images de la liste w26:w27 (5 pointeurs) : sans effet à l'écran
        const int x1 = arg(4), y1 = arg(6), cols = arg(8) - x1 + 2, rows = arg(10) - y1 + 1;
        const int dx = arg(12), dy = arg(14);
        if (cols <= 0 || rows <= 0 || cols > kScreenW || rows > kScreenH) return 0;
        std::vector<uint8_t> src(static_cast<size_t>(cols) * rows, 0);
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < cols; ++x) {
                const int X = x1 + x, Y = y1 + y;
                if (X >= 0 && Y >= 0 && X < kScreenW && Y < kScreenH)
                    src[static_cast<size_t>(y) * cols + x] = work_[static_cast<size_t>(Y) * kScreenW + X];
            }
        for (int y = 0; y < rows * 2; ++y)
            for (int x = 0; x < cols * 2; ++x) {
                const int X = dx + x, Y = dy + y;
                if (X >= 0 && Y >= 0 && X < kScreenW && Y < kScreenH)
                    work_[static_cast<size_t>(Y) * kScreenW + X] = src[static_cast<size_t>(y / 2) * cols + x / 2];
            }
        return 0;
    }
    case 13:                                        // rectangle plein, couleur 0
        fill(arg(6), arg(4), arg(2), std::min(arg(0), 199), 0);
        last_fill_ = {arg(6), arg(4), arg(2), std::min(arg(0), 199)};
        if (!ptr(w, 8)) flip(arg(6), arg(4), arg(2), std::min(arg(0), 199));   // sans tampon : à l'écran
        return 0;
    case 14: {                                      // image
        // w6:w7 = l'image (format Lankhor), calculée par la logique à l'aide du service 6 ; w2, w4 = décalage
        const uint32_t block = ptr(w, 0), desc = ptr(w, 6);
        const uint32_t at = desc;
        std::vector<uint8_t> data(cpu.mem.begin() + std::min<uint32_t>(at, x86::Cpu::kMemSize),
                                  cpu.mem.begin() + std::min<uint32_t>(at + 65000, x86::Cpu::kMemSize));
        try {
            // décodeur 0493:0000 : (image, écran, x, y) ; le service lui passe x = w4, y = w2
            const Image im = decode_image(data);
            std::array<uint8_t, 16> colours{};      // table de couleurs du lieu (objets en grand)
            const uint32_t table = ptr(w, 10);
            for (uint32_t k = 0; table && k < 16; ++k) colours[k] = cpu.rb(table + k) & 15;
            draw_image(im, arg(4), arg(2), table ? colours.data() : nullptr);
            // élément du décor (porte ouverte, meuble…) : il fait partie de la scène où passent les sprites
            if (const Loaded* l = loaded_at(desc, nullptr); l && l->id == current_room_res_ && l->sub == 1 && scene_.size() == work_.size()) {
                const Image& d = im;
                const int x1 = std::max(d.x + arg(4), 0), y1 = std::max(d.y + arg(2), 0);
                for (int y = y1; y < std::min(d.y + arg(2) + d.height, kScreenH); ++y)
                    for (int x = x1; x < std::min(d.x + arg(4) + d.width, kScreenW); ++x)
                        scene_[static_cast<size_t>(y) * kScreenW + x] = work_[static_cast<size_t>(y) * kScreenW + x];
            }
            if (std::getenv("MAUPITI_DEBUG")) {
                uint32_t base = 0;
                const Loaded* l = loaded_at(desc, &base);
                std::fprintf(stderr, "svc14 image %05X (ressource %d/%d +%X) en %d,%d %dx%d decal %d,%d pal %d\n", desc,
                             l ? l->id : -1, l ? l->sub : -1, desc - base, im.x, im.y, im.width, im.height, arg(4), arg(2),
                             im.palette ? 1 : 0);
            }
            // image avec sa propre palette, issue de la ressource 0x21 (documents) : maup.exe la recopie dans
            // la palette courante de la logique, que le service 18 applique ensuite
            const Image& shown = im;
            uint32_t doc_base = 0;
            const Loaded* doc = loaded_at(desc, &doc_base);
            if (!data.empty() && data[0] == 0 && doc && doc->id == 0x21 && shown.palette && pal_mem_) {
                for (int k = 0; k < 16; ++k) host_.set_be16(pal_mem_ + 2 * k, (*shown.palette)[k]);
                pal_ = *shown.palette;
            }
        } catch (const std::exception&) {
            ++unknown_services[1014];               // image illisible (diagnostic)
            if (std::getenv("MAUPITI_DEBUG")) {
                uint32_t base = 0;
                const Loaded* l = loaded_at(block, &base);
                std::fprintf(stderr, "svc14 bloc %05X (ressource %d/%d) desc %05X [%02X %02X %02X %02X %02X %02X %02X %02X] x %d y %d w8 %05X w10 %05X : %02X %02X %02X %02X\n",
                             block, l ? l->id : -1, l ? l->sub : -1, desc, cpu.rb(desc), cpu.rb(desc + 1), cpu.rb(desc + 2),
                             cpu.rb(desc + 3), cpu.rb(desc + 4), cpu.rb(desc + 5), cpu.rb(desc + 6), cpu.rb(desc + 7),
                             arg(2), arg(4), ptr(w, 8), ptr(w, 10), cpu.rb(at), cpu.rb(at + 1), cpu.rb(at + 2), cpu.rb(at + 3));
            }
        }
        if (!block) flip(0x108, 0x6D, 0x13E, 0xB2);   // sans bloc : maup.exe recopie la zone de l'horloge
        return 0;
    }
    case 26: {                                      // écran d'interrogatoire (ressource 0x22) : fond, visage
        const uint32_t b = ptr(w, 2), a = ptr(w, 4);
        const int who = arg(8);
        // (archive 15 : entrée 0 = fond, 3 entrées par personnage), mêmes positions, décalage (0x1C, -1)
        auto atari = [&](int entry) { return atari_entry(15, entry); };
        music_context_ = 0x20;
        for (auto& m : markers_) m.shown = false;
        anims_.clear();                             // plus rien ne bouge derrière le portrait
        walkers_.clear();
        host_.load_resource(0x22, 0, b);
        if (auto bg = atari(0); !bg.empty()) draw_image(bg[0], 0, 0);     // le décor recoloré (service 34) se voit à travers
        host_.load_resource(0x22, 3 * who + 1, b);
        if (auto face = atari(3 * who + 1); !face.empty()) draw_image(face[0], 0x1C, -1);
        host_.load_resource(0x22, 3 * who + 3, a);
        interlocutor_ = who;
        lips_.stop();
        if (who >= 0 && who < LogicTables::kPersons) prepare_face(arg(6) != 0);
        if (arg(6)) draw_bruise(false);
        return 0;
    }
    case 27: {                                      // carte de l'île (filature) : ressource 0x23 (maup.exe 0159:0FF3)
        // bloc 0 = carte (avec sa palette, mise dans les trois palettes A, B, C), bloc w4+1 = portrait de la
        // personne suivie, dessiné au décalage (-82, -26) ; équivalent Atari : archive 14 (mêmes rangs)
        const uint32_t dst = ptr(w, 2);
        const int who = arg(4);
        for (auto& m : markers_) m = Marker{};
        anims_.clear();
        walkers_.clear();
        music_context_ = 0x1F;
        host_.load_resource(0x23, 0, dst);
        if (auto a = atari_entry(14, 0); !a.empty()) {
            a[0].transparent = 16;
            draw_image(a[0], 0, 0);
            if (a[0].palette) {
                pal_set_ = {*a[0].palette, *a[0].palette, *a[0].palette};
                pal_set_ok_ = true;
            }
        }
        host_.load_resource(0x23, who + 1, dst);
        if (auto a = atari_entry(14, who + 1); !a.empty()) draw_image(a[0], -82, -26);
        return (0xC4u << 16) | 0x0B;
    }
    case 17: {                                      // marqueurs de la carte (maup.exe 02DB:0B16)
        // w10 : marqueur (0 = forme 7, 1 = forme 8) ; w8 non nul : l'effacer ; sinon cible (x w2, y w0), départ
        // (x w6, y w4) ou, si w4 = -1, l'ancienne cible : le déplacement part quand les deux marqueurs en ont un
        Marker& m = markers_[arg(10) ? 1 : 0];
        if (arg(8)) { m.shown = false; changed_ = true; return 0; }
        if (arg(4) == -1) { m.x = m.tx; m.y = m.ty; m.pending = true; }
        else { m.x = arg(6); m.y = arg(4); m.pending = false; }
        m.tx = arg(2);
        m.ty = arg(0);
        m.shown = true;
        changed_ = true;
        if (markers_[0].pending && markers_[1].pending) {
            markers_moving_ = true;
            cpu.stop = true;
        }
        return 0;
    }
    case 47:                                        // musique du contexte (maup.exe 0742:015C ; Atari $BA48)
        context_music();
        return 0;
    case 48:                                        // jingle (pistes PC 17/18 ; Atari $B88C : banques 29 / 32)
        if (music_ && !cabin_jingle_) {
            static constexpr int kJingle[2] = {0x20, 0x1D};
            jingle_cycle_ = jingle_cycle_ >= 1 ? 0 : jingle_cycle_ + 1;
            bank_sound(kJingle[jingle_cycle_]);
            jingle_on_ = true;
        }
        return 0;
    case 46:                                        // heure, à l'entrée dans un lieu (Atari $BB12)
        hour_sound(arg(0));
        return 0;
    case 16: {                                      // étourdissement (Atari $FAA4) : w2 = 0 s'évanouir, 1 revenir à soi
        Palette p{};
        for (int k = 0; k < 16; ++k) p[k] = host_.be16(ptr(w, 0) + 2 * k);
        start_swoon(arg(2) != 0, p);
        host_.cpu().stop = true;
        return 0;
    }
    case 44:                                        // air n du piano (Atari $B94C) : banques 14 à 28
        if (music_) { bank_sound(14 + arg(0)); jingle_on_ = true; }
        return 0;
    case 43: return 0;                              // Atari $101CE : relit une partie enregistrée sur disquette (mise au point)
    case 45:                                        // arrêt de la musique
        sound([](AtariMusic& m) { m.stop(); });
        return 0;
    case 50:                                        // élément mobile du décor (Atari $10EF0)
        toggle_mover(arg(0));
        return 0;
    case 51:                                        // attentes de la logique PC (contrôles) ; la nôtre : pause et wait_tune
    case 49: return 0;
    case 41: {                                      // changement d'heure : palette A, B ou C de l'écran (fondu)
        move_with_time(arg(2), arg(4));
        if (pal_set_ok_) { pal_ = lit_palette(pal_set_, current_room_res_, {arg(2), arg(4)}); lit_ = pal_; changed_ = true; }
        // l'Atari ($D19C) les écrit aussi dans la palette courante de la logique
        if (pal_set_ok_ && pal_mem_)
            for (int k = 0; k < 16; ++k) host_.set_be16(pal_mem_ + 2 * static_cast<uint32_t>(k), pal_[static_cast<size_t>(k)]);
        return 0;
    }
    case 18: {                                      // transition d'écran (mode w16) ; palette à w12:w13
        {   // palette courante de la logique (mots ST big-endian) ; toute à zéro = pas encore remplie
            const uint32_t p = ptr(w, 12);
            Palette np{};
            bool any = false;
            for (int k = 0; k < 16; ++k) { np[k] = host_.be16(p + 2 * k); any |= np[k] != 0; }
            if (any && np != pal_) { pal_ = np; changed_ = true; }
        }
        screen_transition(arg(16), arg(14), {arg(6), arg(4), arg(2), arg(0)});
        if (std::getenv("MAUPITI_DEBUG")) {
            const uint32_t p = ptr(w, 12);
            std::fprintf(stderr, "svc18 mode %d palette %05X :", arg(16), p);
            for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %03X", host_.be16(p + 2 * k));
            std::fputc(10, stderr);
        }
        return 0;
    }
    case 42: {                                      // palette selon l'heure (maup.exe 02DB:1A13)
        // w4 = lieu + 1, w6 = demi-heure, w8 = pas de 5 minutes ; palette choisie comme l'Atari (lighting.cpp)
        if (!pal_set_ok_ && current_room_ >= 0) {
            const Room& r = pack_.rooms()[current_room_];
            pal_set_ = {r.pal_a, r.pal_b, r.image.palette ? *r.image.palette : r.pal_a};
            pal_set_ok_ = true;
        }
        if (pal_set_ok_) {
            pal_ = lit_palette(pal_set_, arg(4) - 1, {arg(6), arg(8)});
            changed_ = true;
        }
        const uint32_t dst = ptr(w, 2);                 // copie dans la palette courante de la logique
        pal_mem_ = dst;
        for (int k = 0; k < 16; ++k) host_.set_be16(dst + 2 * k, pal_[k]);
        return 0;
    }
    case 35: return save_game();                    // (taille w0, adresse w2:w3 : l'état de la partie)
    case 11: return load_game();
    case 23:                                        // souris et horloge : enregistrement d'entrée de la logique
        // planche des tuiles de menus : maup.exe copie les 64 premières lignes de l'écran de travail
        std::copy(work_.begin(), work_.begin() + skin_.size(), skin_.begin());
        if (const char* f = std::getenv("MAUPITI_SKIN")) {   // contrôle : planche + palette (indices bruts)
            std::ofstream o(f, std::ios::binary);
            o.write(reinterpret_cast<const char*>(skin_.data()), skin_.size());
            for (uint16_t c : pal_) { o.put(char(c >> 8)); o.put(char(c & 0xFF)); }
        }
        host_.input = ptr(w, 0);
        host_.set_be16(host_.input + 2, 0);
        host_.set_be16(host_.input + 4, 0xFFFC);
        cpu.wb(host_.input + 0x1A, 0);
        cpu.wb(host_.input + 0x1B, 0);
        cpu.wb(host_.input + 0x1C, 0);
        return 0;
    case 24: {                                      // décor : blocs 0 (palettes + image) et 1 (sprites)
        const int id = arg(0);
        host_.load_resource(id, 0, ptr(w, 4));
        if (ptr(w, 2)) host_.load_resource(id, 1, ptr(w, 2));
        const int room = pack_.room_for_resource(id);
        anims_.clear();
        walkers_.clear();
        if (room >= 0 && room < static_cast<int>(pack_.rooms().size())) {   // décor Atari
            const Room& r = pack_.rooms()[room];
            pal_set_ = {r.pal_a, r.pal_b, r.image.palette ? *r.image.palette : r.pal_a};
            pal_set_ok_ = true;
            pal_ = lit_palette(pal_set_, id, {host_.cpu().rw(host_.zone() + 2), host_.cpu().rw(host_.zone() + 4)});
            talk_.active = false;
            for (auto& m : markers_) m.shown = false;
            draw_image(r.image, 0, 0);
            start_decor(room, id);
            if (std::getenv("MAUPITI_DEBUG")) {
                std::fprintf(stderr, "svc24 ressource %d -> lieu %d (%dx%d en %d,%d)\n", id, room + 1, r.image.width,
                             r.image.height, r.image.x, r.image.y);
            }
            music_context_ = id;
            if (jingle_on_ || search_sound_) stop_effects();
            search_sound_ = false;
        }
        return 0;
    }
    case 36: {                                      // sauvegarde / restauration d'un rectangle (4 bits par pixel)
        const int y2 = std::min(arg(0), 199), y1 = arg(4);
        const int x1 = arg(6) & 0x1F0, x2 = (arg(2) & 0x1F0) + 15;
        const bool restore = arg(12) != 0;
        uint32_t m = restore ? ptr(w, 10) : ptr(w, 8);
        const uint32_t start = m;
        for (int y = y1; y <= y2; ++y)
            for (int x = x1; x <= x2; x += 2) {
                const size_t o = static_cast<size_t>(y) * kScreenW + x;
                if (o + 1 >= work_.size()) { ++m; continue; }
                if (restore) {
                    const uint8_t b = cpu.rb(m++);
                    work_[o] = b >> 4;
                    if (x + 1 <= x2) work_[o + 1] = b & 15;
                } else {
                    cpu.wb(m++, static_cast<uint8_t>((work_[o] << 4) | (x + 1 <= x2 ? (work_[o + 1] & 15) : 0)));
                }
            }
        if (restore) changed_ = true;
        if (!ptr(w, 8)) flip(x1, y1, x2, y2);       // sans tampon de sauvegarde : recopie à l'écran
        return m - start;
    }
    case 30:                                        // voix : réplique u (à partir de 1) du script phonétique
        if (!w.empty() && w[0] >= 1) {
            after_effects([this, w] {               // le texte se montre d'abord
                if (frozen_ && music_) music_->freeze(true);    // l'original coupe les interruptions ($C026)
                if (on_voice) on_voice(w[0] - 1, w);
                start_lips(w[0], w.size() > 2 ? static_cast<int16_t>(w[2]) : 0);
            });
            if (original_logic) find_talk();
            // la voix d'origine est bloquante : la logique attend la fin de la réplique (texte affiché)
            speaking_ = true;
            frozen_ = original_voice && !quick_speech;
            speak_start_ = clock_ms_;
            {   // durée minimale d'affichage : 60 ms par caractère, au moins 1,5 s (voix absente ou courte)
                const int tid = 1137 + w[0];
                const size_t len = tid < static_cast<int>(pack_.texts().size()) ? pack_.texts()[tid].size() : 20;
                speak_min_ = quick_speech ? 0 : std::max<uint64_t>(1500, 60 * len);
                if (frozen_) {                      // l'original reprend dès la fin de la réplique
                    if (!script_) script_.emplace(atari_dir_);
                    speak_min_ = static_cast<uint64_t>(script_->read(w[0], w.size() > 2 ? static_cast<int16_t>(w[2]) : 0, 0).length);
                }
            }
            host_.cpu().stop = true;
        }
        return 0;
    case 39:                                        // trait
        line(arg(4), arg(2), arg(8), arg(6), vga_color(arg(0)));
        if (!ptr(w, 10)) flip(arg(4), arg(2), arg(8), arg(6));
        return 0;
    case 34: {                                      // recoloriage d'un rectangle par table (maup.exe 0493:0E10)
        // x1 w4, y1 w6, x2 w8, y2 w10 ; table de 16 octets à w12:w13. maup.exe encadre la table d'une inversion
        // des 4 bits (son ordre des couleurs VGA) ; nos indices sont ceux de l'Atari : table appliquée telle quelle.
        // Sert avant l'interrogatoire : le décor passe en gris, et se voit à travers le fond (archive 15)
        const uint32_t table = ptr(w, 12);
        for (int y = std::max(arg(6), 0); y <= std::min(arg(10), kScreenH - 1); ++y)
            for (int x = std::max(arg(4), 0); x <= std::min(arg(8), kScreenW - 1); ++x) {
                uint8_t& v = work_[static_cast<size_t>(y) * kScreenW + x];
                v = cpu.rb(table + (v & 15)) & 15;
            }
        if (std::getenv("MAUPITI_DEBUG")) {
            std::fprintf(stderr, "svc34 table :");
            for (int k = 0; k < 16; ++k) std::fprintf(stderr, " %d", cpu.rb(table + k));
            std::fputc(10, stderr);
        }
        return 0;
    }
    case 8:                                         // point 2x2 (couleur w0, y w2, x w4) ; sans tampon : à l'écran
        fill(arg(4), arg(2), arg(4) + 1, arg(2) + 1, vga_color(arg(0)));
        if (!ptr(w, 6)) flip(arg(4), arg(2), arg(4) + 1, arg(2) + 1);
        return 0;
    case 29:                                        // recopie d'un rectangle à l'écran (y2, x2, y1, x1)
        flip(arg(6), arg(4), arg(2), std::min(arg(0), 199));
        return 0;
    case 19:                                        // le personnage interrogé prend un coup (Atari $122E6)
        draw_bruise(true);
        return 0;
    default:
        ++unknown_services[n];
        if (std::getenv("MAUPITI_DEBUG")) {
            std::fprintf(stderr, "service %d :", n);
            for (uint16_t x : w) std::fprintf(stderr, " %04X", x);
            std::fputc(10, stderr);
        }
        return 0;
    }
}

}  // namespace maupiti
