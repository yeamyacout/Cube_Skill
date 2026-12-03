# 属性系统与统一伤害管线

> **范围**：火焰 / 雷电 / 自然三种属性方块的伤害结算统一、敌人身上的属性挂载与两两反应。
> **不包含**：玩家侧属性效果、方块运动与碰撞手感的重新设计、UI。
> **状态**：方案定稿（2026-12-01），代码待实现；实施阶段见第 10 节。
> **关联文档**：`FIRE_CUBE.md`（火焰方块本体）、`CUBE_ROTATION.md`（面组与旋转）。

---

## 0. 术语

| 术语 | 含义 |
| --- | --- |
| 元素 | 参与反应的标签：火 `CSTags.Cube.Fire`、自然 `CSTags.Cube.Nature`、雷 `CSTags.Cube.Lightning` |
| 状态 | 挂在敌人身上的运行时条目：元素、毒、减速、灼烧、导电 |
| 反应 | 新元素命中时与敌人已有元素组合触发的效果 |
| 统一伤害管线 | `ACS_CubeProjectile::ApplyElementalDamage`，所有元素伤害的唯一结算入口 |
| 载荷 | 元素挂载时附带的额外状态（自然 → 毒 + 减速） |
| 层数 | 同元素重复命中的叠加计数，上限 3 |
| 保险丝 | 爆炸连锁深度上限，默认 99，只防死递归，不当作玩法限制 |

---

## 1. 需求来源与已确认决策

需求来自两张思维导图 + 群聊结论，2026-12-01 逐项确认：

| # | 决策项 | 结果 |
| --- | --- | --- |
| 1 | 技术路线 | 自定义 `UCS_ElementComponent` + DataAsset，不接 GAS |
| 2 | 合并范围 | 只统一结算入口；火舌 / 单球 / 双球等判定形态保留各子类 |
| 3 | 刷新语义 | 同元素只刷新时长，**不叠层**（叠层 = 0） |
| 4 | 反应消耗 | 消耗参与反应的属性（整条，含全部层数） |
| 5 | 雷 | 不可挂载，只作触发源；代码不做特判，用 `bAttachable = false` 表达 |
| 6 | 爆炸连锁 | 爆炸伤害记为雷属性，天然连锁；深度上限 99 |
| 7 | 伤害归属 | `DamageCauser` = 玩家角色，`EventInstigator` = 玩家控制器；元素标签单独传递 |
| 8 | 方块参数 | 保持现值，在各自构造函数里显式化，不擅自改手感 |
| 9 | 导电范围 | 整条自然轨迹上的敌人 |
| 10 | 爆炸目标 | 只伤敌人，不伤玩家 |
| 11 | 灼烧时长 | 沿用自然毒的持续时间（运行时读毒的定义） |
| 12 | 玩家侧 | 本期不做，组件保持通用（以后直接挂到玩家身上即可） |

> 思维导图里的“爆炸 / 灼烧 / 导电”是**反应**；“火 / 雷 / 自然”是**元素**；毒、减速是自然元素的**载荷**。

---

## 2. 总体结构

```text
火焰火舌 / 雷检测球 / 自然双球 / 轨迹组
        │  只回答：打到谁、什么元素、多少伤害（伤害来源 = 玩家）
        ▼
ACS_CubeProjectile::ApplyElementalDamage(FCSElementHitContext)
        ├─ 1. TakeDamage：Causer=玩家角色，Instigator=玩家控制器
        │      （元素标签不写入引擎的 DamageType）
        ├─ 2. UCS_ElementComponent::ReceiveHit(Tag, 上下文)
        │      ├─ 可挂载 → 挂载 / 刷新 / 叠层（自然附带毒 + 减速）
        │      ├─ 按反应表匹配 → 消耗参与属性 + 执行结果
        │      └─ 广播 OnStatusChanged
        └─ 3. 广播 OnElementHit（表现层挂特效）
```

职责边界：

