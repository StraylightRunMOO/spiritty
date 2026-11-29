/*
 * Minimal C11 test framework. Header-only API; storage definitions live in
 * the TU that defines ESC_TEST_FRAMEWORK_IMPL before including this header
 * (typically test_main.c).
 *
 * Usage:
 *   #include "test_framework.h"
 *   ESC_TEST(category, name) { ... ASSERT_EQ_INT(a, b); ... }
 *
 *   // exactly one TU:
 *   #define ESC_TEST_FRAMEWORK_IMPL
 *   #include "test_framework.h"
 *   int main(void) { return esc_run_all_tests(); }
 *
 * Tests register themselves at static-init time via constructor attrs.
 * GCC/Clang only — that's what we target.
 */
#ifndef ESC_TEST_FRAMEWORK_H
#define ESC_TEST_FRAMEWORK_H

#include <inttypes.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#  define ESC_TEST_CTOR    __attribute__((constructor))
#  define ESC_TEST_UNUSED  __attribute__((unused))
#else
#  define ESC_TEST_CTOR
#  define ESC_TEST_UNUSED
#endif

typedef void (*esc_test_fn)(void);

typedef struct esc_test_case {
    const char* name;
    esc_test_fn  fn;
} esc_test_case;

#ifndef ESC_TEST_MAX
#  define ESC_TEST_MAX 1024
#endif

/* These symbols are defined exactly once, in the TU that sets
 * ESC_TEST_FRAMEWORK_IMPL. Other TUs see only the extern declarations and
 * call esc_test_register() / ESC_FAIL() into them. */
extern esc_test_case esc_test_registry_[ESC_TEST_MAX];
extern size_t       esc_test_count_;
extern jmp_buf      esc_test_jmp_;
extern const char*  esc_test_fail_msg_;

void esc_test_register(const char* name, esc_test_fn fn);
int  esc_run_all_tests(void);

#define ESC_TEST(category, name)                                                \
    static void test_##category##_##name##_fn(void);                           \
    static void ESC_TEST_CTOR test_##category##_##name##_reg(void) {            \
        esc_test_register(#category ":" #name, test_##category##_##name##_fn);  \
    }                                                                          \
    static void test_##category##_##name##_fn(void)

#define ESC_FAIL(msg)                       \
    do {                                   \
        esc_test_fail_msg_ = (msg);         \
        longjmp(esc_test_jmp_, 1);          \
    } while (0)

#define ASSERT_TRUE(expr)                                                  \
    do {                                                                   \
        if (!(expr)) {                                                     \
            static char _msg[256];                                         \
            snprintf(_msg, sizeof _msg,                                    \
                     "ASSERT_TRUE(%s) at %s:%d", #expr, __FILE__, __LINE__);\
            ESC_FAIL(_msg);                                                 \
        }                                                                  \
    } while (0)

#define ASSERT_FALSE(expr) ASSERT_TRUE(!(expr))

#define ASSERT_EQ_INT(a, b)                                                \
    do {                                                                   \
        long long _a = (long long)(a), _b = (long long)(b);                \
        if (_a != _b) {                                                    \
            static char _msg[256];                                         \
            snprintf(_msg, sizeof _msg,                                    \
                     "ASSERT_EQ(%s, %s) at %s:%d (%lld != %lld)",          \
                     #a, #b, __FILE__, __LINE__, _a, _b);                  \
            ESC_FAIL(_msg);                                                 \
        }                                                                  \
    } while (0)

#define ASSERT_NE_INT(a, b)                                                \
    do {                                                                   \
        long long _a = (long long)(a), _b = (long long)(b);                \
        if (_a == _b) {                                                    \
            static char _msg[256];                                         \
            snprintf(_msg, sizeof _msg,                                    \
                     "ASSERT_NE(%s, %s) at %s:%d (both = %lld)",           \
                     #a, #b, __FILE__, __LINE__, _a);                      \
            ESC_FAIL(_msg);                                                 \
        }                                                                  \
    } while (0)

#define ASSERT_LT(a, b) ASSERT_TRUE((a) < (b))
#define ASSERT_LE(a, b) ASSERT_TRUE((a) <= (b))
#define ASSERT_GT(a, b) ASSERT_TRUE((a) > (b))
#define ASSERT_GE(a, b) ASSERT_TRUE((a) >= (b))

#define ASSERT_STR_EQ(a, b)                                                \
    do {                                                                   \
        const char* _a = (a);                                              \
        const char* _b = (b);                                              \
        if (!_a || !_b || strcmp(_a, _b) != 0) {                           \
            static char _msg[512];                                         \
            snprintf(_msg, sizeof _msg,                                    \
                     "ASSERT_STR_EQ at %s:%d (\"%s\" != \"%s\")",          \
                     __FILE__, __LINE__,                                   \
                     _a ? _a : "(null)", _b ? _b : "(null)");              \
            ESC_FAIL(_msg);                                                 \
        }                                                                  \
    } while (0)

/* ---- Storage and run loop (compiled into one TU) ----------------------- */

#ifdef ESC_TEST_FRAMEWORK_IMPL

esc_test_case esc_test_registry_[ESC_TEST_MAX];
size_t       esc_test_count_     = 0;
jmp_buf      esc_test_jmp_;
const char*  esc_test_fail_msg_  = NULL;

void esc_test_register(const char* name, esc_test_fn fn) {
    if (esc_test_count_ >= ESC_TEST_MAX) {
        fprintf(stderr, "test framework: ESC_TEST_MAX exceeded\n");
        abort();
    }
    esc_test_registry_[esc_test_count_].name = name;
    esc_test_registry_[esc_test_count_].fn   = fn;
    esc_test_count_++;
}

int esc_run_all_tests(void) {
    size_t passed = 0, failed = 0;
    printf("Running %zu tests...\n\n", esc_test_count_);
    for (size_t i = 0; i < esc_test_count_; ++i) {
        const esc_test_case* tc = &esc_test_registry_[i];
        printf("[ RUN    ] %s\n", tc->name);
        esc_test_fail_msg_ = NULL;
        if (setjmp(esc_test_jmp_) == 0) {
            tc->fn();
            printf("[     OK ] %s\n", tc->name);
            ++passed;
        } else {
            printf("[ FAILED ] %s -- %s\n", tc->name,
                   esc_test_fail_msg_ ? esc_test_fail_msg_ : "(no message)");
            ++failed;
        }
    }
    printf("\n============================================\n");
    printf("Tests passed: %zu\n", passed);
    printf("Tests failed: %zu\n", failed);
    printf("============================================\n");
    return failed == 0 ? 0 : 1;
}

#endif /* ESC_TEST_FRAMEWORK_IMPL */

#endif /* ESC_TEST_FRAMEWORK_H */
