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
simple_timer_t *timer = simple_timer_create();
simple_timer_add(timer, 500, my_callback, NULL);
simple_timer_set_repeat_count(timer, 3);  // 触发 3 次后自动停止（内存由 simple_timer_delete() 释放）

// 周期调用
while (1) {
    simple_timer_handler();
}
```

### 静态分配模式

```c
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
| `simple_timer_delete()` | 释放动态定时器内存，**必须与 `create()` 配对使用**（仅动态模式） |
| `simple_timer_add()` | 将定时器加入链表，按 deadline 升序排列 |
| `simple_timer_remove()` | 将定时器移出链表并清零（不释放内存），之后可重新 `add()` |
| `simple_timer_set_repeat_count()` | 设置重复触发次数 |
| `simple_timer_get_repeat_count()` | 获取当前重复次数 |
| `simple_timer_set_auto_free()` | 设置次数用尽后是否自动释放内存（**仅限动态定时器**，静态/栈上定时器禁止，默认 false） |
| `simple_timer_get_auto_free()` | 获取 auto_free 标志 |
| `simple_timer_set_priority()` | 设置定时器优先级（已加入链表则立即重排生效） |
| `simple_timer_get_priority()` | 获取当前优先级 |
| `simple_timer_set_interval()` | 设置定时器间隔（运行中立即生效，重新计算到期时间） |
| `simple_timer_get_interval()` | 获取当前间隔 |
| `simple_timer_is_active()` | 查询定时器是否在运行（active 标志，add 置 1、remove/次数用尽置 0） |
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

### 2. 自动重载 + 重复计数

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
- `count > 0`：有限次数，每次触发减 1，减到 0 时**摘除节点但保留内存**，由用户之后调用 `simple_timer_delete()` 统一释放（避免悬垂指针）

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

### 4. 动态/静态内存双模式

同时支持两种用法，由用户自行选择：

- **动态**：`simple_timer_create()` / `simple_timer_delete()` 配对管理内存，`add()` / `remove()` 只操作链表
- **静态**：用户提供静态/栈上结构体（必须零初始化），只使用 `add()` / `remove()`，不调用 `create()` / `delete()`

适合资源受限的嵌入式环境。

### 5. auto_free：到期自动释放内存

**用途**：动态定时器（`create()` 创建）在**重复次数用尽后自动释放内存**，等价于隐式调用 `delete()`。适合一次性定时器（如超时、延时后自毁），**无需保存全局指针、无需手动释放**——定时器可以在函数内局部创建，用完自毁。

**用法**：

```c
/* 一次性定时器：触发 1 次后自动释放，无需保存指针 */
void start_timeout(void)
{
    simple_timer_t *t = simple_timer_create();   /* 局部创建 */
    simple_timer_add(t, 500, my_callback, NULL);
    simple_timer_set_repeat_count(t, 1);          /* 只触发 1 次 */
    simple_timer_set_auto_free(t, true);          /* 次数用尽后自动释放 */
    /* 之后无需任何管理，也不用 delete */
}
```

**与手动管理的对比**：

| | `auto_free = true` | `auto_free = false`（默认） |
|---|---|---|
| 次数用尽后 | 自动释放内存 | 只摘除节点，内存保留 |
| 指针管理 | 无需保存、无需 delete | 需用户调用 `delete()` 释放 |
| 释放后指针 | 立即失效，不得再用 | 仍可重新 `add()` 复用 |

**注意事项**：
- ⚠️ **仅限 `create()` 创建的动态定时器**。静态/栈上定时器**禁止**设置 `auto_free = true`——次数用尽时库会对它调用 `free()`（等价于对非 malloc 指针调用 `free()`），导致崩溃
- 释放后该指针立即失效，**不得再使用**（包括再次 `add()` / `delete()` / 查询状态）
- 回调参数 `timer` 仅在释放前有效，回调内访问是安全的

### 6. 回调函数中可安全调用 API

handler 在调用回调前，会先把当前定时器从链表摘除，因此**回调中调用库 API 是安全的**：

**可调用**（除动态内存 API 外）——无论作用于**当前定时器**还是**其他定时器**均安全：

| API | 作用对象 | 说明 |
|-----|---------|------|
| `simple_timer_add()` | 自身或其他 | 添加定时器：添加自身会被拒绝（但不应有这种用法），其他定时器正常添加 |
| `simple_timer_remove()` | 自身或其他 | 移除定时器：移除自身（active 防护，安全停止）或移除其他定时器 |
| `simple_timer_set_repeat_count()` | 自身或其他 | 调整剩余次数：改自身立即影响本次触发后的计次；改其他定时器同样安全 |
| `simple_timer_set_priority()` | 自身或其他 | 调整优先级：改自身下次重排生效；改其他立即重排生效 |
| `simple_timer_set_interval()` | 自身或其他 | 动态调速：改自身下次周期用新间隔；改其他立即生效 |


