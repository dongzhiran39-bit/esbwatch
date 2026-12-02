/* tiny test helpers. SPDX-License-Identifier: MIT */
#ifndef T_H
#define T_H
#include <stdio.h>
#include <stdlib.h>
static int t_fail, t_run;
#define CHECK(c) do { t_run++; if (!(c)) { t_fail++; \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); t_run++; \
    if (_a != _b) { t_fail++; fprintf(stderr, "%s:%d: %s == %lld, expected %s == %lld\n", \
    __FILE__, __LINE__, #a, _a, #b, _b); } } while (0)
#define T_DONE(name) do { printf("%-22s %d checks, %d failed\n", name, t_run, t_fail); \
    return t_fail ? 1 : 0; } while (0)
#define MS(x) ((uint64_t)(x) * 1000000ull)
#endif
