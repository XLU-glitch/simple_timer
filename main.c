#include "simple_timer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#    include <windows.h>
#    define sleep_ms(ms) Sleep(ms)
static uint32_t get_ms(void)
{
    return (uint32_t)GetTickCount();
}
#else
// adapt sleep_ms and get_ms for your platform
#endif

/* Common callback for all timers, context is fetched from the timer itself */
static void timer_callback(simple_timer_t* timer)
{
    printf("[%8u] %s fired\n", (unsigned int)get_ms(), (const char*)simple_timer_get_user_data(timer));
}

/**
 * @brief Test with the built-in memory pool: 3 timers from simple_timer_create()
 *        T1: 500ms infinite, T2: 1000ms x3, T3: 2000ms infinite
 */
static void test_basic_timer(void)
{
    simple_timer_t* t1;
    simple_timer_t* t2;
    simple_timer_t* t3;
    uint32_t        start;

    printf("\n=== Basic timer test (memory pool) ===\n");
    t1 = simple_timer_create();
    t2 = simple_timer_create();
    t3 = simple_timer_create();
    if (t1 == NULL || t2 == NULL || t3 == NULL)
    {
        printf("simple_timer_create failed: pool exhausted!\n");
        return;
    }

    simple_timer_set_interval(t1, 500);
    simple_timer_set_interval(t2, 1000);
    simple_timer_set_interval(t3, 2000);
    simple_timer_set_callback(t1, timer_callback);
    simple_timer_set_callback(t2, timer_callback);
    simple_timer_set_callback(t3, timer_callback);
    simple_timer_set_user_data(t1, "T1(500ms,  inf)");
    simple_timer_set_user_data(t2, "T2(1000ms, x3)");
    simple_timer_set_user_data(t3, "T3(2000ms, inf)");
    simple_timer_set_repeat_count(t2, 3); /* T2 fires 3 times, then unlinked (memory kept) */
    simple_timer_start(t1);
    simple_timer_start(t2);
    simple_timer_start(t3);

    /* Run handler for ~6 seconds */
    start = get_ms();
    while (get_ms() - start < 6000)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Release all timers back to the pool */
    simple_timer_delete(t1);
    simple_timer_delete(t2);
    simple_timer_delete(t3);
    printf("=== Basic timer test done ===\n");
}

/**
 * @brief Test priority: 3 timers with the SAME interval but different priorities.
 *        Added in scrambled order, should fire HIGH -> MEDIUM -> LOW each cycle.
 */
static void test_priority_timer(void)
{
    simple_timer_t* p_timer_low;
    simple_timer_t* p_timer_med;
    simple_timer_t* p_timer_high;
    uint32_t        start;

    printf("\n=== Priority timer test ===\n");
    p_timer_low  = simple_timer_create();
    p_timer_med  = simple_timer_create();
    p_timer_high = simple_timer_create();
    if (p_timer_low == NULL || p_timer_med == NULL || p_timer_high == NULL)
    {
        printf("simple_timer_create failed: pool exhausted!\n");
        return;
    }

    /* Configure in scrambled order with the same interval -> same deadline */
    simple_timer_set_interval(p_timer_med, 500);
    simple_timer_set_interval(p_timer_low, 500);
    simple_timer_set_interval(p_timer_high, 500);
    simple_timer_set_callback(p_timer_med, timer_callback);
    simple_timer_set_callback(p_timer_low, timer_callback);
    simple_timer_set_callback(p_timer_high, timer_callback);
    simple_timer_set_user_data(p_timer_med, "P_MED(500ms, MED)");
    simple_timer_set_user_data(p_timer_low, "P_LOW(500ms, LOW)");
    simple_timer_set_user_data(p_timer_high, "P_HIGH(500ms, HIGH)");
    /* Priority before start: it takes effect on the first insertion, no reordering needed */
    simple_timer_set_priority(p_timer_low, TIMER_PRIORITY_LOW);
    simple_timer_set_priority(p_timer_med, TIMER_PRIORITY_MEDIUM);
    simple_timer_set_priority(p_timer_high, TIMER_PRIORITY_HIGH);
    simple_timer_start(p_timer_med);
    simple_timer_start(p_timer_low);
    simple_timer_start(p_timer_high);

    /* Run handler for ~3 cycles */
    start = get_ms();
    while (get_ms() - start < 1500)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    simple_timer_delete(p_timer_low);
    simple_timer_delete(p_timer_med);
    simple_timer_delete(p_timer_high);
    printf("=== Priority timer test done ===\n");
}

