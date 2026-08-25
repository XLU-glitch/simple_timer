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
    return 0; // clear warning
    #endif
}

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
    return NULL; // clear warning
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
    ptr = NULL; // clear warning
    #endif
}

/**
 * @brief 将定时器按 deadline（到期时刻）升序插入链表
 * @note  当 deadline 相同时，优先级高的定时器排在前面。
 *        当 deadline 和优先级都相同时，保持先插入的在前（FIFO，稳定插入）。
 */
static void simple_timer_insert_sorted(simple_timer_t *timer)
{
    simple_timer_t **insert_pos = &g_timer_list;   /* 二级指针，指向"要修改的 next 字段"的地址 */
    int32_t deadline_diff;
    while (*insert_pos != NULL) {
        /* 无符号减法求时间差值，转有符号后：负数=已有节点更早到期，正数=更晚，0=相同 */
        deadline_diff = (int32_t)((*insert_pos)->deadline - timer->deadline);
        if (deadline_diff < 0 || (deadline_diff == 0 && (*insert_pos)->priority >= timer->priority)) {
            /* 已有节点更早到期；或到期相同但优先级不更低（>=）→ 它应排在新节点前面，继续向后找 */
            insert_pos = &(*insert_pos)->next;
        } else {
            /* 已有节点更晚到期；或到期相同但优先级更低 → 此处即为插入点，停止 */
            break;
        }
    }
    timer->next = *insert_pos;   /* 新节点挂到插入点（原节点）前面 */
    *insert_pos = timer;         /* 插入点指向新节点 */
}

/**
 * @brief Unlink a timer from the list WITHOUT modifying its content
 * @param timer Timer to unlink
 * @return true if found and unlinked, false if not in the list
 */
static bool simple_timer_unlink(simple_timer_t *timer)
{
    simple_timer_t **pos = &g_timer_list;
    while (*pos != NULL && *pos != timer) {
        pos = &(*pos)->next;
    }
    if (*pos == NULL) {
        return false; /* timer not found in list */
    }
    *pos = timer->next;
    timer->next = NULL;
    return true;
}

/**
 * @brief Add a timer to the timer list
 * @param timer Pointer to the timer structure, must be zero-initialized before calling , and must be non-null
 * @param callback Callback function to be called when timer expires, must be non-null
 * @param interval Timer interval in ticks, must be non-zero
 * @param user_data User data passed to callback function, can be NULL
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

    if (interval == 0 || timer->active) {
        return false;
    }

    timer->next = NULL;
    timer->callback = callback;
    timer->user_data = user_data;
    timer->interval = interval;
    timer->count = SIMPLE_TIMER_REPEAT_INFINITE;        // default repeat count is infinite
    timer->priority = TIMER_PRIORITY_LOW;               // default priority is low
    timer->active = true;                               // mark as running
    timer->auto_free = false;                           // default auto_free is false
    timer->deadline = simple_timer_get_tick_port() + interval;
    simple_timer_insert_sorted(timer);
    return true;
}

/**
 * @brief Remove a timer from the list (unlink + zero the struct), does NOT free memory
 * @param timer Pointer to the timer structure to be removed , must be non-null
 * @note The timer struct is zeroed, so it can be re-added later.
 *       For dynamic timers, use simple_timer_delete() to release the memory.
 */
void simple_timer_remove(simple_timer_t *timer) 
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif

    /* Unlink from the list (ignored if the timer was already unlinked by the handler) */
    simple_timer_unlink(timer);
    memset(timer, 0, sizeof(simple_timer_t));
}

/**
 * @brief Set the repeat count for a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @param count Number of times to repeat (negative for infinite), must be non-zero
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
 * @brief Get the repeat count of a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @return Current repeat count
 */
uint16_t simple_timer_get_repeat_count(const simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    return timer->count;
}


/**
 * @brief Set the priority for a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @param priority Priority level (0-3)
 * @return true if successful, false if failed
 * @note If the timer is already in the list, it is re-inserted immediately
 *       so the new priority takes effect right away (no need to wait for reload).
 */
bool simple_timer_set_priority(simple_timer_t *timer,timer_priority_t priority)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    if (priority > TIMER_PRIORITY_MAX) {
        return false;
    }
    if (timer->priority == priority) {
        return true;
    }
    timer->priority = priority;
    /* Already in the list: re-insert to apply the new ordering immediately */
    if (timer->active && simple_timer_unlink(timer)) {
        simple_timer_insert_sorted(timer);
    }
    return true;
}

/**
 * @brief Get the priority of a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @return Current priority
 */
timer_priority_t simple_timer_get_priority(const simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif    
    return (timer_priority_t)timer->priority;
}

/**
 * @brief Set the interval for a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @param interval New interval in ticks, must be non-zero 
 * @return true if successful, false if failed
 * @note If the timer is running (active), it takes effect immediately:
 *       the deadline is recomputed from the current tick and the timer is re-inserted.
 *       If not running, it just updates the interval, effective on next add().
 */
