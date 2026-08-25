#include "simple_timer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define sleep_ms(ms) Sleep(ms)
static uint32_t get_ms(void) { return (uint32_t)GetTickCount(); }
#else
// adapt sleep_ms and get_ms for your platform
#endif

/* Common callback for all timers, user_data carries the timer name */
static void timer_callback(simple_timer_t *timer, void *user_data)
{
    (void)timer;
    printf("[%8u] %s fired\n", (unsigned int)get_ms(), (const char *)user_data);
}

/**
 * @brief Test with static memory: 3 timers stored in static storage
 *        S1: 500ms infinite, S2: 1000ms x3, S3: 2000ms infinite
 */
static void test_static_timer(void)
{
    static simple_timer_t s_timer_1 = {0};  /* zero-initialized by static storage */
    static simple_timer_t s_timer_2 = {0};
    static simple_timer_t s_timer_3 = {0};
    uint32_t start;

    printf("\n=== Static timer test ===\n");
    simple_timer_add(&s_timer_1, 500, timer_callback, "S1(500ms,  inf)");
    simple_timer_add(&s_timer_2, 1000, timer_callback, "S2(1000ms, x3)");
    simple_timer_add(&s_timer_3, 2000, timer_callback, "S3(2000ms, inf)");
    simple_timer_set_repeat_count(&s_timer_2, 3);  /* S2 fires 3 times then auto-removed */

    /* Run handler for ~6 seconds */
    start = get_ms();
    while (get_ms() - start < 6000) {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Remove remaining timers (static, not freed) */
    simple_timer_remove(&s_timer_1);
    simple_timer_remove(&s_timer_2);
    simple_timer_remove(&s_timer_3);
    printf("=== Static timer test done ===\n");
}

/**
 * @brief Test with dynamic memory: 3 timers allocated by simple_timer_create()
 *        D1: 300ms x5, D2: 700ms infinite, D3: 1500ms x2
 */
static void test_dynamic_timer(void)
{
    simple_timer_t *d_timer_1 = NULL;
    simple_timer_t *d_timer_2 = NULL;
    simple_timer_t *d_timer_3 = NULL;
    uint32_t start;

    printf("\n=== Dynamic timer test ===\n");
    d_timer_1 = simple_timer_create();
    d_timer_2 = simple_timer_create();
    d_timer_3 = simple_timer_create();
    if (d_timer_1 == NULL || d_timer_2 == NULL || d_timer_3 == NULL) {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_add(d_timer_1, 300, timer_callback, "D1(300ms,  x5)");
    simple_timer_add(d_timer_2, 700, timer_callback, "D2(700ms,  inf)");
    simple_timer_add(d_timer_3, 1500, timer_callback, "D3(1500ms, x2)");
    simple_timer_set_repeat_count(d_timer_1, 5);  /* D1 fires 5 times then unlinked (not freed) */
    simple_timer_set_repeat_count(d_timer_3, 2);  /* D3 fires 2 times then unlinked (not freed) */

    /* Run handler for ~6 seconds */
    start = get_ms();
    while (get_ms() - start < 6000) {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Delete remaining dynamic timers (free memory) */
    simple_timer_delete(d_timer_1);
    simple_timer_delete(d_timer_2);
    simple_timer_delete(d_timer_3);

    d_timer_1 = NULL;
    d_timer_2 = NULL;
    d_timer_3 = NULL;
    printf("=== Dynamic timer test done ===\n");
}

/**
 * @brief Test priority: 3 timers with the SAME interval but different priorities.
 *        Added in scrambled order, should fire HIGH -> MEDIUM -> LOW each cycle.
 */
static void test_priority_timer(void)
{
    static simple_timer_t p_timer_low = {0};
    static simple_timer_t p_timer_med = {0};
    static simple_timer_t p_timer_high = {0};
    uint32_t start;

    printf("\n=== Priority timer test ===\n");
    /* Add in scrambled order with the same interval -> same deadline */
    simple_timer_add(&p_timer_med,  500, timer_callback, "P_MED(500ms, MED)");
    simple_timer_add(&p_timer_low,  500, timer_callback, "P_LOW(500ms, LOW)");
    simple_timer_add(&p_timer_high, 500, timer_callback, "P_HIGH(500ms, HIGH)");
    /* Set priority AFTER add: list is re-inserted immediately, no need to wait for reload */
    simple_timer_set_priority(&p_timer_low,  TIMER_PRIORITY_LOW);
    simple_timer_set_priority(&p_timer_med,  TIMER_PRIORITY_MEDIUM);
    simple_timer_set_priority(&p_timer_high, TIMER_PRIORITY_HIGH);

    /* Run handler for ~3 cycles */
    start = get_ms();
    while (get_ms() - start < 1500) {
        simple_timer_handler();
        sleep_ms(50);
    }

    simple_timer_remove(&p_timer_low);
    simple_timer_remove(&p_timer_med);
    simple_timer_remove(&p_timer_high);
    printf("=== Priority timer test done ===\n");
}

/**
 * @brief Test: change interval while running.
 *        IVL starts at 500ms, after ~1.1s it is changed to 200ms (takes effect immediately).
 *        Expect ~2 firings at 500ms, then much more frequent firings at 200ms.
 */
static void test_set_interval(void)
{
    static simple_timer_t timer = {0};
    uint32_t start;

    printf("\n=== Set interval test ===\n");
    simple_timer_add(&timer, 500, timer_callback, "IVL(500->200ms)");

    /* Run for ~1.1s at 500ms interval (about 2 firings) */
    start = get_ms();
    while (get_ms() - start < 1100) {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Change interval to 200ms, takes effect immediately (deadline recomputed) */
    simple_timer_set_interval(&timer, 200);

    /* Run for another ~1s at 200ms interval (about 5 firings) */
    start = get_ms();
    while (get_ms() - start < 1200) {
        simple_timer_handler();
        sleep_ms(50);
    }

    simple_timer_remove(&timer);
    printf("=== Set interval test done ===\n");
}

/**
 * @brief Test: dynamic timer with count=1 fires once, handler unlinks it but does NOT free.
 *        The user later calls simple_timer_delete() to release the memory.
 * @note This verifies that the timer pointer stays valid after auto-expire (no dangling pointer),
 *       and that delete() can still free it even though it is no longer in the list.
 */
static void test_remove_after_expire(void)
{
    simple_timer_t *timer;
    uint32_t start;

    printf("\n=== Remove after expire test ===\n");
    timer = simple_timer_create();
    if (timer == NULL) {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_add(timer, 200, timer_callback, "EXP(200ms, x1)");
    simple_timer_set_repeat_count(timer, 1);  /* fires once, then unlinked (not freed) */
    printf("  is_active after add: %s\n", simple_timer_is_active(timer) ? "true" : "false");

    /* Run for ~1 second: EXP should fire exactly once and stop */
    start = get_ms();
    while (get_ms() - start < 1000) {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* After auto-expire: unlinked and active flag cleared -> is_active is false,
       and the timer can be re-added directly without remove() first */
    printf("  is_active after auto-expire: %s\n", simple_timer_is_active(timer) ? "true" : "false");

    /* Re-add is allowed now (active == 0) */
    simple_timer_add(timer, 200, timer_callback, "EXP(200ms, x1)");
    printf("  is_active after re-add: %s\n", simple_timer_is_active(timer) ? "true" : "false");

    /* Timer already unlinked by handler but memory still valid -> delete frees it */
    simple_timer_delete(timer);
    printf("=== Remove after expire test done ===\n");
}

/* Callback that removes the current timer itself (const removed, direct pointer available) */
static void self_remove_callback(simple_timer_t *timer, void *user_data)
{
    (void)user_data;
    printf("[%8u] %s (removing self in callback)\n",
           (unsigned int)get_ms(), (const char *)user_data);
    simple_timer_remove(timer);
}

/**
 * @brief Test: calling simple_timer_remove() on the CURRENT timer inside its own callback.
 *        The handler's active-flag guard must prevent the zeroed node from being
 *        re-inserted (no "revival"), so the timer fires exactly once.
 */
static void test_remove_self_in_callback(void)
{
    simple_timer_t *timer;
    uint32_t start;

    printf("\n=== Remove self in callback test ===\n");
    timer = simple_timer_create();
    if (timer == NULL) {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_add(timer, 200, self_remove_callback, "SELF(200ms)");

    /* Run for ~1 second: SELF should fire exactly once (removed itself), no revival loop */
    start = get_ms();
    while (get_ms() - start < 1000) {
        simple_timer_handler();
        sleep_ms(50);
    }

    printf("  is_active after self-remove: %s\n", simple_timer_is_active(timer) ? "true" : "false");
    simple_timer_delete(timer);
    printf("=== Remove self in callback test done ===\n");
}

/**
 * @brief Test: auto_free flag. A dynamic timer with auto_free=true is freed
 *        automatically when its repeat count is exhausted (like an implicit delete()).
 *        Benefit: the timer can be created locally (not global) and the pointer
 *        does NOT need to be kept nor deleted manually afterwards.
 */
static void test_auto_free(void)
{
    simple_timer_t *timer;
    uint32_t start;

    printf("\n=== Auto free test ===\n");

    /* Create timer locally: it frees itself when done, no pointer bookkeeping needed */
    timer = simple_timer_create();
    if (timer == NULL) {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_add(timer, 100, timer_callback, "AUTO(100ms, x1)");
    simple_timer_set_repeat_count(timer, 1);
    simple_timer_set_auto_free(timer, true);

    /* Run 1s: AUTO fires exactly once, then is auto-freed (no reload, no crash) */
    start = get_ms();
    while (get_ms() - start < 1000) {
        simple_timer_handler();
        sleep_ms(20);
    }

    /* timer has already been freed by auto_free - do NOT call delete() on it here */
    printf("  auto-free timer fired once and was auto-freed\n");
    printf("=== Auto free test done ===\n");
}

int main(void)
{
    printf("sizeof(simple_timer_t) = %u\n", (unsigned int)sizeof(simple_timer_t));

    // test_static_timer();
    // test_dynamic_timer();
    // test_priority_timer();
    // test_set_interval();
    // test_remove_after_expire();
    // test_remove_self_in_callback();
    test_auto_free();

    printf("\n--- All tests done ---\n");
    return 0;
}
