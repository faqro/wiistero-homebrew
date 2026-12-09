# Patches libdatachannel for the Wii U. Run by FetchContent as part of PATCH_COMMAND:
#   cmake -DDC_DIR=<libdatachannel source dir> -P libdatachannel_tls.cmake
# Idempotent: re-running on an already patched tree changes nothing.
#
# WUT has no thread-local storage: elf2rpl rejects the TPREL relocations that `thread_local` produces, and devkitPPC's
# GCC has no emulated-TLS mode. libdatachannel has exactly one use, the per-thread random engine in src/impl/utils.hpp.
# This replaces it with the same engine kept in a pthread key (WUT implements those on top of coreinit's
# thread-specific data), seeded per thread the way the thread_local version was.
if(NOT DC_DIR)
    message(FATAL_ERROR "DC_DIR (libdatachannel source directory) is required")
endif()

set(utils_hpp "${DC_DIR}/src/impl/utils.hpp")
file(READ "${utils_hpp}" content)
if(NOT content MATCHES "wiistero_thread_engine")
    set(old_body "\tstatic thread_local std::seed_seq seed = random_seed();\n\tstatic thread_local Generator engine{seed};\n\treturn random_engine_wrapper<Generator, Result>{engine};")
    set(new_body "\treturn random_engine_wrapper<Generator, Result>{wiistero_thread_engine<Generator>()};")
    string(REPLACE "${old_body}" "${new_body}" patched "${content}")
    if(patched STREQUAL content)
        message(FATAL_ERROR "libdatachannel changed: utils.hpp thread_local patch no longer applies")
    endif()
    set(helper "// One generator per thread and Generator type, in a pthread key instead of thread_local storage.
template <typename Generator> Generator &wiistero_thread_engine() {
	static const pthread_key_t key = [] {
		pthread_key_t k;
		pthread_key_create(&k, [](void *p) { delete static_cast<Generator *>(p); });
		return k;
	}();
	void *p = pthread_getspecific(key);
	if (!p) {
		std::seed_seq seed = random_seed();
		p = new Generator{seed};
		pthread_setspecific(key, p);
	}
	return *static_cast<Generator *>(p);
}

// Return a wrapped thread-local seeded random number generator")
    string(REPLACE "// Return a wrapped thread-local seeded random number generator" "${helper}" patched "${patched}")
    string(REPLACE "#include <random>" "#include <pthread.h>\n#include <random>" patched "${patched}")
    if(NOT patched MATCHES "#include <pthread.h>")
        message(FATAL_ERROR "libdatachannel changed: utils.hpp has no <random> include to patch")
    endif()
    file(WRITE "${utils_hpp}" "${patched}")
    message(STATUS "Patched utils.hpp: thread_local random engine -> pthread key (Wii U)")
endif()
