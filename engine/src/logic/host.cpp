#include "host.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <utility>

namespace maupiti::logic {

namespace {
std::vector<uint8_t> read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
}  // namespace

Host::Host(const std::filesystem::path& dir) : dir_(dir), archives_(read_all(dir / "map.bin")) {
    if (archives_.empty()) error_ = "données Atari absentes (" + (dir / "map.bin").string() + ")";
}

uint32_t Host::load_resource(int id, int sub, uint32_t dest) {
    std::vector<uint8_t> d;
    if (id >= 0 && id < static_cast<int>(archives_.size())) {
        char name[32];
        std::snprintf(name, sizeof name, "arc%02d/entry%03d.bin", archives_[static_cast<size_t>(id)], sub);
        d = read_all(dir_ / name);
    }
    for (size_t i = 0; i < d.size(); ++i) memory_.wb(dest + static_cast<uint32_t>(i), d[i]);
    if (on_load) on_load(id, sub, dest, static_cast<uint32_t>(d.size()));
    return static_cast<uint32_t>(d.size());
}

Host::Input Host::read_input() {
    if (be16(input) == 0 && !pending_clicks_.empty()) {      // clic suivant de la file
        const auto c = pending_clicks_.front();
        pending_clicks_.erase(pending_clicks_.begin());
        set_be16(input + 2, static_cast<uint16_t>(c[0]));
        set_be16(input + 4, static_cast<uint16_t>(c[1]));
        set_be16(input, static_cast<uint16_t>(c[2]));
    }
    const Input in{static_cast<int16_t>(be16(input + 2)), static_cast<int16_t>(be16(input + 4)), be16(input)};
    set_be16(input, 0);
    return in;
}

int Host::random(int lo, int hi) {
    if (lo > hi) std::swap(lo, hi);
    rng_ = rng_ * 1103515245u + 12345u;
    return lo + static_cast<int>((rng_ >> 16) % static_cast<uint32_t>(hi - lo + 1));
}

}  // namespace maupiti::logic
