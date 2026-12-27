// TEST(name) { CHECK(x); CHECK_NEAR(a, b, tolerance); }
#pragma once
#include <cmath>
#include <cstdio>

struct Test {
    const char* name; void (*fn)(); Test* next;
    static inline Test* first = nullptr;
    static inline int failures = 0;
    Test(const char* n, void (*f)()) : name(n), fn(f), next(first) { first = this; }
};
#define TEST(n) static void n(); static Test reg_##n(#n, n); static void n()
#define CHECK(x) do { if (!(x)) { Test::failures++; printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); } } while (0)
#define CHECK_NEAR(a, b, tol) do { const double a_ = (a), b_ = (b); if (!(std::fabs(a_ - b_) <= (tol))) { \
    Test::failures++; printf("%s:%d: %s = %g, expected %g\n", __FILE__, __LINE__, #a, a_, b_); } } while (0)
