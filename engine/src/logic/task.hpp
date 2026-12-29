// Coroutines du jeu : une Task peut en attendre une autre ; Runner fait avancer celle du jeu d'une tranche à la fois,
// jusqu'à ce qu'elle attende la suivante (next_slice).
#pragma once

#include <coroutine>
#include <exception>
#include <optional>
#include <utility>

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

class Runner {
public:
    Runner() = default;
    Runner(const Runner&) = delete;
    Runner& operator=(const Runner&) = delete;

    void run(Task<> task) {
        waiting_ = {};
        task_.emplace(std::move(task));
    }
    // Une tranche ; faux quand la tâche est finie
    bool step() {
        if (!task_) return false;
        (waiting_ ? waiting_ : task_->handle()).resume();
        if (!task_->done()) return true;
        const Task<> over = std::move(*task_);
        task_.reset();
        waiting_ = {};
        over.check();
        return false;
    }

    struct Wait {
        Runner& r;
        bool await_ready() const { return false; }
        void await_suspend(std::coroutine_handle<> h) { r.waiting_ = h; }
        void await_resume() const {}
    };
    Wait next_slice() { return {*this}; }

private:
    std::optional<Task<>> task_;
    std::coroutine_handle<> waiting_;               // coroutine qui attend la tranche suivante
};

}  // namespace maupiti::logic
