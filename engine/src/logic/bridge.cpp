#include "bridge.hpp"

namespace maupiti::logic {

namespace {
constexpr uint8_t kEnter = 0xFD, kBack = 0xFC, kStub = 0xFB;      // interruptions placées dans le code d'origine
}

Bridge::Bridge(Host& host) : host_(host) {
    host_.on_trap = [this](uint8_t n) { trap(n); };
}

void Bridge::replace(uint16_t address, std::function<Task<>()> routine) {
    replace(address, 0, [routine = std::move(routine)](std::vector<int>) { return routine(); });
}

void Bridge::replace(uint16_t address, int words, std::function<Task<>(std::vector<int>)> routine) {
    auto& cpu = host_.cpu();
    cpu.wb(address, 0xCD);                          // INT kEnter, puis INT kBack dans le corps devenu inutile
    cpu.wb(address + 1u, kEnter);
    cpu.wb(address + 2u, 0xCD);
    cpu.wb(address + 3u, kBack);
    back_ = static_cast<uint16_t>(address + 2);
    routines_[address] = {words, std::move(routine)};
}

void Bridge::fill_stub(uint32_t address, std::function<void(int)> action) {
    host_.cpu().wb(address, 0xCD);
    host_.cpu().wb(address + 1, kStub);
    stubs_[address] = std::move(action);
}

void Bridge::run(Task<> task) {
    alone_ = true;
    frames_.clear();
    frames_.push_back({std::move(task), 0, {}});
}

bool Bridge::step() {
    if (frames_.empty()) return false;
    Frame& f = frames_.back();
    (f.waiting ? f.waiting : f.task.handle()).resume();
    if (!f.task.done()) return true;
    const Task<> task = std::move(f.task);
    frames_.clear();
    task.check();
    return false;
}

Bridge::Wait Bridge::next_slice() {
    if (alone_) return {*this};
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
        std::vector<int> args(it->second.words);
        for (int i = 0; i < it->second.words; ++i)  // au-dessus de l'adresse de retour, dernier empilé d'abord
            args[args.size() - 1 - i] = static_cast<int16_t>(cpu.rw(x86::Cpu::lin(cpu.s[x86::SS], static_cast<uint16_t>(cpu.r[x86::SP] + 2 + 2 * i))));
        frames_.push_back({it->second.run(std::move(args)), it->second.words, {}});
        resume(frames_.back().task.handle());
    } else if (n == kBack && !frames_.empty()) {
        result_ = static_cast<uint32_t>(cpu.r[x86::DX]) << 16 | cpu.r[x86::AX];
        resume(frames_.back().waiting);
    } else if (n == kStub) {
        const auto it = stubs_.find(x86::Cpu::lin(cpu.s[x86::CS], static_cast<uint16_t>(cpu.ip - 2)));
        cpu.ip = cpu.pop();
        cpu.s[x86::CS] = cpu.pop();
        const int value = static_cast<int16_t>(cpu.pop());
        cpu.pop();
        if (it != stubs_.end()) it->second(value);
    }
}

void Bridge::resume(std::coroutine_handle<> h) {
    h.resume();
    if (!frames_.back().task.done()) return;
    const Task<> task = std::move(frames_.back().task);
    const int words = frames_.back().words;
    frames_.pop_back();
    host_.cpu().ip = host_.cpu().pop();             // retour à la fonction d'origine appelante
    host_.cpu().r[x86::SP] = static_cast<uint16_t>(host_.cpu().r[x86::SP] + 2 * words);
    task.check();
}

}  // namespace maupiti::logic