| 模块 | 负责 | 不负责 |
| --- | --- | --- |
| 方块子类 | 判定形态、元素标签、伤害数值 | 属性存储、反应结算 |
| 统一管线 | 结算伤害、转发属性命中、广播 | 判定、去重（留在检测层） |
| `UCS_ElementComponent` | 属性存续、刷新、层数、反应匹配、DoT / 减速 / 僵直执行 | 谁触发、表现 |
| 表现层（蓝图） | 属性标记特效、爆炸 / 导电表现、音效 | 判定与数值 |

---

## 3. 统一伤害管线

### 3.1 上下文

```cpp
struct FCSElementHitContext
{
    ACS_EnemyCharacter* Target;
    float Damage;
    FGameplayTag ElementTag;           // 火 / 雷 / 自然

    AActor* DamageSource;              // 火舌 / 方块 / 轨迹组（表现与日志用）
    APawn* InstigatorPawn;             // 玩家角色 → DamageCauser
    AController* InstigatorController; // 玩家控制器 → EventInstigator

    bool bApplyPayload = true;         // 轨迹挂自然时传 false，不附带毒 / 减速
    int32 ChainDepth = 0;              // 爆炸连锁深度
};
```

### 3.2 处理顺序

1. 调用 `TakeDamage(Damage, FDamageEvent(), InstigatorController, InstigatorPawn)`，**只掉血**。
2. 交给 `UCS_ElementComponent::ReceiveHit`：
   - 定义可挂载 → 挂载或刷新（层数 +1，时长回满，同时刷新载荷）；
   - 按反应表顺序匹配“新元素 + 已有元素”，命中一条即执行并消耗；
   - 广播 `OnStatusChanged`。
3. 方块广播 `OnElementHit(Target, Tag, Damage)`，表现层自行挂特效。
4. 不做“命中回收”等飞行逻辑，那仍归基类。

> 先挂载再查反应：这样“火打自然”和“自然打火”走同一顺序。反应消耗会把刚挂上的元素一并移除，不需要区分先后。

### 3.3 去重

去重留在**检测层**，管线本身不拦：

- 基类方形检测：`AlreadyHitEnemies`（一次发射同一敌人只命中一次，`bAllowRepeatEnemyHit` 可放开）；
- 火舌：每条火舌自己的 `HitTargets`（按间隔重复结算，属于设计要求）；
- 轨迹：`TrailGroup` 的 `TriggeredBy`（同一颗方块只触发一次整条轨迹）；
- 爆炸：本次爆炸内的 `TSet` 去重。

### 3.4 伤害归属

| 场景 | DamageCauser | EventInstigator | 元素 Tag |
| --- | --- | --- | --- |
| 火舌命中 | 玩家角色 | 玩家控制器 | `CSTags.Cube.Fire` |
| 雷检测 / 瞬移路径 | 玩家角色 | 玩家控制器 | `CSTags.Cube.Lightning` |
| 自然命中 | 玩家角色 | 玩家控制器 | `CSTags.Cube.Nature` |
| 毒 / 灼烧每跳 | 状态里存的来源玩家 | 状态里存的控制器 | 对应状态 |
| 爆炸（含连锁） | 玩家角色 | 玩家控制器 | `CSTags.Cube.Lightning` |

这样 `OnDeath(DamageCauser)` 直接拿到玩家，后续“击杀敌人获取能力”不用再补归因。

### 3.5 爆炸展开

- **触发**：雷命中，且目标身上有火。
- **执行**：以目标为圆心 `ExplosionRadius`（默认 400cm）做球体 Overlap，只取 `ACS_EnemyCharacter`，去重后逐个 `ApplyElementalDamage(Lightning, ExplosionDamage, ChainDepth + 1)`。
- **连锁**：被炸敌人若带火，会再次满足“雷 + 火”，继续爆炸；属性被消耗，所以同一敌人不会无限自炸。
- **保险丝**：`ChainDepth >= 99` 后不再触发新爆炸。
- **展开方式**：组件内用待处理队列 + `bChainRunning` 标记迭代处理，避免 99 层递归。
- **玩家**：不参与爆炸结算。

---

## 4. 属性模型

### 4.1 Tag 树