/**
 * @brief Test: change interval while running.
 *        IVL starts at 500ms, after ~1.1s it is changed to 200ms.
 *        The new interval applies from the NEXT cycle (the current period is not cut short).
 */
static void test_set_interval(void)
{
    simple_timer_t* timer;
    uint32_t        start;

    printf("\n=== Set interval test ===\n");
    timer = simple_timer_create();
    if (timer == NULL)
    {
        printf("simple_timer_create failed: pool exhausted!\n");
        return;
    }

    simple_timer_set_interval(timer, 500);
    simple_timer_set_callback(timer, timer_callback);
    simple_timer_set_user_data(timer, "IVL(500->200ms)");
    simple_timer_start(timer);

    /* Run for ~1.1s at 500ms interval (about 2 firings) */
    start = get_ms();
    while (get_ms() - start < 1100)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Change interval to 200ms: the pending 500ms period still completes, then 200ms from the next reload */
    simple_timer_set_interval(timer, 200);

    /* Run for another ~1s at 200ms interval (about 5 firings) */
    start = get_ms();
    while (get_ms() - start < 1200)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    simple_timer_delete(timer);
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
    simple_timer_t* timer;
    uint32_t        start;

    printf("\n=== Remove after expire test ===\n");
    timer = simple_timer_create();
    if (timer == NULL)
    {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_set_interval(timer, 200);
    simple_timer_set_callback(timer, timer_callback);
    simple_timer_set_user_data(timer, "EXP(200ms, x1)");
    simple_timer_set_repeat_count(timer, 1); /* fires once, then unlinked (not freed) */
    simple_timer_start(timer);
    printf("  is_active after start: %s\n", simple_timer_get_active(timer) ? "true" : "false");

    /* Run for ~1 second: EXP should fire exactly once and stop */
    start = get_ms();
    while (get_ms() - start < 1000)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* After auto-expire: unlinked and active flag cleared -> is_active is false,
       and the timer can be started again directly without stop() first */
    printf("  is_active after auto-expire: %s\n", simple_timer_get_active(timer) ? "true" : "false");

    /* Re-start is allowed now (active == 0); the count was exhausted, so re-arm it */
    simple_timer_set_repeat_count(timer, 1);
    simple_timer_start(timer);
    printf("  is_active after re-start: %s\n", simple_timer_get_active(timer) ? "true" : "false");

    /* Timer already unlinked by handler but memory still valid -> delete frees it */
    simple_timer_delete(timer);
    printf("=== Remove after expire test done ===\n");
}

/* Callback that removes the current timer itself (const removed, direct pointer available) */
static void self_remove_callback(simple_timer_t* timer)
{
    printf("[%8u] %s (removing self in callback)\n", (unsigned int)get_ms(), (const char*)simple_timer_get_user_data(timer));
    simple_timer_stop(timer);
}

/**
 * @brief Test: calling simple_timer_stop() on the CURRENT timer inside its own callback.
 *        The handler's active-flag guard must prevent the stopped node from being
 *        re-inserted (no "revival"), so the timer fires exactly once.
 */
static void test_remove_self_in_callback(void)
{
    simple_timer_t* timer;
    uint32_t        start;

    printf("\n=== Remove self in callback test ===\n");
    timer = simple_timer_create();
    if (timer == NULL)
    {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_set_interval(timer, 200);
    simple_timer_set_callback(timer, self_remove_callback);
    simple_timer_set_user_data(timer, "SELF(200ms)");
    simple_timer_start(timer);

    /* Run for ~1 second: SELF should fire exactly once (removed itself), no revival loop */
    start = get_ms();
    while (get_ms() - start < 1000)
    {
        simple_timer_handler();
        sleep_ms(50);
    }

    printf("  is_active after self-remove: %s\n", simple_timer_get_active(timer) ? "true" : "false");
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
    simple_timer_t* timer;
    uint32_t        start;

    printf("\n=== Auto free test ===\n");

    /* Create timer locally: it frees itself when done, no pointer bookkeeping needed */
    timer = simple_timer_create();
    if (timer == NULL)
    {
        printf("simple_timer_create failed!\n");
        return;
    }

    simple_timer_set_interval(timer, 100);
    simple_timer_set_callback(timer, timer_callback);
    simple_timer_set_user_data(timer, "AUTO(100ms, x1)");
    simple_timer_set_repeat_count(timer, 1);
    simple_timer_set_auto_free(timer, true);
    simple_timer_start(timer);

    /* Run 1s: AUTO fires exactly once, then is auto-freed (no reload, no crash) */
    start = get_ms();
    while (get_ms() - start < 1000)
    {
        simple_timer_handler();
        sleep_ms(20);
    }

    /* timer has already been freed by auto_free - do NOT call delete() on it here */
    printf("  auto-free timer fired once and was auto-freed\n");
    printf("=== Auto free test done ===\n");
}

static uint32_t g_zero_wait_count = 0;
static uint32_t g_zero_wait_start = 0;
static bool     g_zero_wait_done  = false;

/**
 * @brief Callback for the zero-wait timer (interval == 0).
 *        Think of it as the body of a bare-metal while(1): it is called back to back
 *        within one tick period, and the next handler() call runs it again right away.
 */
static void zero_wait_callback(simple_timer_t* timer)
{
    uint32_t elapsed;

    g_zero_wait_count++;
    if (g_zero_wait_count <= 5) /* log the first few calls only, otherwise the console is flooded */
    {
        printf("[%8u] ZERO(0ms) call #%u\n", (unsigned int)get_ms(), (unsigned int)g_zero_wait_count);
    }

    /* End the demo after ~500ms: a real zero-wait timer would keep firing forever */
    elapsed = get_ms() - g_zero_wait_start;
    if (elapsed >= 500)
    {
        printf("  ZERO(0ms) called %u times in ~%ums\n", (unsigned int)g_zero_wait_count, (unsigned int)elapsed);
        g_zero_wait_done = true;
        simple_timer_delete(timer); /* deleting the running timer inside its callback is safe */
#if SIMPLE_TIMER_USE_SELF_LOOP
        /* handler() owns a while(1) and never returns, so finish the demo from here */
        printf("=== Zero-wait timer test done ===\n");
        exit(0);
#endif
    }
}

/**
 * @brief Test: zero-wait timer (interval == 0).
 *        Use case: poll a function continuously, like calling it inside a bare-metal while(1).
 *        The timer keeps firing back to back inside handler(); handler() only returns after
 *        the tick advances, or never returns at all when SIMPLE_TIMER_USE_SELF_LOOP == 1.
 */
static void test_zero_wait(void)
{
    simple_timer_t* timer;

    printf("\n=== Zero-wait timer test (interval == 0) ===\n");
    timer = simple_timer_create();
    if (timer == NULL)
    {
        printf("simple_timer_create failed: pool exhausted!\n");
        return;
    }

    simple_timer_set_interval(timer, 0); /* 0 = zero-wait mode: fire back to back */
    simple_timer_set_callback(timer, zero_wait_callback);
    simple_timer_set_user_data(timer, "ZERO(0ms)");

    g_zero_wait_count = 0;
    g_zero_wait_start = get_ms();
    g_zero_wait_done  = false;
    simple_timer_start(timer);

    /* No sleep between calls: the callback runs as fast as the handler can dispatch it */
#if SIMPLE_TIMER_USE_SELF_LOOP
    simple_timer_handler(); /* never returns: zero_wait_callback() ends the demo */
#else
    while (!g_zero_wait_done)
    {
        simple_timer_handler();
    }
    printf("=== Zero-wait timer test done ===\n");
#endif
}

int main(void)
{
    // test_basic_timer();
    // test_priority_timer();
    // test_set_interval();
    // test_remove_after_expire();
    // test_remove_self_in_callback();
    // test_auto_free();
    test_zero_wait();


    printf("\n--- All tests done ---\n");
    return 0;
}
