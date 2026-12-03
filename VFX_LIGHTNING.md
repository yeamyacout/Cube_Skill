# 敌人受击雷电特效

> **范围**：雷电方块命中敌人时挂在敌人身上的电弧特效（`NS_EnemyHit_Lightning` / `NS_EnemyHit_Lightning_2`）。
> **不包含**：冲刺路径闪电（`NS_Lightning_01b`）、飞行光环、吸收类特效。
> **状态**：网格体传递已接通（2026-12-01）；CPU Access 属资产侧设置，需美术逐只敌人开启。
> **关联文档**：`ELEMENT.md`（伤害管线）、`FIRE_CUBE.md`（火焰方块）。

---

## 1. 触发链路

```text
雷电方块 BeginPlay → 每 0.5s 定时器 → CheckNearbyEnemies（300cm 球形 Overlap）
  → ProcessEnemyHit → OnEnemyHitEffect
  → ApplyElementalDamage（雷伤）
  → SpawnEnemyHitEffects（挂特效）
```

| 环节 | 位置 |
| --- | --- |
| 扫描半径 / 间隔 / 回收时继续扫描 | `ACS_LightningCubeProjectile` 构造函数（0.5s、300cm、`bDetectEnemiesWhileReturning=true`） |
| 命中回调 | `ACS_LightningCubeProjectile::OnEnemyHitEffect` |
| 生成特效 | `ACS_LightningCubeProjectile::SpawnEnemyHitEffects` |
| 基类扫描 | `ACS_CubeProjectile::CheckNearbyEnemies` / `ProcessEnemyHit` |

默认特效由构造函数按路径 `/Game/VFX/NS_EnemyHit_Lightning` 兜底，蓝图 `BP_LightningCube` 的
`CS|LightningCube|FX|EnemyHit → Enemy Hit FX` 可以替换任意 Niagara 系统。

---

## 2. 三个特效槽

| 槽位字段 | 默认资产 | 用途 |
| --- | --- | --- |
| `EnemyHitFX` | `NS_EnemyHit_Lightning` | 命中敌人时挂在敌人身上的电弧 |
| `FlightAuraFX` | `NS_Absorption_Yellow` | 飞行期间跟随方块的光环 |
| `TeleportPathFX` | `NS_Lightning_01b` | 冲刺路径闪电，沿路径按间距批量生成 |

三个槽位都在 `BP_LightningCube` 的类默认值面板里，分组 `CS|LightningCube|FX`。
**兜底加载保留**：把字段置空仍会按默认路径加载，想彻底关掉需要指向一个空系统。

---

## 3. 网格体怎么传进特效

`NS_EnemyHit_Lightning_2` 用 `Sample Skeletal Mesh` 模块采样敌人身体，数据接口绑定在用户参数
`User.Skeletal Mesh` 上。**一旦数据接口绑定了用户参数，没人赋值它就不会回退到"附加父组件"**，
采不到任何三角形。

`SpawnEnemyHitEffects` 的做法：

1. 确认系统里真的存在该用户参数（遍历 `UNiagaraSystem::GetExposedParameters()`）；
2. 把敌人的 `SkeletalMeshComponent` 写进去（`Comp->SetVariableObject`）。

| 项 | 说明 |
| --- | --- |
| 参数名 | 默认 `User.Skeletal Mesh`，字段 `EnemyHitFXMeshParam` 可改 |
| 传什么 | `EnemyChar->GetMesh()`，即当前被打的那只敌人的网格组件 |
| 为什么不传资源 | 数据接口只认 `SkeletalMeshComponent` / `SkeletalMeshActor` / `Actor`，传 `USkeletalMesh` 会打 warning 且采不到 |
| 没这个参数时 | 自动跳过，老特效（`NS_EnemyHit_Lightning`）不受影响 |

因为是每次命中传当前敌人，换怪（火怪 / 自然怪 / Whisper / Boss）不需要额外配置。

---

## 4. 必须开 Allow CPU Access（踩过的坑）

### 现象

电弧全部堆在敌人脚底，不贴身体。日志里成串：

```text
Skeletal Mesh Data Interface is trying to use triangle sampling function 'RandomTriangle',
but either no CPU access is set on the mesh or the data is invalid.
```

### 原因

引擎只认骨骼网格 **每个 LOD** 上的 `bAllowCPUAccess`：

- `Engine/Plugins/FX/Niagara/Source/Niagara/Private/NiagaraDataInterfaceSkeletalMesh.cpp:2039`
  检查 `SkinnedMesh->GetLODInfo(CachedLODIdx)->bAllowCPUAccess`；
- 为 false 时三角面/顶点采样函数被直接解绑（同文件 2671 / 2684）。

采样返回无效数据 → 粒子位置全为 0 → 全部塌在网格组件原点。角色网格组件原点在脚底，
再叠上代码里 `EnemyHitFXOffset.Z += 胶囊半高 × 0.5` 的偏移，看起来就是堆在小腿/脚的位置。

### 修法

1. 内容浏览器选中敌人骨骼网格 → **Asset Details → LOD Settings**；
2. **每一个 LOD** 都勾 `Allow CPU Access`（宁多勿少，见下面的 LOD 陷阱）；
3. 保存资产，重跑 PIE。

### LOD 陷阱

数据接口的 `WholeMeshLOD` 默认是 **-1**，取的是**最低质量 LOD**，不是 LOD 0。
只勾 LOD 0 很可能继续报同样的警告。两种解法任选：

- 所有 LOD 都勾 `Allow CPU Access`；
- 或者把数据接口上的 `WholeMeshLOD` 显式设成 `0`。

### 代价

开 CPU Access 会让该网格多一份 CPU 侧数据（内存 + 构建时间）。只给需要的敌人开。
如果某只怪内存吃紧，可以改走骨骼/插槽采样（`Sample Skeleton` 一类），它不依赖 CPU 数据，
但电弧只能围着骨骼分布，贴身形会差一些。

---

## 5. 代码侧兜底

`SpawnEnemyHitEffects` 在生成特效前会检查敌人骨骼网格：

- 所有 LOD 都没开 `Allow CPU Access` → 打一条 `LogCSLightningFX` 警告，点名具体网格资产，
  并且**同一个网格只警告一次**，不会每 0.5s 刷屏。

排查顺序建议：

1. 先看有没有这条 `[雷电] ... 没开 Allow CPU Access` 警告 → 有就是资产没勾；
2. 没有警告但仍不贴身体 → 检查 Niagara 编辑器里 `Sample Skeletal Mesh` 的
   绑定是否被改成了"直接指定资源"，以及 `WholeMeshLOD`、采样模式；
3. 特效完全不出现 → 确认 `BP_LightningCube` 的 `Enemy Hit FX` 没被清空（清空会走兜底旧特效）。

---

## 6. 相关代码

| 文件 | 职责 |
| --- | --- |
| `Source/Cube_Skill/Private/Projectile/CS_LightningCubeProjectile.cpp` | 命中扫描、特效生成、网格体传递、CPU Access 预检 |
| `Source/Cube_Skill/Public/Projectile/CS_LightningCubeProjectile.h` | 三个特效槽 + `EnemyHitFXMeshParam` |
| `Content/Projectile/BP_LightningCube.uasset` | 蓝图默认值面板，日常调参入口 |

---

## 7. 待办

- [ ] 火怪 / 自然怪 / Whisper / Boss 的骨骼网格逐个开启 `Allow CPU Access` 并保存
- [ ] 开完在 PIE 里确认日志不再出现 `no CPU access` 警告，电弧贴身体
- [ ] 观察开启后的包体与内存变化，必要时改为骨骼采样方案