| Tag | 类型 | 可挂载 | 参与反应 |
| --- | --- | --- | --- |
| `CSTags.Cube.Fire` | 元素 | 是 | 是 |
| `CSTags.Cube.Nature` | 元素 | 是 | 是 |
| `CSTags.Cube.Lightning` | 元素 | **否** | 是（仅触发） |
| `CSTags.Status.Poison` | 周期伤害 | — | 否 |
| `CSTags.Status.Slow` | 减速 | — | 否 |
| `CSTags.Status.Burn` | 周期伤害 | — | 否 |
| `CSTags.Status.Conduct` | 僵直 | — | 否 |

新增的 `Status.*` 写进 `Config/DefaultGameplayTags.ini`。

### 4.2 状态定义 `UCS_StatusDataAsset`

| 字段 | 说明 |
| --- | --- |
| `StatusTag` | 对应 Tag |
| `Kind` | `Element` / `PeriodicDamage` / `SpeedModifier` / `Stun` |
| `bAttachable` | 雷 = false；false 时只触发反应，不进入容器 |
| `Duration` | 持续时间（秒） |
| `MaxStacks` | 层数上限（元素 3） |
| `DamagePerTick` | 每跳伤害（DoT 用） |
| `TickInterval` | 跳伤间隔（DoT 用） |
| `DamagePerStack` | 每层额外伤害（默认 +50% 基础值） |
| `SlowRatio` | 减速比例（0~1） |
| `OnApplyStatuses` | 挂载时附带的状态：自然 → 毒 + 减速 |
| `MarkFX` | 挂在敌人身上的标记特效（可选） |

### 4.3 反应规则 `FCSReactionRule`

| 字段 | 说明 |
| --- | --- |
| `IncomingTag` | 新来的元素（雷 / 火 / 自然） |
| `RequiredTag` | 敌人身上必须已有的元素 |
| `Kind` | `Explosion` / `ApplyStatus` |
| `ResultStatusTag` | 结果状态（`Burn` / `Conduct`；爆炸为空） |
| `bConsumeIncoming` / `bConsumeRequired` | 消耗标记（默认都 true） |
| `Radius` / `Damage` | 爆炸参数 |

### 4.4 组件接口 `UCS_ElementComponent`

| 函数 | 说明 |
| --- | --- |
| `ReceiveHit(const FCSElementHitContext&)` | 统一入口：匹配反应 → 可挂载则挂载 / 刷新 |
| `ApplyStatus(Tag, 来源, 层数)` | 直接挂状态（轨迹挂“仅反应自然”用） |
| `HasStatus(Tag)` / `GetStacks(Tag)` / `GetStatusTags()` | 查询 |
| `OnStatusChanged` | 多播委托（添加 / 刷新 / 移除），表现层挂特效用 |

### 4.5 运行时状态

```cpp
struct FCSActiveStatus
{
    UCS_StatusDataAsset* Def;
    float RemainingTime;
    int32 Stacks;
    float TickAccum;
    TWeakObjectPtr<AActor> SourceActor;      // 玩家角色，DoT 归因
    TWeakObjectPtr<AController> SourceCtrl;  // 玩家控制器
};
```

只有 `Active.Num() > 0` 时才开启组件 Tick，全部到期立即关闭。

---

## 5. 行为规则

### 5.1 挂载 / 刷新 / 层数

- 同元素重复命中：层数 +1（上限 3），剩余时长回满，同时刷新载荷（毒 / 减速）。
- 层数只影响“该元素参与反应时的强度”（目前仅灼烧伤害：`基础 × (1 + 0.5 × (层数 - 1))`）。
- 状态到期自动移除并广播 `OnStatusChanged`。

### 5.2 元素互斥（为什么最多一条反应）

敌人身上同一时刻**最多只有一个元素**：第二个不同元素命中时必然匹配到反应规则，执行后双方都被消耗。因此：

- 一次命中至多触发一条反应，代码“命中第一条即执行并返回”；
- 仍加一条防御性 Warning：若匹配到多条，说明数据配置有问题（正常玩法不会出现）。

### 5.3 三条反应

