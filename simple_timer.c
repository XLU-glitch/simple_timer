#include "simple_timer.h"
#include <string.h>
#include <stdio.h>


/*
    动态内存分配算法：
    算法推荐
    1. lwmem：https://github.com/MaJerle/lwmem              ：平衡
    2. tlsf: https://github.com/rmind/tlsf                  ：效率最高
    3. umm_malloc: https://github.com/rhempel/umm_malloc     ：内存占用最小
    绝对不推荐使用C语言内置的malloc/free函数，内存碎片率高，实时性差，不同平台实现不一致！！！

    本库参考：MultiTimer v2

    原版内存占用极小,但有一些小隐患：
    - 定时器没有AutoReload功能和RepeatCount功能，不能自动重新启动定时器，也不能指定重复次数
    - 原版tick采用的64位变量，大部分单片机都是32位的tick，有隐患
    - 原版tick没有考虑回绕情况，很多判断都是直接默认线性增长，有隐患
    - 每次重新启动定时器先移除（removeTimer），属于冗余操作

    uint64_t PlatformTicksGetFunc(void) {
    return (uint64_t)HAL_GetTick();  
    }
    这样 uint64_t 就退化成 uint32_t，49.7 天后回绕，currentTicks >= deadline 就会失效。


*/

#ifdef _WIN32
#include <windows.h>
#else
// include your sys tick function
// include your malloc/free function

#endif

static simple_timer_t *g_timer_list = NULL;

/**
 * @brief Assert function for simple_timer
 * @param file File name where the assert occurred
 * @param line Line number where the assert occurred
 */
void simple_timer_assert_port(const char* file,uint32_t line)
{
    printf("simple_timer_assert_port: %s:%d\n",file,line);
    while(1){}
}

/**
 * @brief Get the current tick count
 * @return uint32_t Current tick count
 * @note This function is platform-dependent. It returns the number of milliseconds since the system started.
 *       On Windows, it is equivalent to GetTickCount(). On other platforms, it may be implemented using other APIs.
 */
uint32_t simple_timer_get_tick_port(void)
{
    // todo
    #ifdef _WIN32
    return GetTickCount();
    #else

    #endif
}

#if SIMPLE_TIMER_USE_DYNCAMIC
/**
 * @brief Allocate memory for a timer
 * @param size Size of the memory to allocate
 * @return Pointer to the allocated memory, or NULL if allocation failed
 */
void* simple_timer_malloc_port(uint32_t size)
{
    // todo
    #ifdef _WIN32
    return malloc(size);
    #else

    #endif
}

/**
 * @brief Free memory allocated for a timer
 * @param ptr Pointer to the memory to free
 * @note This function is platform-dependent. It calls the platform-specific free function.
 *       On Windows, it is equivalent to free(). On other platforms, it may be implemented using other APIs.
 */
void simple_timer_free_port(void* ptr)
{
    // todo
    #ifdef _WIN32
    free(ptr);
    #else

    #endif
}
#endif

/**
 * @brief Insert a timer into the list sorted by deadline (earliest first)
 */
static void simple_timer_insert_sorted(simple_timer_t *timer)
{
    simple_timer_t **insert_pos = &g_timer_list;
    while (*insert_pos != NULL && (int32_t)((*insert_pos)->deadline - timer->deadline) <= 0) {
        insert_pos = &(*insert_pos)->next;
    }
    timer->next = *insert_pos;
    *insert_pos = timer;
}

#if SIMPLE_TIMER_USE_DYNCAMIC
/**
 * @brief Create a new timer
 * @return Pointer to the timer structure, or NULL if allocation failed
 */
simple_timer_t* simple_timer_create(void)
{
    simple_timer_t* timer = simple_timer_malloc_port(sizeof(simple_timer_t));
    if (timer == NULL) {
        return NULL;
    }
    memset(timer, 0, sizeof(simple_timer_t));
    timer->is_dynamic = 1; //dynamic timer
    return timer;
}
#endif

