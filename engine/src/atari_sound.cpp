#include "atari_sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace maupiti {

AtariSound::AtariSound(const std::filesystem::path& dir) : dir_(dir) {
    std::ifstream f(dir / "map.bin", std::ios::binary);
    map_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (map_.empty()) { error_ = "table du chargeur absente (" + (dir / "map.bin").string() + ")"; return; }
    for (int arc : {0, 2, 3, 12, 18, 19, 60, 61, 62}) {
        char name[64];
        std::snprintf(name, sizeof name, "arc%02d/entry000.bin", arc);
        std::error_code ec;
        if (const auto n = std::filesystem::file_size(dir_ / name, ec); ec || !n) {
            error_ = "archive Atari " + std::to_string(arc) + " absente de " + dir.string();
            return;
        }
    }
    ok_ = true;
}

// --- demandes (fil principal)

// Une demande qui commence par une remise à zéro remplace celles qui attendaient
void AtariSound::push(Command c, bool game, int ambience_tracks) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (c.front().kind == Call::kBoot || c.front().kind == Call::kSilence) {
        queue_.clear();
        ambience_tracks_ = ambience_tracks;
    }
    in_game_ = game;
    queue_.insert(queue_.end(), c.begin(), c.end());
}

void AtariSound::title() { push({{Call::kBoot, 0}}, false); }

void AtariSound::music(int bank, int seq) {
    push({{Call::kBoot, 1}, {Call::kDriver, 0x15C, static_cast<unsigned>(bank)},
          {Call::kDriver, 0x164, static_cast<unsigned>(seq)}}, true);
}

void AtariSound::effect(int bank, unsigned call, int duration) {
    Command c = {{Call::kBoot, 1}, {Call::kDriver, call, static_cast<unsigned>(bank)}};
    if (duration >= 0) c.push_back({Call::kDriver, 0x13C, static_cast<unsigned>(duration)});
    push(std::move(c), true);
}

int AtariSound::ambience_track_count(int room_archive) const {
    if (room_archive < 0) return 0;
    char name[64];
    std::snprintf(name, sizeof name, "arc%02d/entry002.bin", room_archive);
    std::ifstream f(dir_ / name, std::ios::binary);
    const std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    // en-tête : ordre des segments (n octets), volumes particuliers (n couples), volume, nombre de segments
    auto at = [&](size_t p) { return p < d.size() ? static_cast<size_t>(static_cast<unsigned char>(d[p])) : size_t{0}; };
    size_t p = at(0) + 1;
    p += 2 * at(p) + 2;
    return static_cast<int>(at(p));
}

void AtariSound::room(int bank, int room_archive) {
    Command c = {{Call::kBoot, 1}, {Call::kDriver, 0x15C, static_cast<unsigned>(bank)}, {Call::kDriver, 0x13C, 0x41}};
    if (ambience_track_count(room_archive)) {
        c.push_back({Call::kLoad, static_cast<unsigned>(room_archive)});
        c.push_back({Call::kDriver, 0x158, SoundDriver::kAmbience});
    }
    c.push_back({Call::kDriver, 0x154});
    push(std::move(c), true);
    // $158 ne démarre aucune piste : chacune est jouée par l'animation du lieu qui la déclenche ($138, sans
    // effet si la piste joue encore), voir Game::anim_step
}

void AtariSound::ambience(int room_archive) {
    Command c = {{Call::kBoot, 1}, {Call::kLoad, static_cast<unsigned>(room_archive)}, {Call::kDriver, 0x13C, 0x41},
                 {Call::kDriver, 0x158, SoundDriver::kAmbience}, {Call::kDriver, 0x154}};
    push(std::move(c), true, std::min(ambience_track_count(room_archive), 6));
}

void AtariSound::sample(int n, int rate) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        raw_rate_ = rate;
    }
    push({{Call::kBoot, 1}, {Call::kSample, static_cast<unsigned>(n)}}, true);
}

void AtariSound::call(unsigned vector, unsigned d0, int level) {
    Command c;
    if (!in_game_) c.push_back({Call::kBoot, 1});
    if (level) c.push_back({Call::kLevel, static_cast<unsigned>(level)});
    c.push_back({Call::kDriver, vector, d0});
    push(std::move(c), true);
}

void AtariSound::stop() { push({{Call::kSilence}}, false); }

bool AtariSound::channel_busy(int ch) const { return booted_ && !driver_.tracks[ch].done; }

// --- fil audio

