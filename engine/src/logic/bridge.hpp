// Pont entre la logique d'origine et sa réécriture : une fonction de MAUPITI1.EXE est remplacée par une coroutine
// C++, qui peut encore appeler des fonctions d'origine (call) ou rendre la main jusqu'à la tranche d'exécution
// suivante (next_slice). Disparaîtra avec l'émulateur.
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

    // Remplace la fonction (appel proche, segment 0) à cette adresse
    void replace(uint16_t address, std::function<Task<>()> routine);

    struct Wait {                                   // attente : fin d'un appel, ou tranche suivante
        Bridge& b;
        bool await_ready() const { return false; }
        void await_suspend(std::coroutine_handle<> h) { b.frames_.back().waiting = h; }
        uint32_t await_resume() const { return b.result_; }
    };
    // Appelle une fonction d'origine ; paramètres dans l'ordre où elle les reçoit. Rend DX:AX.
    Wait call(uint16_t address, std::initializer_list<int> args = {});
    Wait next_slice();

private:
    struct Frame {
        Task<> task;
        std::coroutine_handle<> waiting;
    };
    Host& host_;
    std::map<uint16_t, std::function<Task<>()>> routines_;
    std::vector<Frame> frames_;
    uint16_t back_ = 0;                             // adresse de retour des fonctions appelées
    uint32_t result_ = 0;
    void trap(uint8_t n);
    void resume(std::coroutine_handle<> h);
};

}  // namespace maupiti::logic
