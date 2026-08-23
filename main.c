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
static void timer_callback(const simple_timer_t *timer, void *user_data)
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
#if SIMPLE_TIMER_USE_DYNAMIC
static void test_dynamic_timer(void)
{
    simple_timer_t *d_timer_1;
    simple_timer_t *d_timer_2;
    simple_timer_t *d_timer_3;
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
    simple_timer_set_repeat_count(d_timer_1, 5);  /* D1 fires 5 times then auto-freed */
    simple_timer_set_repeat_count(d_timer_3, 2);  /* D3 fires 2 times then auto-freed */

    /* Run handler for ~6 seconds */
    start = get_ms();
    while (get_ms() - start < 6000) {
        simple_timer_handler();
        sleep_ms(50);
    }

    /* Remove remaining timers (dynamic, freed automatically) */
    simple_timer_remove(d_timer_1);
    simple_timer_remove(d_timer_2);
    simple_timer_remove(d_timer_3);
    printf("=== Dynamic timer test done ===\n");
}
#endif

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

int main(void)
{
    printf("sizeof(simple_timer_t) = %u\n", (unsigned int)sizeof(simple_timer_t));

    // test_static_timer();
    test_priority_timer();

// #if SIMPLE_TIMER_USE_DYNAMIC
//     test_dynamic_timer();
// #endif

    printf("\n--- All tests done ---\n");
    return 0;
}
