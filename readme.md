# Simple Timer

一个纯 C 实现的轻量级软件定时器库，适用于嵌入式和跨平台场景。

基于 [MultiTimer v2](https://github.com/MultiTimer/MultiTimer) 功能改进。原版内存占用极小，但有一些不完善的地方：

- **没有 AutoReload 和 RepeatCount 功能**：定时器触发一次即失效，不能自动重新启动，也不能指定重复次数，需要用户在回调里手动重新添加
- **tick 使用 64 位变量**：大部分单片机的 tick 都是 32 位的，稍微不注意就会导致隐患
- **没有考虑 tick 回绕**：很多判断直接默认时间线性增长，`currentTicks >= deadline` 在回绕后会失效
- **每次重启定时器先移除**：`multiTimerStart` 内部先调用 `removeTimer`，属于冗余操作

## 特性

- 支持**动态内存**和**静态内存**两种模式
- 链表按 **deadline（到期时刻）** 升序排列，`handler` 只需检查头部，未到期直接返回
- 支持AutoReload 和 RepeatCount 功能
- tick使用`uint32_t`，差值运算考虑回绕问题，设备可长期运行
- 支持**优先级管理**，高优先级定时器先处理
- 平台无关 — 用户自行实现 `get_tick`、`malloc`、`free` 三个端口函数


## 快速开始

### 动态分配模式

```c
#define SIMPLE_TIMER_USE_DYNAMIC 1  // 在 simple_timer.h 中开启

simple_timer_t *timer = simple_timer_create();
simple_timer_add(timer, 500, my_callback, NULL);
simple_timer_set_repeat_count(timer, 3);  // 触发 3 次后自动移除

// 周期调用
while (1) {
    simple_timer_handler();
}
```

### 静态分配模式

```c
#define SIMPLE_TIMER_USE_DYNAMIC 0  // 在 simple_timer.h 中关闭

static simple_timer_t timer = {0};  // 必须初始化为 0，否则会导致未定义行为！
simple_timer_add(&timer, 500, my_callback, NULL);

// 周期调用
while (1) {
    simple_timer_handler();
}
```

### 移植

用户需实现以下三个端口函数：

```c
uint32_t simple_timer_get_tick_port(void);        // 返回当前系统 tick（ms）
void*    simple_timer_malloc_port(uint32_t size);   // 动态分配（仅动态模式需要）
void     simple_timer_free_port(void* ptr);        // 释放内存（仅动态模式需要）
```

## API

| 函数 | 说明 |
|------|------|
| `simple_timer_create()` | 动态创建一个定时器，自动零初始化（仅动态模式） |
| `simple_timer_add()` | 将定时器加入链表，按 deadline 升序排列 |
| `simple_timer_remove()` | 从链表中移除定时器（动态模式自动释放内存） |
| `simple_timer_set_repeat_count()` | 设置重复触发次数 |
| `simple_timer_set_priority()` | 设置定时器优先级（已加入链表则立即重排生效） |
| `simple_timer_handler()` | 定时器处理函数，需周期调用 |

## 技术亮点

### 1. Deadline 排序 + Handler 提前返回

本库沿用了 MultiTimer v2 的核心思想，将定时器按 **deadline（绝对到期时刻）** 升序插入链表。因为头部永远是最早到期的定时器，`handler` 只需要检查头部：

```c
while (g_timer_list != NULL && (int32_t)(current_tick - g_timer_list->deadline) >= 0) {
    // 头部已到期，处理之
}
```

**如果头部未到期，后面的节点一定也未到期，while 循环直接退出**。这意味着每次调用 `handler` 最多只访问"已到期"的节点，不会遍历整个链表，算力开销极低。

定时器触发后自动重载：`deadline = current_tick + interval`，并重新插入链表正确位置。即使回调执行时间长，下次触发间隔仍然是 interval。

### 2. 优先级调度

当多个定时器的 **deadline 相同**时，链表按**优先级从高到低**排列，高优先级的定时器先被调度。

**优先级枚举：**

```c
typedef enum
{
    TIMER_PRIORITY_LOW = 0,    // 最低优先级（默认）
    TIMER_PRIORITY_MEDIUM,     // 中等优先级
    TIMER_PRIORITY_HIGH,       // 高优先级
    TIMER_PRIORITY_MAX,        // 最高优先级
} timer_priority_t;
```

**排序规则（双重排序）：**

| 比较依据 | 规则 |
|----------|------|
| deadline 不同 | deadline 早的（数值小）排前面 |
| deadline 相同 | 优先级高的排前面 |
| deadline 和优先级都相同 | 先插入的排前面（FIFO，稳定插入） |

**使用示例** — 先 `add` 再 `set_priority`，优先级变更**立即生效**（链表自动重排，无需等到下次触发）：

```c
static simple_timer_t timer_low;
static simple_timer_t timer_med;
static simple_timer_t timer_high;

/* 3 个相同 interval 的定时器，deadline 相同 */
simple_timer_add(&timer_med,  500, timer_callback, "MED");
simple_timer_add(&timer_low,  500, timer_callback, "LOW");
simple_timer_add(&timer_high, 500, timer_callback, "HIGH");

/* add 之后再设置优先级：立即重排链表，当次调度即生效 */
simple_timer_set_priority(&timer_low,  TIMER_PRIORITY_LOW);
simple_timer_set_priority(&timer_med,  TIMER_PRIORITY_MEDIUM);
simple_timer_set_priority(&timer_high, TIMER_PRIORITY_HIGH);

/* 之后每轮触发顺序固定为：HIGH -> MEDIUM -> LOW */
```

**实现原理** — `simple_timer_insert_sorted` 在按 deadline 排序的基础上，deadline 相同时比较优先级：

```c
deadline_diff = (int32_t)((*insert_pos)->deadline - timer->deadline);
if (deadline_diff < 0 ||
    (deadline_diff == 0 && (*insert_pos)->priority >= timer->priority)) {
    insert_pos = &(*insert_pos)->next;   // 继续向后找插入点
} else {
    break;                               // 找到插入点
}
```

由于链表始终保持排序，handler 只取头部调度，因此**同 deadline 的定时器中，优先级最高的必然在头部、最先执行**。

### 3. Tick 回环安全

32 位 tick 在 `0xFFFFFFFF` 后会回绕到 `0`（约 49.7 天）。如果直接比较 `current_tick > deadline`，回绕后永远不成立，定时器会"卡死"。

本库所有时间比较都使用 `uint32_t` 差值 + 有符号转换：

```c
// handler 到期判断
(int32_t)(current_tick - g_timer_list->deadline) >= 0

// 插入排序比较
(int32_t)((*insert_pos)->deadline - timer->deadline) < 0
```

利用无符号减法的自然回绕特性，将"时间先后"转换为"差值正负"：负数代表已有节点更早到期（排前面），正数代表更晚到期（排后面）。无需任何额外的溢出判断逻辑，设备可无限期运行。

### 4. 二级指针统一链表操作

本库在链表插入、删除两处使用了**二级指针**（pointer to pointer）技巧，避免了头节点的特殊判断。

**一级指针写法** — 需要分支处理头部和中间节点：

```c
// 插入操作：必须区分头部和中间
if (head == NULL || head->interval > new_timer->interval) {
    new_timer->next = head;     // 当前定时器的下一个节点为原先的头节点
    head = new_timer;           // 当前定时器为头节点
} else {
    node_t *curr = head;        // 临时缓存当前头节点
    while ((curr->next) != NULL && (curr->next)->interval <= new_timer->interval) {
        curr = (curr->next);
    }
    new_timer->next = (curr->next);
    curr->next = new_timer;
}
```

头部插入修改 `head`，中间插入修改 `curr->next`，这是**两个不同的变量**，必须分开处理。

**二级指针写法** — 本库实际代码：

```c
static void simple_timer_insert_sorted(simple_timer_t *timer)
{
    simple_timer_t **insert_pos = &g_timer_list;
    int32_t deadline_diff;
    while (*insert_pos != NULL) {
        deadline_diff = (int32_t)((*insert_pos)->deadline - timer->deadline);
        /* deadline 更早，或 deadline 相同但优先级不更低 → 继续向后找 */
        if (deadline_diff < 0 ||
            (deadline_diff == 0 && (*insert_pos)->priority >= timer->priority)) {
            insert_pos = &(*insert_pos)->next;
        } else {
            break;
        }
    }
    timer->next = *insert_pos;
    *insert_pos = timer;
}
```

`insert_pos` 是一个"指向指针的指针"，遍历过程中它的指向会变化。以插入 500ms 定时器为例：

```
初始链表（已有 1ms, 50ms, 1000ms 三个定时器）：

g_timer_list ──> ┌──────┐    ┌──────┐    ┌───────┐
                 │  1ms │───>│ 50ms │───>│ 1000ms│──> NULL
                 └──────┘    └──────┘    └───────┘

要插入的新定时器：  ┌──────┐
                   │ 500ms│
                   └──────┘

──────────────────────────────────────────────────────

遍历过程（insert_pos 逐步后移）：

Step 0:  insert_pos = &g_timer_list
         │
         ▼
g_timer_list ──> ┌──────┐    ┌──────┐    ┌───────┐
                 │  1ms │───>│ 50ms │───>│ 1000ms│──> NULL
                 └──────┘    └──────┘    └───────┘
                 *insert_pos = 1ms,  1 <= 500, 继续 →

Step 1:  insert_pos = &node(1ms)->next
                      │
                      ▼
g_timer_list ──> ┌──────┐    ┌──────┐    ┌───────┐
                 │  1ms │───>│ 50ms │───>│ 1000ms│──> NULL
                 └──────┘    └──────┘    └───────┘
                 *insert_pos = 50ms,  50 <= 500, 继续 →

Step 2:  insert_pos = &node(50ms)->next
                               │
                               ▼
g_timer_list ──> ┌──────┐    ┌──────┐    ┌───────┐
                 │  1ms │───>│ 50ms │───>│ 1000ms│──> NULL
                 └──────┘    └──────┘    └───────┘
                 *insert_pos = 1000ms,  1000 > 500, 停止！找到插入点

──────────────────────────────────────────────────────────────

执行插入（最后两行代码）：

  timer->next = *insert_pos;     // 500ms->next = 1000ms
  *insert_pos = timer;           // 50ms->next = 500ms

g_timer_list ──> ┌──────┐    ┌──────┐    ┌──────┐    ┌───────┐
                 │  1ms │───>│ 50ms │───>│ 500ms│───>│ 1000ms│──> NULL
                 └──────┘    └──────┘    └──────┘    └───────┘
                                           ▲
                                     新插入的节点
```

无论 `insert_pos` 指向的是 `g_timer_list` 还是某个节点的 `next`，`*insert_pos` 始终代表"当前应该修改的那个指针"。最终两行代码即可完成插入，**无需任何 `if` 分支**。

同样的技巧也用于 `simple_timer_remove` 的删除操作。

**对比总结：**

| 对比项 | 一级指针 | 二级指针 |
|--------|----------|----------|
| 头节点处理 | 需要单独的 `if` 分支 | 与中间节点统一处理 |
| 代码量 | 多，两种情况各写一遍 | 少，只有一套逻辑 |
| 出错概率 | 高，容易遗漏头部边界 | 低，无分支即无遗漏 |

### 5. 自动重载 + 重复计数

MultiTimer v2 的定时器触发后即从链表移除，需要用户在回调中手动重新 `start`。本库内置了自动重载和重复计数：

```c
/* 触发后 */
if (timer->count != SIMPLE_TIMER_REPEAT_INFINITE) {
    timer->count--;
    if (timer->count == 0) {
        /* 次数用完，释放并退出 */
        continue;
    }
}
/* 自动重载：更新 deadline 并重新插入链表正确位置 */
timer->deadline = simple_timer_get_tick_port() + timer->interval;
simple_timer_insert_sorted(timer);
```

- `count == INFINITE`：无限重复，每次触发后自动重载
- `count > 0`：有限次数，每次触发减 1，减到 0 自动释放

### 6. 动态/静态内存双模式

通过 `SIMPLE_TIMER_USE_DYNAMIC` 宏控制：

- **开启**：`simple_timer_create()` 分配定时器，`simple_timer_remove()` 或次数用完后自动释放
- **关闭**：用户提供静态结构体，库不做任何内存操作，所有动态相关代码被编译裁剪，零开销

适合资源受限的嵌入式环境。

### 7. Bit-field 压缩结构体

```c
struct simple_timer {
    struct simple_timer *next;
    simple_timer_callback_t callback;
    void *user_data;
    uint32_t deadline;
    uint16_t interval;
    uint16_t count     :13;  // 重复次数（最大 8191）
    uint16_t priority  :2;   // 优先级（0-3）
    uint16_t is_dynamic:1;   // 是否为动态分配
};
```

将 `count`、`priority`、`is_dynamic` 压缩到同一个 `uint16_t` 中，节省内存空间。

## 注意事项

- `simple_timer_handler()` 需周期调用，调用频率应高于最快定时器的 interval
- **不要**在回调函数中调用 `simple_timer_add()` 或 `simple_timer_remove()`，否则会破坏链表遍历
- 静态模式使用前必须将结构体零初始化：`static simple_timer_t timer = {0};`
- 嵌入式环境推荐使用 [lwmem](https://github.com/MaJerle/lwmem)、[tlsf](https://github.com/rmind/tlsf) 或 [umm_malloc](https://github.com/rhempel/umm_malloc) 替代标准 `malloc/free`

## License

MIT
