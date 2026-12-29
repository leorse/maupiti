// Mémoire de travail de la partie : variables, tables et images chargées, à des adresses fixes de 20 bits (héritées de la
// logique d'origine). rw et ww : mots petit-boutistes ; les données Atari sont lues par Host::be16.
#pragma once

#include <cstdint>
#include <vector>

namespace maupiti::logic {

class Memory {
public:
    static constexpr uint32_t kSize = 0x110000;

    Memory() : mem(kSize, 0) {}
    uint8_t rb(uint32_t a) const { return a < kSize ? mem[a] : 0xFF; }
    uint16_t rw(uint32_t a) const { return static_cast<uint16_t>(rb(a) | rb(a + 1) << 8); }
    void wb(uint32_t a, uint8_t v) { if (a < kSize) mem[a] = v; }
    void ww(uint32_t a, uint16_t v) { wb(a, v & 0xFF); wb(a + 1, v >> 8); }
    static uint32_t lin(uint16_t seg, uint16_t off) { return (static_cast<uint32_t>(seg) << 4) + off; }

    std::vector<uint8_t> mem;
};

}  // namespace maupiti::logic
