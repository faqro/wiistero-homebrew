// BlocksDS replacement for libstdc++'s <bits/std_thread.h> when _GLIBCXX_HAS_GTHREADS is undefined.
// Implements std::thread and std::this_thread::{get_id, yield} on top of compat/nds_threads.c (libnds cothread).
#ifndef _GLIBCXX_THREAD_H
#define _GLIBCXX_THREAD_H 1

#if defined(__cplusplus) && __cplusplus >= 201103L

#include <bits/c++config.h>
#include <bits/functional_hash.h>
#include <bits/invoke.h>
#include <bits/refwrap.h>
#include <bits/unique_ptr.h>
#include <exception>
#include <iosfwd>
#include <pthread.h>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>

namespace std _GLIBCXX_VISIBILITY(default) {
_GLIBCXX_BEGIN_NAMESPACE_VERSION

class thread {
public:
    using native_handle_type = pthread_t;

    class id {
        native_handle_type _M_thread;

    public:
        constexpr id() noexcept : _M_thread(0) {}
        explicit constexpr id(native_handle_type __id) noexcept : _M_thread(__id) {}

    private:
        friend class thread;
        friend struct hash<id>;

        friend constexpr bool operator==(id __x, id __y) noexcept { return __x._M_thread == __y._M_thread; }
#if __cpp_lib_three_way_comparison
        friend strong_ordering operator<=>(id __x, id __y) noexcept;
#else
        friend bool operator<(id __x, id __y) noexcept;
#endif

        template <class _CharT, class _Traits>
        friend basic_ostream<_CharT, _Traits>& operator<<(basic_ostream<_CharT, _Traits>& __out, id __id);
    };

private:
    id _M_id;

    template <typename _Tp>
    using __not_same = __not_<is_same<__remove_cvref_t<_Tp>, thread>>;

public:
    thread() noexcept = default;

    template <typename _Callable, typename... _Args, typename = _Require<__not_same<_Callable>>>
    explicit thread(_Callable&& __f, _Args&&... __args) {
        using _State = tuple<decay_t<_Callable>, decay_t<_Args>...>;
        unique_ptr<_State> __state(new _State(std::forward<_Callable>(__f), std::forward<_Args>(__args)...));
        pthread_t __h = 0;
        int __rc = pthread_create(
            &__h, nullptr,
            [](void* __p) -> void* {
                unique_ptr<_State> __s(static_cast<_State*>(__p));
                std::apply(
                    [](auto&& __fn, auto&&... __a) {
                        std::__invoke(std::forward<decltype(__fn)>(__fn), std::forward<decltype(__a)>(__a)...);
                    },
                    std::move(*__s));
                return nullptr;
            },
            __state.get());
        if (__rc != 0) throw system_error(__rc, generic_category());
        __state.release();
        _M_id = id(__h);
    }

    ~thread() {
        if (joinable()) std::__terminate();
    }

    thread(const thread&) = delete;
    thread(thread&& __t) noexcept { swap(__t); }
    thread& operator=(const thread&) = delete;
    thread& operator=(thread&& __t) noexcept {
        if (joinable()) std::__terminate();
        swap(__t);
        return *this;
    }

    void swap(thread& __t) noexcept { std::swap(_M_id, __t._M_id); }

    bool joinable() const noexcept { return !(_M_id == id()); }

    id get_id() const noexcept { return _M_id; }

    native_handle_type native_handle() { return _M_id._M_thread; }

    void join() {
        if (!joinable()) throw system_error(make_error_code(errc::invalid_argument));
        const pthread_t __h = _M_id._M_thread;
        int __rc = pthread_join(__h, nullptr);
        if (__rc != 0) throw system_error(__rc, generic_category());
        _M_id = id();
    }

    void detach() {
        if (!joinable()) throw system_error(make_error_code(errc::invalid_argument));
        const pthread_t __h = _M_id._M_thread;
        int __rc = pthread_detach(__h);
        if (__rc != 0) throw system_error(__rc, generic_category());
        _M_id = id();
    }

    static unsigned int hardware_concurrency() noexcept { return 1; }
};

inline void swap(thread& __x, thread& __y) noexcept { __x.swap(__y); }

template <>
struct hash<thread::id> : public __hash_base<size_t, thread::id> {
    size_t operator()(const thread::id& __id) const noexcept {
        return hash<thread::native_handle_type>{}(__id._M_thread);
    }
};

namespace this_thread {
inline thread::id get_id() noexcept { return thread::id(pthread_self()); }
inline void yield() noexcept { sched_yield(); }
} // namespace this_thread

_GLIBCXX_END_NAMESPACE_VERSION
} // namespace std

#endif

#endif