**不可调用**：动态内存 API `simple_timer_create()` / `simple_timer_delete()`。内存管理不属于调度逻辑，回调中不应创建/销毁定时器——尤其对**当前正在回调的定时器**调用 `delete()`，会在 handler 后续访问该定时器时造成 use-after-free 崩溃。

**防止重复插入的优雅保护**：`set_priority()` / `set_interval()` 内部采用"摘除 → 重排插入"实现立即生效。当在回调中修改**当前定时器**时，它已被 handler 摘除，`unlink` 必然失败，重排插入分支不会执行——当前定时器只会由 handler 重载时插入**一次**；当修改**其他在链表中的定时器**时，`unlink` 成功，也是"先摘后插"，链表始终保持一份节点。两种情况下都不会出现重复插入。

**例外约束**：回调中**不要对当前定时器执行"先 `remove()` 再 `add()`"的组合操作**。`remove()` 会清除 `active` 标志，使随后的 `add()` 通过检查并把定时器插回链表，而 handler 返回后重载时又会把它**再插入一次**，导致链表中出现重复节点、重复触发。若想"重启当前定时器"，请改用 `simple_timer_set_interval()`（下次周期自动按新间隔运行）。

**使用 API 而非直接访问字段**：虽然回调参数是非 const 指针，但**不要直接读取或修改定时器的内部字段**（如 `timer->interval`、`timer->count`、`timer->priority`）。内部字段是库的实现细节，应统一通过 `simple_timer_set_*()` / `simple_timer_get_*()` 接口访问：

- **修改**：`set_repeat_count()` / `set_priority()` / `set_interval()`（含参数校验，且 `set_priority()` / `set_interval()` 会触发链表重排）
- **读取**：`get_repeat_count()` / `get_priority()` / `get_interval()` / `is_active()`

这样做的好处：库能正确维护内部状态（如重排链表、校验参数），用户代码不依赖结构体布局，未来库升级时兼容性更好。回调参数 `timer` 主要用于调用上述 API 或作为 user_data 的关联标识。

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

同样的技巧也用于 `simple_timer_remove` 的删除操作。

**对比总结：**

| 对比项 | 一级指针 | 二级指针 |
|--------|----------|----------|
| 头节点处理 | 需要单独的 `if` 分支 | 与中间节点统一处理 |
| 代码量 | 多，两种情况各写一遍 | 少，只有一套逻辑 |
| 出错概率 | 高，容易遗漏头部边界 | 低，无分支即无遗漏 |

### 9. Bit-field 压缩结构体

```c
struct simple_timer {
    struct simple_timer *next;
    simple_timer_callback_t callback;
    void *user_data;
    uint32_t deadline;
    uint16_t interval;
    uint16_t count     :12;   // 重复次数（最大 4095）
    uint16_t priority  :2;    // 优先级（0-3）
    uint16_t active    :1;    // 是否在运行（add 置 1，remove/次数用尽置 0）
    uint16_t auto_free :1;    // 次数用尽后是否自动释放内存
};
```

将 `count`、`priority`、`active`、`auto_free` 压缩到同一个 `uint16_t` 中，节省内存空间。

## 注意事项

- `simple_timer_handler()` 需周期调用，调用频率应高于最快定时器的 interval
- **回调函数中**：除动态内存 API（`create()` / `delete()`）外，其余 API 均可安全调用，且有防重复插入保护
- 静态模式使用前必须将结构体零初始化：`static simple_timer_t timer = {0};`
- **动态模式**：内存由 `simple_timer_create()` / `simple_timer_delete()` **成对管理**。`delete()` 只可用于 `create()` 创建的定时器，切勿传给静态/栈上定时器（等价于对非 malloc 指针调用 `free()`）；count 用尽的定时器只被摘除、不自动释放，需用户调用 `delete()` 释放，否则内存泄漏；释放后指针失效，不要再使用
- 嵌入式环境推荐使用 [lwmem](https://github.com/MaJerle/lwmem)、[tlsf](https://github.com/rmind/tlsf) 或 [umm_malloc](https://github.com/rhempel/umm_malloc) 替代标准 `malloc/free`

## License

MIT