| 反应 | 条件 | 消耗 | 结果 |
| --- | --- | --- | --- |
| 爆炸 | 雷命中 + 目标有火 | 火（整条） | 半径 400cm 内敌人受 25 点雷属性伤害；可继续连锁 |
| 导电 | 雷命中 + 目标有自然 | 自然（整条） | 施加 `Status.Conduct`：僵直 2s |
| 灼烧 | 火 + 自然（不限先后） | 火 + 自然 | 施加 `Status.Burn`：DoT，时长沿用毒 |

### 5.4 载荷

- 自然挂载时附带：毒（25 总伤 / 3s / 0.5s 一跳）+ 减速（50% / 3s）。
- 轨迹触发的自然传 `bApplyPayload = false`，只用于反应判定，不带毒 / 减速。

### 5.5 轨迹导电

```text
雷方块碰到自然轨迹点
  → TrailMark 转发给 TrailGroup
  → TrailGroup 对轨迹上每个敌人 ApplyStatus(Nature, 仅反应)
  → 同一个敌人再走 ApplyElementalDamage(Lightning, 30)
  → 命中“雷 + 自然”规则 → 导电
```

轨迹仍会变紫、仍打 30 点雷伤，和现有表现一致。

### 5.6 状态执行

| 状态 | 执行方式 |
| --- | --- |
| 周期伤害（毒 / 灼烧） | 组件 Tick 每 `TickInterval` 对目标 `ApplyDamage`，Causer = 状态里存的玩家 |
| 减速 | 记录基准 `MaxWalkSpeed`，设为 `基准 × (1 - SlowRatio)`，到期恢复；同 Tag 只保留一份，重复命中刷新 |
| 僵直 | 停 AI（`StopLogic`）、`SetIgnoreMoveInput(true)`、关转向；恢复时与击飞互相检查：`bIsKnockedBack || bIsStunned` 都不成立才恢复 |

---

## 6. 各方块参数显式化

现状是「一部分显式、一部分靠继承」。接入管线后，火焰方块的基类检测会变成“飞过就挂火”，必须显式关掉。计划：

1. 三类方块在构造函数里把下表全部显式赋值（数值保持现值）。
2. 基类新增 `bEnableBaseEnemyDetection`（默认 true；火焰设 false）。
3. 基类新增 `MaxFlightTime`（0 = 不限），把“飞行时间”和“飞行距离”拆开，蓝图可配。

| 参数 | 初始方块 | 火焰 | 雷电 | 自然 |
| --- | --- | --- | --- | --- |
| `bEnableCollisionDetection` | true | true | **false** | true |
| `bEnablePhysicsOnImpact` | true | **false** | **false** | true |
| `bEnableEnemyKnockback` | true | **false** | **false** | true |
| `bEnableBaseEnemyDetection` | true | **false**（靠火舌） | true | true |
| `InitialSpeed` | 2000 | 2000 | 2000 | 2000 |
| `GravityScale` | 0 | 0 | 0 | 0 |
| `MaxTravelDistanceMeters` | 35 | 35 | 35 | 35 |
| `MaxFlightTime` | 0 | 0 | 0 | 0 |

> 数值只做“显式化”，不改变现有手感；要调在蓝图层调。

---

## 7. 代码关系

### 7.1 新增

| 文件 | 职责 |
| --- | --- |
| `Source/Cube_Skill/Public/Status/CS_StatusTypes.h` | `FCSStatusDef` / `FCSReactionRule` / `FCSElementHitContext` / 枚举 |
| `Source/Cube_Skill/Public/Status/CS_StatusDataAsset.h` | 状态定义资产 |
| `Source/Cube_Skill/Public/Status/CS_StatusSetDataAsset.h` | 状态全集 + 反应表 |
| `Source/Cube_Skill/Public/Components/CS_ElementComponent.h` | 属性容器组件 |
| `Source/Cube_Skill/Private/Components/CS_ElementComponent.cpp` | 挂载 / 刷新 / 反应 / DoT / 减速 / 僵直 |

### 7.2 修改