/**
 * @brief Add a timer to the timer list
 * @param timer Pointer to the timer structure, must be zero-initialized before calling
 * @param callback Callback function to be called when timer expires
 * @param interval Timer interval in ticks
 * @param user_data User data passed to callback function
 * @return true if successful, false if failed
 * @note Timer will be inserted in ascending order by deadline (earliest deadline first)
 * @warning The timer struct must be zero-initialized (e.g. memset or static storage) before calling this function.
 *          Otherwise, uninitialized fields may cause unexpected behavior.
 *          Use simple_timer_create() for dynamic allocation, which handles initialization automatically.
 */
bool simple_timer_add(simple_timer_t *timer, uint16_t interval,simple_timer_callback_t callback,void *user_data) 
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
    SIMPLE_TIMER_ASSERT(callback);
#endif

    if (interval == 0 || timer->callback != NULL) {
        return false;
    }

    timer->next = NULL;
    timer->callback = callback;
    timer->user_data = user_data;
    timer->interval = interval;
    timer->count = SIMPLE_TIMER_REPEAT_INFINITE; //default repeat count is infinite
    timer->deadline = simple_timer_get_tick_port() + interval;
    simple_timer_insert_sorted(timer);
    return true;
}

/**
 * @brief Remove a timer from the timer list
 * @param timer Pointer to the timer structure to be removed
 * @return true if successful, false if failed
 * @note Timer structure will be zeroed after removal
 */
bool simple_timer_remove(simple_timer_t *timer) 
{
    simple_timer_t **pos;
#if SIMPLE_TIMER_USE_DYNCAMIC
    bool is_dynamic;
#endif

#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif

    if (timer->callback == NULL) { // not added
        return false;
    }

    /* Unlink: must traverse to find predecessor in singly-linked list */
    pos = &g_timer_list;
    while (*pos != NULL && *pos != timer) {
        pos = &(*pos)->next;
    }
    if (*pos == NULL) {
        return false; /* timer not found in list */
    }
    *pos = timer->next;

#if SIMPLE_TIMER_USE_DYNCAMIC
    is_dynamic = timer->is_dynamic;
#endif
    memset(timer, 0, sizeof(simple_timer_t));

#if SIMPLE_TIMER_USE_DYNCAMIC
    if (is_dynamic) {
        simple_timer_free_port(timer);
    }
#endif
    return true;
}


/**
 * @brief Set the repeat count for a timer
 * @param timer Pointer to the timer structure
 * @param count Number of times to repeat (negative for infinite)
 * @return true if successful, false if failed
 */
bool simple_timer_set_repeat_count(simple_timer_t *timer, uint16_t count) 
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    if (count == 0 || count > SIMPLE_TIMER_REPEAT_INFINITE) {
        return false;
    }
    timer->count = count;
    return true;
}

/**
 * @brief Timer handler function, should be called periodically
 * @note List is sorted by deadline ascending. Only checks head: if head hasn't expired, the rest haven't either.
 * @warning Must be called frequently enough to not miss timer events.
 * @warning Do not call simple_timer_add/simple_timer_remove inside callback, it may corrupt the list.
 */
void simple_timer_handler(void) {
    simple_timer_t *timer;
    uint32_t current_tick;
#if SIMPLE_TIMER_USE_DYNCAMIC
    bool is_dynamic;
#endif

    current_tick = simple_timer_get_tick_port();
    while (g_timer_list != NULL && (int32_t)(current_tick - g_timer_list->deadline) >= 0) {

        /* Unlink the head (earliest deadline) */
        timer = g_timer_list;
        g_timer_list = timer->next;

        /* Execute callback */
        if (timer->callback) {
            timer->callback((const simple_timer_t*)timer, timer->user_data);
        }

        /* Check repeat count */
        if (timer->count != SIMPLE_TIMER_REPEAT_INFINITE) {
            timer->count--;
            if (timer->count == 0) {
                /* Timer expired, free if dynamic */
#if SIMPLE_TIMER_USE_DYNCAMIC
                is_dynamic = timer->is_dynamic;
#endif
                memset(timer, 0, sizeof(simple_timer_t));
#if SIMPLE_TIMER_USE_DYNCAMIC
                if (is_dynamic) {
                    simple_timer_free_port(timer);
                }
#endif
                continue;
            }
        }

        /* Auto-reload: update deadline and re-insert in sorted position */
        timer->deadline = simple_timer_get_tick_port() + timer->interval;
        simple_timer_insert_sorted(timer);
    }
}
