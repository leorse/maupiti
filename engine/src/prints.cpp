#include "prints.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace maupiti {

void Print::bytes(const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t k = 0; k < size; ++k) h_ = (h_ ^ p[k]) * 0x100000001B3u;
}

void Print::step(const std::string& label) const {
    static const bool trace = std::getenv("MAUPITI_DEBUG") != nullptr;
    if (trace) std::printf("    %016llx %s\n", static_cast<unsigned long long>(h_), label.c_str());
}

// une ligne par empreinte : contrôle, clef (sans espace), valeur
PrintBook::PrintBook(std::string check) : check_(std::move(check)) {
    std::ifstream in(file);
    if (!in && !record) std::printf("empreintes absentes (%s)\n", file.string().c_str());
    std::string line, name, key, value;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        if (words >> name >> key >> value && name == check_) known_[key] = std::strtoull(value.c_str(), nullptr, 16);
    }
}

int PrintBook::check(const std::string& key, const Print& print) {
    ++count_;
    if (record) {
        std::printf("%s %s %016llx\n", check_.c_str(), key.c_str(), static_cast<unsigned long long>(print.value()));
        return 0;
    }
    const auto it = known_.find(key);
    if (it != known_.end() && it->second == print.value()) return 0;
    std::printf("%s %s : %s\n", check_.c_str(), key.c_str(), it == known_.end() ? "empreinte inconnue" : "résultat différent");
    return 1;
}

}  // namespace maupiti
