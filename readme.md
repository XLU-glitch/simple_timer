# Simple Timer

一个纯 C 实现的轻量级软件定时器库，适用于嵌入式和跨平台场景。

基于 [MultiTimer v2](https://github.com/MultiTimer/MultiTimer) 功能改进。原版内存占用极小，但有一些不完善的地方：

- **没有 AutoReload 和 RepeatCount 功能**：定时器触发一次即失效，不能自动重新启动，也不能指定重复次数，需要用户在回调里手动重新添加
- **tick 使用 64 位变量**：大部分单片机的 tick 都是换算成 32 位的，稍微不注意就会导致隐患
- **没有考虑 tick 回绕**：很多判断直接默认时间线性增长，`currentTicks >= deadline` 在回绕后会失效
- **每次重启定时器先移除**：`multiTimerStart` 内部先调用 `removeTimer`，属于冗余操作

## 特性

- 定时器统一由 `simple_timer_create()` 动态创建，内置**定长内存池**：相比通用分配器更简单、更快、**碎片可控**，RAM 开销仅 `块 × 数量 + 4 字节`
- `simple_timer_t` 为**不透明类型**，用户只能持有指针，无法定义实体或直接访问字段
- 链表按 **deadline（到期时刻）** 升序排列，`handler` 只需检查头部，未到期直接返回
- 支持AutoReload 和 RepeatCount 功能
- tick使用`uint32_t`，差值运算考虑回绕问题，设备可长期运行
- 支持**优先级管理**，高优先级定时器先处理
- 支持**零间隔定时器（interval = 0）**：在 handler 中高频连续触发，可替代裸机 `while(1)` 里的轮询逻辑
- 平台无关 — 用户实现 `get_tick` 端口；内存分配可选用内置池或自备分配器

## 快速开始

```c

void timer_callback(simple_timer_t *timer)
{
    printf("%s fired\n", (const char *)simple_timer_get_user_data(timer));
}

void test_basic_timer(void)
{
    simple_timer_t* t1 = simple_timer_create();
    if (t1 == NULL) {
        return;
    }

    simple_timer_set_interval(t1, 500);
    simple_timer_set_callback(t1, timer_callback);
    simple_timer_set_repeat_count(t1, SIMPLE_TIMER_REPEAT_INFINITE);
    simple_timer_set_user_data(t1, "T1(500ms,  inf)");
    simple_timer_start(t1);
}

int main()
{
    test_basic_timer();
    while (1) {
        simple_timer_handler();
    }
}

```
### 移植

用户**必须**实现 tick 端口函数：

```c
uint32_t simple_timer_get_tick_port(void);   // 返回当前系统 tick（ms）
```

内存分配由 `SIMPLE_TIMER_USE_MEM_POOL` 选择：

| 宏值 | 分配来源 | 用户需要做什么 |
|------|----------|----------------|
| `1`（默认） | 库内定长内存池（位图管理，容量 `SIMPLE_TIMER_MAX_QUANTITY`，上限 32） | 无需实现 `malloc/free` 端口 |
| `0` | 用户自备分配器 | 实现下面两个端口函数 |

```c
void* simple_timer_malloc_port(uint32_t size);   // 仅 USE_MEM_POOL=0 时需要
void  simple_timer_free_port(void* ptr);         // 仅 USE_MEM_POOL=0 时需要
```

内存池模式不需要任何初始化调用：位图是静态零初始化的，链接完成即处于"全部空闲"状态。

## 配置宏

| 宏 | 默认 | 说明 |
|---|---|---|
| `SIMPLE_TIMER_USE_ASSERT` | `0` | 参数断言，置 1 时非法参数会进入 `simple_timer_assert_port()` |
| `SIMPLE_TIMER_USE_MEM_POOL` | `1` | `1` 使用库内内存池，`0` 使用用户分配器 |
| `SIMPLE_TIMER_USE_USER_DATA` | `1` | `1` 保留 `user_data` 字段与 set/get 接口；`0` 时**结构体中不再有该字段**，`set_user_data()` / `get_user_data()` 不可用 |
| `SIMPLE_TIMER_USE_SELF_LOOP` | `1` | `1` = `handler()` 内部自带 `while(1)`、永不返回；`0` = 每次调用只处理一轮，由调用方在外面循环调用 |
| `SIMPLE_TIMER_MAX_QUANTITY` | `X` | 内存池容量，范围 1~32 |

## API

| 函数 | 说明 |
|------|------|
| `simple_timer_create()` | 从内存池（或用户分配器）创建一个定时器，自动零初始化，失败返回 NULL |
| `simple_timer_delete()` | 释放定时器内存，**必须与 `create()` 配对使用** |
| `simple_timer_start()` | **启动**定时器：要求已配置 interval 与 callback、且当前未运行；只负责启动，不修改任何配置 |
| `simple_timer_stop()` | **停止**定时器（解链 + 清 active 标志），**保留全部配置**，之后可直接再 `start()` |
| `simple_timer_set_repeat_count()` | 设置重复触发次数 |
| `simple_timer_get_repeat_count()` | 获取当前重复次数 |
| `simple_timer_set_auto_free()` | 设置次数用尽后是否自动释放内存（**仅限动态定时器**，静态/栈上定时器禁止，默认 false） |
| `simple_timer_get_auto_free()` | 获取 auto_free 标志 |
| `simple_timer_set_priority()` | 设置定时器优先级（运行中修改，下次触发重载时生效） |
| `simple_timer_get_priority()` | 获取当前优先级 |
| `simple_timer_set_interval()` | 设置定时器间隔（运行中修改，下个周期生效，当前周期不变；`0` = 零等待模式，见技术亮点 10） |
| `simple_timer_get_interval()` | 获取当前间隔 |
| `simple_timer_set_callback()` | 设置回调函数（传 NULL 会被拒绝） |
| `simple_timer_set_user_data()` | 设置定时器上下文（回调内通过 `get_user_data(timer)` 获取；`start()` 不会重置；需 `SIMPLE_TIMER_USE_USER_DATA = 1`） |
| `simple_timer_get_user_data()` | 获取当前上下文（需 `SIMPLE_TIMER_USE_USER_DATA = 1`） |
| `simple_timer_get_active()` | 查询定时器是否在运行（active 标志，start 置 1、stop/次数用尽置 0） |
| `simple_timer_handler()` | 定时器处理函数，需周期调用；`SIMPLE_TIMER_USE_SELF_LOOP = 1` 时内部自带 `while(1)`、永不返回 |

## 技术亮点

### 1. Deadline 排序 + Handler 提前返回

本库沿用了 MultiTimer v2 的核心思想，将定时器按 **deadline（绝对到期时刻）** 升序插入链表。因为头部永远是最早到期的定时器，`handler` 只需要检查头部：

```c
while (g_timer_list != NULL && (int32_t)(current_tick - g_timer_list->deadline) >= 0) {
    // 头部已到期，处理之
}
```

**如果头部未到期，后面的节点一定也未到期，while 循环直接退出**。这意味着每次调用 `handler` 最多只访问"已到期"的节点，不会遍历整个链表，算力开销极低。

### 2. 自动重载 + 重复计数

MultiTimer v2 的定时器触发后即从链表移除，需要用户在回调中手动重新 `start`。本库内置了自动重载和重复计数：

```c

/* 自动重载：更新 deadline 并重新插入链表正确位置 */
timer->deadline = simple_timer_get_tick_port() + timer->interval;
simple_timer_insert_sorted(timer);
```

- `count == INFINITE`：无限重复，每次触发后自动重载
- `count > 0`：有限次数，每次触发减 1，减到 0 时**摘除节点但保留内存**

### 3. 优先级调度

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

**排序规则：**

| 比较依据 | 规则 |
|----------|------|
| deadline 不同 | deadline 早的（数值小）排前面 |
| deadline 相同 | 优先级高的排前面 |
| deadline 和优先级都相同 | 先插入的排前面（FIFO，稳定插入） |

**使用示例** — 优先级在 `start()` 之前设置，首次入链即按优先级排好序：

```c
simple_timer_t *timer_low  = simple_timer_create();
simple_timer_t *timer_med  = simple_timer_create();
simple_timer_t *timer_high = simple_timer_create();

/* 3 个相同 interval 的定时器，deadline 相同 */
simple_timer_set_interval(timer_med,  500);
simple_timer_set_interval(timer_low,  500);
simple_timer_set_interval(timer_high, 500);
simple_timer_set_callback(timer_med,  timer_callback);
simple_timer_set_callback(timer_low,  timer_callback);
simple_timer_set_callback(timer_high, timer_callback);
simple_timer_set_priority(timer_low,  TIMER_PRIORITY_LOW);
simple_timer_set_priority(timer_med,  TIMER_PRIORITY_MEDIUM);
simple_timer_set_priority(timer_high, TIMER_PRIORITY_HIGH);
simple_timer_start(timer_med);
simple_timer_start(timer_low);
simple_timer_start(timer_high);

/* 之后每轮触发顺序固定为：HIGH -> MEDIUM -> LOW */
```

由于链表始终保持排序，handler 只取头部调度，因此**同 deadline 的定时器中，优先级最高的必然在头部、最先执行**。

### 4. 内存池：比通用分配器更简单、更快、更省

本库的定时器大小完全一致（都是 `simple_timer_t`），这种场景不需要通用内存分配器——**定长块池**才是最优解。对比 `malloc/free`（或 lwmem / tlsf / umm_malloc 这类通用算法）有以下优势：

| 对比项 | 通用分配器 | 本库定长块池 |
|---|---|---|
| 分配耗时 | 查找合适空闲块、可能切分、更新空闲链表/树，O(log n) 甚至更差 | 扫位图找第一个 0 位，最坏 32 次位运算 |
| 释放耗时 | 合并相邻空闲块、回写链表/树 | 清一位 |
| 碎片 | 长期运行会产生外部碎片，分配时间不可预测 | **碎片可控**：块等大、不切分、不合并 |
| RAM 开销 | 每块额外的块头/空闲链表指针（数十字节起） | 全部块 + **4 字节位图**，没有逐块元数据 |
| 确定性 | 依赖历史分配模式，最坏情况不可控 | 执行路径固定 |

### 5. auto_free：到期自动释放内存

**用途**：定时器（`create()` 创建）在**重复次数用尽后自动释放内存**，等价于隐式调用 `delete()`。适合一次性定时器（如超时、延时后自毁），**无需保存全局指针、无需手动释放**——定时器可以在函数内局部创建，用完自毁。

**用法**：

```c
/* 一次性定时器：触发 1 次后自动释放，无需保存指针 */
void start_timeout(void)
{
    simple_timer_t *t = simple_timer_create();   /* 局部创建 */
    simple_timer_set_interval(t, 500);
    simple_timer_set_callback(t, my_callback);
    simple_timer_set_repeat_count(t, 1);          /* 只触发 1 次 */
    simple_timer_set_auto_free(t, true);          /* 次数用尽后自动释放 */
    simple_timer_start(t);    
    /* 之后无需任何管理，也不用 delete */
}
```

**与手动管理的对比**：

| | `auto_free = true` | `auto_free = false`（默认） |
|---|---|---|
| 次数用尽后 | 自动释放内存，指针立即失效 | 只从链表中摘除节点，内存仍然占用 |
| 指针管理 | 无需持有指针，自动`delete()` | 用户需要在生命周期内持有指针，手动 `delete()`  |

### 6. 回调函数中可安全调用 API

handler 在调用回调前，会先把当前定时器从链表摘除，因此**回调中调用库 API 是安全的**：

**可调用**——无论作用于**当前定时器**还是**其他定时器**均安全：

**`delete(self)` 为什么安全**：handler 用一个静态指针记录"正在执行回调的定时器"，`delete()` 发现删的是它时，只做 `stop()` 并置位一个 `bool`，真正的 `free` 推迟到回调返回、handler 处理完该节点之后。

**`start(self)` 为什么安全**：`start()` 会检查是否start的是自身，如果是拒绝调用。

### 7. Tick 回环安全

32 位 tick 在 `0xFFFFFFFF` 后会回绕到 `0`（约 49.7 天）。如果直接比较 `current_tick > deadline`，回绕后永远不成立，定时器会"卡死"。

本库所有时间比较都使用 `uint32_t` 差值 + 有符号转换：

```c
// handler 到期判断
(int32_t)(current_tick - g_timer_list->deadline) >= 0

// 插入排序比较
(int32_t)((*insert_pos)->deadline - timer->deadline) < 0
```

利用无符号减法的自然回绕特性，将"时间先后"转换为"差值正负"：负数代表已有节点更早到期（排前面），正数代表更晚到期（排后面）。无需任何额外的溢出判断逻辑，设备可无限期运行。

### 8. 二级指针统一链表操作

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

同样的技巧也用于 `simple_timer_stop` 的删除操作。

**对比总结：**

| 对比项 | 一级指针 | 二级指针 |
|--------|----------|----------|
| 头节点处理 | 需要单独的 `if` 分支 | 与中间节点统一处理 |
| 代码量 | 多，两种情况各写一遍 | 少，只有一套逻辑 |
| 出错概率 | 高，容易遗漏头部边界 | 低，无分支即无遗漏 |

### 9. 不透明指针

结构体定义放在 `simple_timer.c` 内部，头文件只保留前置声明，因此 `simple_timer_t` 是**不透明类型**：用户只能持有 `simple_timer_t*`指针，无法定义实体，也无法通过指针直接访问内部字段，只能通过 API 操作。

### 10. 零间隔定时器（interval == 0）：替代裸机 while(1)

`simple_timer_set_interval(timer, 0)` 会进入**零等待模式**：每次重装的 `deadline` 就是当前 tick，因此 `simple_timer_handler()` 会在一次调用内让它连续反复触发，直到 tick 前进才返回；下一次 handler 调用又立刻命中它。利用这个特性，可以把原先写在裸机 `while(1)` 里的轮询代码整体迁移到 0ms 定时器的回调中，`while(1)` 里只保留 `simple_timer_handler()`。

**改造前** — 业务代码和定时器处理混在 `while(1)` 里：

```c
int main(void)
{
    board_init();
    while (1)
    {
        key_scan();
        led_task();
        simple_timer_handler();
    }
}
```

**改造后** — `while(1)` 只留 `simple_timer_handler()`，其余内容迁入 0ms 定时器回调：

```c
static void poll_callback(simple_timer_t *timer)
{
    key_scan();
    led_task();
}

int main(void)
{
    simple_timer_t *poll;

    board_init();
    poll = simple_timer_create();
    simple_timer_set_interval(poll, 0);        /* 0 = 零等待模式：尽量高频地连续触发 */
    simple_timer_set_callback(poll, poll_callback);
    simple_timer_start(poll);

    while (1)
    {
        simple_timer_handler();                /* 原来的轮询逻辑都已迁到 poll_callback 中 */
    }
}
```

当 `SIMPLE_TIMER_USE_SELF_LOOP = 1` 时，`simple_timer_handler()` 内部自带 `while(1)` 永不返回，`main` 里只需调用一次：

```c
int main(void)
{
    board_init();
    /* 创建并启动零等待定时器 ... */

    simple_timer_handler();                    /* 内部 while(1)，永不返回 */
}
```

**行为说明**：

- 回调会在一个 tick 周期内被连续调用，handler 直到 tick 前进才返回，CPU 占用高是预期效果，等价于裸机 `while(1)` 一直调用该函数。
- 不会饿死其他定时器：已到期的按 deadline 顺序先触发；空转期间到期的会延迟到下一个 tick 边界（下一次 handler 调度）触发，最多晚约 1 个 tick。
- 可以在回调里 `stop()` / `delete()` 自己或把 interval 改成非 0，从而退出零等待、恢复普通周期定时器。
- 不要在 tick 被屏蔽的场景（如关闭 tick 中断的 ISR）里调用 handler，否则 tick 无法前进，零等待定时器会一直空转。

## 注意事项

- **实时性**：由 `simple_timer_handler()` 调用频率决定，调用频率应高于最快定时器的 interval，裸机一般直接while(1)调用；0 间隔（零等待）定时器不依赖调用频率，见技术亮点 10
- **内存管理**：由 `simple_timer_create()` / `simple_timer_delete()` 管理。count 用尽的定时器只被摘除、不自动释放，需用户调用 `delete()` 释放或设置 `auto_free` 为 1 自动释放，否则池会被占满；释放后指针失效，不要再使用
- **定时器最大数量**：定时器创建的数量不能超过 `SIMPLE_TIMER_MAX_QUANTITY`（仅内存池模式生效）
- 自备分配器时（`SIMPLE_TIMER_USE_MEM_POOL = 0`），推荐使用 [lwmem](https://github.com/MaJerle/lwmem)、[tlsf](https://github.com/rmind/tlsf) 或 [umm_malloc](https://github.com/rhempel/umm_malloc) 替代标准 `malloc/free`

## License

MIT