bool AtariSound::run(const Call& c) {
    if (!booted_ && c.kind != Call::kBoot) return true;
    switch (c.kind) {
    case Call::kSilence:
        booted_ = raw_on_ = false;
        break;
    case Call::kBoot:
        driver_.boot(dir_, map_, c.value != 0);
        booted_ = true;
        raw_on_ = false;
        next_tick_ = 1 / SoundDriver::kTickHz;
        out_time_ = 0;
        dc_ = driver_.output_level() / 255.0 - 0.5;      // pas de saut au démarrage
        break;
    case Call::kLoad: driver_.load(static_cast<int>(c.value), 2, SoundDriver::kAmbience); break;
    case Call::kLevel: driver_.bank_level = static_cast<int16_t>(c.value & 0xFF); break;
    case Call::kSample: {                                // table des sons : 16 octets (début ; fins des 3 segments)
        driver_.decode_sample(static_cast<int>(c.value));
        const uint32_t e = SoundDriver::kSampleTable + 16 * c.value;
        raw_.clear();
        for (uint32_t k = driver_.be32(e); k < std::min(driver_.be32(e + 12), SoundDriver::kRamSize); ++k)
            if (driver_.ram[k]) raw_.push_back(driver_.ram[k]);   // 0 = fin de segment
        raw_pos_ = 0;
        raw_on_ = !raw_.empty();
        break;
    }
    case Call::kDriver: return driver_.call(c.value, c.d0);
    }
    return true;
}

void AtariSound::run_commands() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!queue_.empty()) {
        const Call c = queue_.front();
        queue_.pop_front();
        lock.unlock();
        const bool finished = run(c);
        lock.lock();
        if (finished) continue;
        // à reprendre plus tard, sauf si une remise à zéro est arrivée entre-temps
        if (queue_.empty() || (queue_.front().kind != Call::kBoot && queue_.front().kind != Call::kSilence)) queue_.push_front(c);
        return;
    }
    // en jeu, l'animation redéclenche son bruitage à chaque cycle : ici, dès que la piste est finie
    if (booted_)
        for (int k = 0; k < ambience_tracks_; ++k)
            if (driver_.tracks[3 + k].done) driver_.call(0x138, static_cast<uint32_t>(k));
}

void AtariSound::render(int16_t* out, int n, int rate) {
    if (ok_) run_commands();
    if (!ok_ || !booted_) { std::fill(out, out + n, int16_t{0}); return; }
    const double dt = 1.0 / rate;
    if (raw_on_) {                                       // son numérisé : lecture directe des octets
        for (int k = 0; k < n; ++k) {
            const auto i = static_cast<size_t>(raw_pos_);
            out[k] = i < raw_.size() ? static_cast<int16_t>((raw_[i] - 128) * 200) : 0;
            raw_pos_ += static_cast<double>(raw_rate_) / rate;
        }
        if (raw_pos_ >= static_cast<double>(raw_.size())) raw_on_ = false;
        driver_.now += n * dt;                           // le compteur de temps avance
        return;
    }
    for (int k = 0; k < n; ++k) {
        // niveau moyen de la sortie pendant l'échantillon, centré
        const double end = out_time_ + dt;
        double last = out_time_, sum = 0;
        for (;;) {
            const double event = driver_.next_player_event();
            const bool tick = event < 0 || next_tick_ <= event;
            const double at = tick ? next_tick_ : event;
            if (at >= end) break;
            const int level = driver_.output_level();
            if (tick) {
                driver_.now = at;
                next_tick_ += 1 / SoundDriver::kTickHz;
                driver_.tick();
                run_commands();                          // demandes qui attendaient la fin d'un bruitage
                if (!booted_) { std::fill(out + k, out + n, int16_t{0}); return; }
                if (driver_.now < at || raw_on_) { render(out + k, n - k, rate); return; }   // remise à zéro
            } else if (!driver_.run_player_event()) {
                continue;
            }
            sum += level * (std::max(at, last) - last);
            last = std::max(at, last);
        }
        sum += driver_.output_level() * (end - last);
        out_time_ = end;
        const double x = sum / dt / 255.0 - 0.5;
        dc_ += (x - dc_) * 0.0002;                       // composante continue (passe-haut ~ 4 Hz)
        out[k] = static_cast<int16_t>(std::clamp((x - dc_) * 52000.0, -32768.0, 32767.0));
    }
    driver_.now = out_time_;
}

}  // namespace maupiti