bool simple_timer_set_interval(simple_timer_t *timer, uint16_t interval)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    if (interval == 0) {
        return false;
    }
    
    if (timer->interval == interval) {
        return true;
    }
    timer->interval = interval;
    /* Running: re-compute deadline and re-insert to apply the new interval immediately */
    if (timer->active && simple_timer_unlink(timer)) {
        timer->deadline = simple_timer_get_tick_port() + interval;
        simple_timer_insert_sorted(timer);
    }
    return true;
}

/**
 * @brief Get the interval of a timer
 * @param timer Pointer to the timer structure
 * @return Current interval in ticks
 */
uint16_t simple_timer_get_interval(const simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif    
    return timer->interval;
}

/**
 * @brief Check if a timer is active (running in the list)
 * @param timer Pointer to the timer structure
 * @return true if the timer is active, false otherwise
 * @note Uses the active flag: set by add(), cleared by remove()
 *       or by the handler when the repeat count is exhausted.
 */
bool simple_timer_is_active(simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    return timer->active;
}

/**
 * @brief Create a new timer (must be paired with simple_timer_delete)
 * @return Pointer to the timer structure, or NULL if allocation failed
 */
simple_timer_t* simple_timer_create(void)
{
    simple_timer_t* timer = (simple_timer_t*)simple_timer_malloc_port(sizeof(simple_timer_t));
    if (timer == NULL) {
        return NULL;
    }
    memset(timer, 0, sizeof(simple_timer_t));
    return timer;
}

/**
 * @brief Delete a dynamic timer (paired with simple_timer_create)
 * @param timer Pointer to the timer to delete
 * @note MUST be called on a timer created by simple_timer_create(). Do NOT pass
 *       static/stack timers here, otherwise it frees invalid memory (same rule as free()).
 *       Unlinks it from the list first (if present) to avoid dangling pointers in the list,
 *       then frees the memory. The pointer becomes invalid after this call.
 * @warning NEVER call this on the timer that is currently executing its callback:
 *          the handler still accesses that timer afterwards, causing use-after-free (crash).
 *          To stop the current timer inside its callback, use simple_timer_remove() (safe) instead.
 */
void simple_timer_delete(simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    simple_timer_remove(timer);
    simple_timer_free_port(timer);
}

/**
 * @brief Set the auto_free flag for a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @param  auto_free Automatically free memory when the number of repetitions is exhausted
 * @warning ONLY for timers created by simple_timer_create() (dynamic memory).
 *          NEVER set auto_free = true on a static/stack-allocated timer:
 *          when the count is exhausted, the library calls simple_timer_free_port()
 *          on it, which frees invalid memory (same as free() on a non-malloc pointer) -> crash.
 */
void simple_timer_set_auto_free(simple_timer_t *timer,bool auto_free)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    timer->auto_free = auto_free;
}

/**
 * @brief Get the auto_free flag of a timer
 * @param timer Pointer to the timer structure , must be non-null
 * @return Whether the memory will be automatically freed when the number of repetitions is exhausted
 */
bool simple_timer_get_auto_free(simple_timer_t *timer)
{
#if SIMPLE_TIMER_USE_ASSERT
    SIMPLE_TIMER_ASSERT(timer);
#endif
    return timer->auto_free;
}

/**
 * @brief Timer handler function, should be called periodically
 * @note List is sorted by deadline ascending. Only checks head: if head hasn't expired, the rest haven't either.
 * @warning Must be called frequently enough to not miss timer events.
 * @warning In the callback: modifying the current timer's count/priority/interval, adding other timers,
 *          or removing/deleting OTHER timers is safe. Do NOT call simple_timer_delete() on the CURRENT
 *          timer (it frees memory while the handler still accesses it -> use-after-free crash).
 *          simple_timer_remove() on the current timer is guarded by the active flag (harmless skip).
 */
void simple_timer_handler(void) 
{
    simple_timer_t *timer;
    uint32_t current_tick;

    current_tick = simple_timer_get_tick_port();
    while (g_timer_list != NULL && (int32_t)(current_tick - g_timer_list->deadline) >= 0) {

        /* Unlink the head (earliest deadline) */
        timer = g_timer_list;
        g_timer_list = timer->next;

        /* Execute callback */
        if (timer->callback) {
            timer->callback(timer, timer->user_data);
        }

        /* 防御：回调中若对"自己"调用了 simple_timer_remove()，结构体已被 memset 清零（active=0）。
           此时跳过后续处理，防止已清零的节点被重新插入链表造成异常 */
        if (!timer->active) {
            continue;
        }

        /* Check repeat count */
        if (timer->count != SIMPLE_TIMER_REPEAT_INFINITE) {
            timer->count--;
            if (timer->count == 0) {
                /* 次数用尽：节点已摘除（上方已更新 g_timer_list）。
                   若开启 auto_free，则自动释放动态内存（用户需保证该 timer 由 create() 创建，
                   且此后不再使用该指针，等价于隐式调用 delete()）；
                   否则清除 active 标记为"已停止"，内存由用户之后调用 delete() 统一释放 */
                if (timer->auto_free) {
                    simple_timer_free_port(timer);
                } else {
                    timer->active = false;
                }
                continue;
            }
        }

        /* Auto-reload: update deadline and re-insert in sorted position */
        timer->deadline = simple_timer_get_tick_port() + timer->interval;
        simple_timer_insert_sorted(timer);
    }
}