| 文件 | 改动 |
| --- | --- |
| `Source/Cube_Skill/Public/Projectile/CS_CubeProjectile.h` / `Private/Projectile/CS_CubeProjectile.cpp` | 新增统一管线、`OnElementHit`、`bEnableBaseEnemyDetection`、`MaxFlightTime` |
| `CS_FireCubeProjectile.cpp` | 火舌命中改走管线；删除 `ApplyFireAttribute` 日志桩 |
| `CS_FlameTongue.cpp` | 不再自行 `TakeDamage`，只检测并上报 |
| `CS_LightningCubeProjectile.cpp` | 检测 / 瞬移路径伤害改走管线 |
| `CS_NatureCubeProjectile.cpp` | 删除毒 Timer 与直接改速，改为自然载荷 |
| `CS_TrailGroup.cpp` | 雷触发轨迹时挂“仅反应自然”，走统一雷伤 |
| `CS_TrailSlowField.cpp` | 改为施加减速状态 |
| `CS_EnemyCharacter.h/.cpp` | 挂 `UCS_ElementComponent`；新增 `ApplyStun / EndStun` |
| `Config/DefaultGameplayTags.ini` | 新增 `CSTags.Status.*` |

---

## 8. 参数默认值

| 状态 | 时长 | 层数 | 数值 | 备注 |
| --- | --- | --- | --- | --- |
| 火元素 | 10s | 3 | — | 无周期伤害 |
| 自然元素 | 10s | 3 | — | 附带毒 + 减速 |
| 毒 | 3s | 1 | 总伤 25，0.5s 一跳 | 沿用现有 |
| 减速 | 3s | 1 | 速度 ×0.5 | 沿用现有 |
| 灼烧 | 读毒的定义 | = 消耗的火层数 | 总伤 30，0.5s 一跳 | 每层 +50% |
| 导电 | 2s | 1 | — | 停 AI / 禁移动输入 / 禁转向 |
| 爆炸 | — | — | 半径 400，伤害 25 | 连锁上限 99 |

全部通过 DataAsset / `UPROPERTY` 暴露，蓝图可调。

---

## 9. 验收与测试用例

| # | 操作 | 预期 |
| --- | --- | --- |
| 1 | 火方块烧到敌人 | 敌人挂上火属性，10s 后消失 |
| 2 | 火方块打已带自然的敌人 | 触发灼烧，火 / 自然被消耗，毒 / 减速保留 |
| 3 | 雷方块扫到带火的敌人 | 爆炸：半径内敌人各吃 25 雷伤；带火的会继续连锁 |
| 4 | 雷方块扫到带自然的敌人 | 导电：僵直 2s，期间不寻路、不转身 |
| 5 | 自然方块留轨迹，雷方块碰轨迹 | 轨迹变紫，轨迹上的敌人全部僵直 |
| 6 | 同元素连续命中 3 次 | 层数封顶 3，时长持续刷新，灼烧伤害按层数提升 |
| 7 | 任意伤害击杀敌人 | `OnDeath` 的 `DamageCauser` 是玩家角色 |
| 8 | 玩家站在爆炸范围里 | 不掉血 |
| 9 | 击飞与僵直同时出现 | 两者各自到期，AI 不会被提前恢复 |
| 10 | 编译 | `Result: Succeeded` |

---

## 10. 实施阶段

1. **统一管线**：基类入口 + 三个子类接入，行为与伤害数字保持不变；编译 + PIE 对比。
2. **属性容器**：组件 + DataAsset + Tag，敌人挂组件，验证挂载 / 刷新 / 到期 / 层数。
3. **三条反应**：灼烧、爆炸（含连锁）、导电；轨迹接入。
4. **清理与文档**：删除旧的毒 / 减速实现，更新 `FIRE_CUBE.md`，调参。

每阶段结束要求：编译 `Result: Succeeded` + 对应测试用例通过，再进入下一阶段。

---

## 11. 风险与依赖

