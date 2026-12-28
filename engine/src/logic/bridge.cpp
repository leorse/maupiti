#include "bridge.hpp"

namespace maupiti::logic {

namespace {
constexpr uint8_t kEnter = 0xFD, kBack = 0xFC;      // interruptions placées dans le code d'origine
}

Bridge::Bridge(Host& host) : host_(host) {
    host_.on_trap = [this](uint8_t n) { trap(n); };
}

void Bridge::replace(uint16_t address, std::function<Task<>()> routine) {
    auto& cpu = host_.cpu();
    cpu.wb(address, 0xCD);                          // INT kEnter, puis INT kBack dans le corps devenu inutile
    cpu.wb(address + 1u, kEnter);
    cpu.wb(address + 2u, 0xCD);
    cpu.wb(address + 3u, kBack);
    back_ = static_cast<uint16_t>(address + 2);
    routines_[address] = std::move(routine);
}

Bridge::Wait Bridge::call(uint16_t address, std::initializer_list<int> args) {
    auto& cpu = host_.cpu();
    for (int a : args) cpu.push(static_cast<uint16_t>(a));
    cpu.push(back_);
    cpu.s[x86::CS] = 0;
    cpu.ip = address;
    return {*this};
}

Bridge::Wait Bridge::next_slice() {
    auto& cpu = host_.cpu();
    cpu.s[x86::CS] = 0;
    cpu.ip = back_;
    cpu.stop = true;
    return {*this};
}

void Bridge::trap(uint8_t n) {
    auto& cpu = host_.cpu();
    if (n == kEnter) {
        const auto it = routines_.find(static_cast<uint16_t>(cpu.ip - 2));
        if (it == routines_.end()) return;
        frames_.push_back({it->second(), {}});
        resume(frames_.back().task.handle());
    } else if (n == kBack && !frames_.empty()) {
        result_ = static_cast<uint32_t>(cpu.r[x86::DX]) << 16 | cpu.r[x86::AX];
        resume(frames_.back().waiting);
    }
}

void Bridge::resume(std::coroutine_handle<> h) {
    h.resume();
    if (!frames_.back().task.done()) return;
    const Task<> task = std::move(frames_.back().task);
    frames_.pop_back();
    host_.cpu().ip = host_.cpu().pop();             // retour à la fonction d'origine appelante
    task.check();
}

}  // namespace maupiti::logic
