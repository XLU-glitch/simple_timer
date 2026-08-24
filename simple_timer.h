#ifndef SIMPLE_TIMER_H
#define SIMPLE_TIMER_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef true
#define true 1
#endif

#ifndef false
#define false 0
#endif

#ifndef NULL
#define NULL ((void*)0)
#endif

#define SIMPLE_TIMER_USE_ASSERT         0 // 断言  

#define SIMPLE_TIMER_REPEAT_COUNT_MAX (0x1fff)
#define SIMPLE_TIMER_REPEAT_INFINITE SIMPLE_TIMER_REPEAT_COUNT_MAX

typedef enum
{
    TIMER_PRIORITY_LOW = 0,         // 最低优先级
    TIMER_PRIORITY_MEDIUM,          // 中等优先级
    TIMER_PRIORITY_HIGH,            // 高优先级
    TIMER_PRIORITY_MAX,             // 最高优先级
}timer_priority_t;

typedef struct simple_timer simple_timer_t;
typedef void (*simple_timer_callback_t)(simple_timer_t *timer, void *user_data);

struct simple_timer {
    struct simple_timer *next;
    simple_timer_callback_t callback;
    void *user_data;
    uint32_t deadline;
    uint16_t interval;
    uint16_t count     :13;   // 重复次数（最大 8191）
    uint16_t priority  :2;    // 优先级（0-3）
    uint16_t active    :1;    // 是否在运行（add 置 1，remove/次数用尽置 0）
};

void simple_timer_assert_port(const char* file,uint32_t line);
#define SIMPLE_TIMER_ASSERT(expr) do{if(!(expr)) simple_timer_assert_port(__FILE__,__LINE__);}while(0)

bool simple_timer_add(simple_timer_t *timer, uint16_t interval,simple_timer_callback_t callback,void *user_data);
bool simple_timer_remove(simple_timer_t *timer);

bool simple_timer_set_repeat_count(simple_timer_t *timer, uint16_t count);
bool simple_timer_set_priority(simple_timer_t *timer, timer_priority_t priority);
bool simple_timer_set_interval(simple_timer_t *timer, uint16_t interval);

uint16_t simple_timer_get_repeat_count(const simple_timer_t *timer);
timer_priority_t simple_timer_get_priority(const simple_timer_t *timer);
uint16_t simple_timer_get_interval(const simple_timer_t *timer);

bool simple_timer_is_active(simple_timer_t *timer);
void simple_timer_handler(void);

simple_timer_t* simple_timer_create(void);
void simple_timer_delete(simple_timer_t *timer);

#ifdef __cplusplus
}
#endif

#endif // SIMPLE_TIMER_H