- **火舌不再自行结算**：伤害归属从“火舌 Actor”变为“玩家角色”，表现层若按 Causer 判断来源需要改用 `Instigator`。预期收益是击杀归因统一。
- **火焰基类检测**：接入前是空实现，接入后若忘记关 `bEnableBaseEnemyDetection`，会变成“飞过就挂火”，所以这条开关必须显式设置。
- **自然减速迁移**：绿雾减速场与自然命中减速现在各改一次 `MaxWalkSpeed`，迁移后统一成同一个 `Status.Slow`，多来源只保留一份（刷新），旧的 `FEnemySlowState` 可以删除。
- **爆炸连锁**：99 层保险丝几乎等于不设限，多火敌人场景下可能一帧内造成大量伤害；调参时优先看 `ExplosionRadius` 与 `ExplosionDamage`。
- **网络复制**：组件与状态均为本地实现，若以后要联机，需要补复制或改为 GAS。
- **玩家侧**：本期未做，`UCS_ElementComponent` 不依赖敌人类型，后续挂到玩家即可；玩家效果需要另行设计。
- **文档漂移**：`FIRE_CUBE.md` 里旧的 `ApplyFireAttribute` / `AttributeDuration` 描述已按本文件更新。

---

## 12. 与 main 的合并记录（2026-12-03）

主线在 `c6a4e63` 之后多了 5 个提交，其中 `81f6e72`（雷+自然连招、减速收敛到敌人）与本系统是同一份工作。合并策略：**保留本文件描述的状态层，吸收主线的表现与内容**。

### 12.1 冲突处理

| 文件 | 处理 | 说明 |
| --- | --- | --- |
| `CS_EnemyCharacter.h/.cpp` | 用本分支 | 删除 `NatureMarkRemaining` / `bIsSlowed` / `ApplySlowEffect` / `ApplyNatureMark` 等字段与方法，状态统一进组件；保留 `ApplyStun` 的击飞锁定实现，新增 `EndStun` 供组件调用 |
| `CS_NatureCubeProjectile.h/.cpp` | 本分支 + 主子类内容 | 保留侧向喷毒（`SpawnSideSpray` / `UpdateSideSprayTransforms`）与瘴气样条；删除 `ApplyPoison` / `ApplySlow` / `AttachMarkEffect` / `ApplyTrailSlow` / `HandOffTrailToSlowField` |
| `CS_TrailGroup.cpp` | 本分支 + 主子类内容 | 轨迹减速改调 `ElementComponent->ApplyStatus(Slow)`；激活后僵直改挂 `Conduct` 状态，避免直接 `ApplyStun` 后没人解锁 |
| `CS_TrailSlowField.*` | 删除 | 减速已由状态组件统一，保留会成为第二个改速度的源头 |
| `CS_LightningCubeProjectile.*` | 本分支 + 主子类内容 | 保留样条冲刺路径；删除 `ApplyStunIfNatureMarked`，雷+自然改由反应表处理 |
| `BP_NatureCube` / `BP_LightningCube` | 取 main 版本 | 二进制无法合并；主线的特效接线更新，本系统参数在 C++ 有默认值 |

### 12.2 合并后的行为差异

- 轨迹僵直与方块命中僵直都走 `Status.Conduct`，时长分别由 `TrailStunDuration` 与状态表默认值决定（`ApplyStatus` 的 `DurationOverride`）。
- 轨迹减速倍率取自 `DA_CS_StatusSet` 的 `Slow` 定义，`ACS_TrailGroup::TrailSlowRatio` 仅保留给蓝图兼容，不再参与计算。
- 敌人的自然标记不再单独存在：自然属性挂上后由 `Status.Nature` 表达，雷命中时按反应表消耗并转成导电。

### 12.3 合并后仍需验证

1. 编辑器里打开 `BP_NatureCube` / `BP_LightningCube`，确认没有因为删除 `StunDuration`、`Poison*` 等属性而出现蓝图编译错误。
2. `DA_CS_StatusSet` 由本分支带入（main 上原本没有）；若资产被误删，重新执行 `CS_CreateStatusSet`，组件在资产为空时也会退回内置默认值。
3. 轨迹样条与两侧喷毒依赖 `_SplineVFX`、`___FlameThrowerDragonBreath` 两个新资源包，首次打开项目需要等资源导入完成。

