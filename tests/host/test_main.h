/**
 * @file    test_main.h
 * @brief   Minimal test makroları.
 */
#ifndef TEST_MAIN_H
#define TEST_MAIN_H

#include <stdio.h>
#include <string.h>

static int g_failures;

#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_failures++; } } while (0)

#define CHECK_STR(a, b) do { const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_) != 0) { \
    printf("FAIL %s:%d:\n  got:  %s\n  want: %s\n", __FILE__, __LINE__, a_, b_); g_failures++; } } while (0)

#define TEST_RESULT() (printf("%s\n", g_failures ? "BAŞARISIZ" : "OK"), g_failures ? 1 : 0)

#endif /* TEST_MAIN_H */
