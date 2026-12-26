/* Atomic operations for the ARM946E-S in the Nintendo DS (ARMv5TE): it has no load/store-exclusive instructions, so GCC
 * turns std::atomic read-modify-write operations into calls to the libgcc atomic ABI (__atomic_*_N) and the legacy
 * __sync_*_N functions, and nothing provides them. The ARM9 is a single core, so masking interrupts around the
 * operation (libnds enterCriticalSection/leaveCriticalSection) is enough: no other cothread or interrupt handler can
 * run in between. Plain aligned loads and stores are already atomic and are inlined by GCC for 1, 2 and 4 bytes. */
#include <nds/interrupts.h>
#include <stdbool.h>
#include <stdint.h>

#define ATOMIC_BEGIN int irqState_ = enterCriticalSection()
#define ATOMIC_END leaveCriticalSection(irqState_)

#define DEFINE_SIZE(N, T)                                                                                       \
    T __atomic_load_##N(const volatile void* p, int mo) {                                                       \
        (void)mo;                                                                                               \
        ATOMIC_BEGIN;                                                                                           \
        T v = *(const volatile T*)p;                                                                            \
        ATOMIC_END;                                                                                             \
        return v;                                                                                               \
    }                                                                                                           \
    void __atomic_store_##N(volatile void* p, T v, int mo) {                                                    \
        (void)mo;                                                                                               \
        ATOMIC_BEGIN;                                                                                           \
        *(volatile T*)p = v;                                                                                    \
        ATOMIC_END;                                                                                             \
    }                                                                                                           \
    T __atomic_exchange_##N(volatile void* p, T v, int mo) {                                                    \
        (void)mo;                                                                                               \
        ATOMIC_BEGIN;                                                                                           \
        T old = *(volatile T*)p;                                                                                \
        *(volatile T*)p = v;                                                                                    \
        ATOMIC_END;                                                                                             \
        return old;                                                                                             \
    }                                                                                                           \
    bool __atomic_compare_exchange_##N(volatile void* p, void* expected, T desired, bool weak, int s, int f) {  \
        (void)weak;                                                                                             \
        (void)s;                                                                                                \
        (void)f;                                                                                                \
        ATOMIC_BEGIN;                                                                                           \
        T old = *(volatile T*)p;                                                                                \
        bool ok = old == *(T*)expected;                                                                         \
        if (ok) *(volatile T*)p = desired; else *(T*)expected = old;                                            \
        ATOMIC_END;                                                                                             \
        return ok;                                                                                              \
    }                                                                                                           \
    DEFINE_RMW(N, T, add, old + v)                                                                              \
    DEFINE_RMW(N, T, sub, old - v)                                                                              \
    DEFINE_RMW(N, T, and, old & v)                                                                              \
    DEFINE_RMW(N, T, or, old | v)                                                                               \
    DEFINE_RMW(N, T, xor, old ^ v)                                                                              \
    DEFINE_RMW(N, T, nand, ~(old & v))                                                                          \
    /* legacy __sync builtins */                                                                                \
    T __sync_val_compare_and_swap_##N(volatile void* p, T expected, T desired) {                                \
        ATOMIC_BEGIN;                                                                                           \
        T old = *(volatile T*)p;                                                                                \
        if (old == expected) *(volatile T*)p = desired;                                                         \
        ATOMIC_END;                                                                                             \
        return old;                                                                                             \
    }                                                                                                           \
    bool __sync_bool_compare_and_swap_##N(volatile void* p, T expected, T desired) {                            \
        return __sync_val_compare_and_swap_##N(p, expected, desired) == expected;                               \
    }                                                                                                           \
    T __sync_lock_test_and_set_##N(volatile void* p, T v) { return __atomic_exchange_##N(p, v, 0); }            \
    void __sync_lock_release_##N(volatile void* p) { __atomic_store_##N(p, 0, 0); }

#define DEFINE_RMW(N, T, NAME, EXPR)                                                                            \
    T __atomic_fetch_##NAME##_##N(volatile void* p, T v, int mo) {                                              \
        (void)mo;                                                                                               \
        ATOMIC_BEGIN;                                                                                           \
        T old = *(volatile T*)p;                                                                                \
        *(volatile T*)p = (T)(EXPR);                                                                            \
        ATOMIC_END;                                                                                             \
        return old;                                                                                             \
    }                                                                                                           \
    T __atomic_##NAME##_fetch_##N(volatile void* p, T v, int mo) {                                              \
        (void)mo;                                                                                               \
        ATOMIC_BEGIN;                                                                                           \
        T old = *(volatile T*)p;                                                                                \
        T result = (T)(EXPR);                                                                                   \
        *(volatile T*)p = result;                                                                               \
        ATOMIC_END;                                                                                             \
        return result;                                                                                          \
    }                                                                                                           \
    T __sync_fetch_and_##NAME##_##N(volatile void* p, T v) { return __atomic_fetch_##NAME##_##N(p, v, 0); }     \
    T __sync_##NAME##_and_fetch_##N(volatile void* p, T v) { return __atomic_##NAME##_fetch_##N(p, v, 0); }

DEFINE_SIZE(1, uint8_t)
DEFINE_SIZE(2, uint16_t)
DEFINE_SIZE(4, uint32_t)
DEFINE_SIZE(8, uint64_t)

/* __sync_synchronize is provided by BlocksDS ds_arm9.specs (--defsym=__sync_synchronize=__sync_synchronize_none). */

bool __atomic_test_and_set(volatile void* p, int mo) {
    (void)mo;
    ATOMIC_BEGIN;
    uint8_t old = *(volatile uint8_t*)p;
    *(volatile uint8_t*)p = 1;
    ATOMIC_END;
    return old != 0;
}
void __atomic_clear(volatile void* p, int mo) { __atomic_store_1(p, 0, mo); }
