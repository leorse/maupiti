// Pont entre la logique d'origine et sa réécriture : une fonction de MAUPITI1.EXE est remplacée par une coroutine
// C++, qui rend la main jusqu'à la tranche d'exécution suivante (next_slice). Le jeu, lui, n'a qu'une tâche (run) et
// avance sans la logique d'origine (step) ; les remplacements ne servent plus qu'aux contrôles.
#pragma once

#include <coroutine>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "host.hpp"

namespace maupiti::logic {

namespace detail {
struct PromiseBase {
    std::coroutine_handle<> parent;                 // coroutine qui attend celle-ci
    std::exception_ptr failure;
    std::suspend_always initial_suspend() noexcept { return {}; }
    void unhandled_exception() { failure = std::current_exception(); }
    struct Final {
        bool await_ready() noexcept { return false; }
        template <class P>
        std::coroutine_handle<> await_suspend(std::coroutine_handle<P> h) noexcept {
            return h.promise().parent ? h.promise().parent : std::noop_coroutine();
        }
        void await_resume() noexcept {}
    };
    Final final_suspend() noexcept { return {}; }
};
template <class T>
struct Result : PromiseBase {
    std::optional<T> value;
    void return_value(T v) { value = std::move(v); }
    T take() { return std::move(*value); }
};
template <>
struct Result<void> : PromiseBase {
    void return_void() {}
    void take() {}
};
}  // namespace detail

template <class T = void>
class [[nodiscard]] Task {
public:
    struct promise_type : detail::Result<T> {
        Task get_return_object() { return Task(std::coroutine_handle<promise_type>::from_promise(*this)); }
    };
    explicit Task(std::coroutine_handle<promise_type> h) : h_(h) {}
    Task(Task&& o) noexcept : h_(std::exchange(o.h_, {})) {}
    Task& operator=(Task&& o) noexcept { std::swap(h_, o.h_); return *this; }
    ~Task() { if (h_) h_.destroy(); }

    bool await_ready() const { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> parent) { h_.promise().parent = parent; return h_; }
    T await_resume() { check(); return h_.promise().take(); }

    std::coroutine_handle<> handle() const { return h_; }
    bool done() const { return h_.done(); }
    void check() const { if (h_.promise().failure) std::rethrow_exception(h_.promise().failure); }

private:
    std::coroutine_handle<promise_type> h_;
};

class Bridge {
public:
    explicit Bridge(Host& host);
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    // Tâche du jeu, seule en scène ; step : une tranche, faux quand elle est finie
    void run(Task<> task);
    bool step();

    // Remplace la fonction (appel proche, segment 0) à cette adresse
    void replace(uint16_t address, std::function<Task<>()> routine);
    // … et si elle reçoit des paramètres (mots, dans l'ordre où ils sont empilés ; elle les retire de la pile)
    void replace(uint16_t address, int words, std::function<Task<>(std::vector<int>)> routine);

    // Remplace une fonction lointaine vide de la version PC (3 octets, un paramètre de 32 bits)
    void fill_stub(uint32_t address, std::function<void(int)> action);

    struct Wait {                                   // attente : fin d'un appel, ou tranche suivante
        Bridge& b;
        bool await_ready() const { return false; }
        void await_suspend(std::coroutine_handle<> h) { b.frames_.back().waiting = h; }
        uint32_t await_resume() const { return b.result_; }
    };
    Wait next_slice();

private:
    struct Frame {
        Task<> task;
        int words;                                  // paramètres à retirer de la pile au retour
        std::coroutine_handle<> waiting;
    };
    Host& host_;
    struct Routine {
        int words;
        std::function<Task<>(std::vector<int>)> run;
    };
    std::map<uint16_t, Routine> routines_;
    std::map<uint32_t, std::function<void(int)>> stubs_;
    std::vector<Frame> frames_;
    bool alone_ = false;                            // tâche lancée par run
    uint16_t back_ = 0;                             // adresse de retour des fonctions appelées
    uint32_t result_ = 0;
    void trap(uint8_t n);
    void resume(std::coroutine_handle<> h);
};

}  // namespace maupiti::logic
