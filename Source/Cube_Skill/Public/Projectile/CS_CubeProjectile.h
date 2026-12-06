// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Status/CS_StatusTypes.h"
#include "CS_CubeProjectile.generated.h"

class UStaticMeshComponent;
class USphereComponent;
class UProjectileMovementComponent;
class UNiagaraComponent;
class ACS_EnemyCharacter;

/** 状态变化事件 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FCSOnProjectileStateChanged);

/** 元素命中事件（表现层挂属性 / 爆炸 / 导电特效） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCSOnElementHit,
	ACS_EnemyCharacter*, Target, FGameplayTag, ElementTag, float, Damage);

/** 方块状态 */
UENUM(BlueprintType)
enum class ECSProjectileState : uint8
{
	Flying      UMETA(DisplayName = "飞行中"),
	Blocked     UMETA(DisplayName = "已碰撞等待回收"),
	Returning   UMETA(DisplayName = "收回中"),
	Recalled    UMETA(DisplayName = "已回收")
};

/**
 * ACS_CubeProjectile - 立方体投掷物
 *
 * 飞行：ProjectileMovementComponent 直线推进，无重力。
 * 撞敌：球形 Overlap 主动检测（不依赖物理碰撞，远近都能命中），
 *       持续把敌人向后方推 5 米，0.5 秒后回收。
 * 撞物：转为真刚体，弹开 + 翻滚 + 落地滚动，0.5 秒后回收。
 * 回收：Homing 追踪玩家，穿过地形飞回，250cm 内销毁。
 */
UCLASS()
class CUBE_SKILL_API ACS_CubeProjectile : public AActor
{
	GENERATED_BODY()

public:
	ACS_CubeProjectile();

	/** 生成并发射 */
	UFUNCTION(BlueprintCallable, Category = "CS|Projectile",
		meta = (WorldContext = "WorldContextObject", AdvancedDisplay = "InOwner,InInstigator,ProjectileClass"))
	static ACS_CubeProjectile* SpawnAndLaunch(
		UObject* WorldContextObject,
		const FTransform& SpawnTransform,
		const FVector& Direction,
		AActor* InOwner = nullptr,
		APawn* InInstigator = nullptr,
		TSubclassOf<ACS_CubeProjectile> ProjectileClass = nullptr);

	/** 朝指定方向发射 */
	UFUNCTION(BlueprintCallable, Category = "CS|Projectile")
	void LaunchInDirection(const FVector& Direction);

	/** 立即命中敌人（近距离发射时绕过物理碰撞直接生效） */
	UFUNCTION(BlueprintCallable, Category = "CS|Projectile")
	void HitEnemyImmediately(ACS_EnemyCharacter* Enemy, const FVector& Direction);

	/**
	 * 延时后自动销毁一个特效组件（世界作定时器 owner）
	 *
	 * 必须用世界当 owner：方块回收后会立刻 Destroy()，
	 * 以方块为 owner 的定时器会一起失效，特效就永远留在场景里。
	 *
	 * 自然/雷电方块原先各写了一份匿名命名空间版本，
	 * unity build 把它们拼进同一编译单元时会撞成 C2084，所以收敛到基类这一处。
	 */
	static void ScheduleDestroyNiagara(UWorld* World, UNiagaraComponent* Comp, float Delay);

	/** 开始回收 */
	UFUNCTION(BlueprintCallable, Category = "CS|Projectile")
	void StartRecall(float ReturnSpeed = 0.f);

	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	ECSProjectileState GetProjectileState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	bool IsFlying() const { return bIsFlying; }

	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	FVector GetFlightVelocity() const;

	UPROPERTY(BlueprintAssignable, Category = "CS|Projectile")
	FCSOnProjectileStateChanged OnStateChanged;

	/**
	 * 统一元素伤害入口
	 *
	 * 火舌 / 雷检测 / 自然命中 / 轨迹 / 爆炸连锁全都走这里：
	 * 伤害归因给玩家，元素交给 UCS_ElementComponent 处理。
	 */
	void ApplyElementalDamage(const FCSElementHitContext& Context);

	/** 以本方块为来源构造一次命中上下文（玩家归因自动填好） */
	FCSElementHitContext MakeElementHit(ACS_EnemyCharacter* Target, float Damage,
		const FGameplayTag& ElementTag) const;

	UPROPERTY(BlueprintAssignable, Category = "CS|Projectile")
	FCSOnElementHit OnElementHit;

	/**
	 * 本方块的元素标签（雷电 / 火焰 / 自然…）
	 *
	 * 轨迹点靠它区分"是哪种能力撞上来的"，从而做出不同反应。
	 * 子类覆盖返回自己的标签；基类返回空标签表示"无元素"。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	virtual FGameplayTag GetCubeTag() const;

	/**
	 * 本方块的检测是否会触发路径点
	 *
	 * 默认关闭：普通方块不触发轨迹。
	 * 只有"激活性"元素（雷电）打开它 ——
	 * 自然方块是轨迹制造者，飞过轨迹时不应把轨迹染紫。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	virtual bool CanTriggerTrails() const { return false; }

protected:
	virtual void BeginPlay() override;

	/** 销毁时停掉飞行循环音，避免残留在音频设备里 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 物理碰撞回调（兜底，主检测用 Overlap） */
	UFUNCTION()
	void OnProjectileHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		FVector NormalImpulse, const FHitResult& Hit);

	/** 出生保护期结束 */
	UFUNCTION()
	void ArmCollision();

	/** 球形检测周围敌人 */
	UFUNCTION()
	void CheckNearbyEnemies();

	/** 检测与玩家距离，超限则回收 */
	UFUNCTION()
	void CheckTravelDistance();

	/** 每 33ms 推动一次敌人 */
	UFUNCTION()
	void ApplyEnemyPush();

	/** 延迟结束，开始回收 */
	UFUNCTION()
	void HandleRecallDelayFinished();

	/** 检查是否已回到玩家身边 */
	void CheckRecallArrival();

	static bool IsEnemyActor(const AActor* Actor);
	void SetState(ECSProjectileState NewState);

	/** 重启移动组件（碰撞后 UpdatedComponent 会变 NULL，必须重绑） */
	void RestartMovement(const FVector& NewVelocity);

	/** 应用发射速度 */
	void ApplyLaunchVelocity();

	/** 命中敌人：推敌 + 停住 + 延迟回收（bPhysicalContact = 本体真的撞上了） */
	void ProcessEnemyHit(ACS_EnemyCharacter* Enemy, const FVector& PushDir, bool bPhysicalContact = false);

	/**
	 * 命中敌人时的额外效果钩子（子类覆写）
	 *
	 * 基类只负责推开敌人；火焰/雷电/自然等子类
	 * 可以覆写这个函数来施加各自的特殊效果
	 * （灼烧 DoT、溅射伤害、减速等）。
	 */
	virtual void OnEnemyHitEffect(ACS_EnemyCharacter* Enemy) {}

	// ---------- 音效 ----------

	/**
	 * 发射音效（所有方块通用）
	 *
	 * 在投射物出生时播一次。用 2D 播放，保证无论离得多近都听得到。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Projectile|Audio")
	TObjectPtr<class USoundBase> LaunchSound;

	/**
	 * 命中音效
	 *
	 * 击中敌人或场景时播放。每个方块类可以配不同音效
	 * （火焰是爆燃声、雷电是电击声、自然是木/土声）。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Projectile|Audio")
	TObjectPtr<class USoundBase> ImpactSound;

	/**
	 * 飞行期间的循环音效
	 *
	 * 火焰（喷火声）和自然（呼啸声）用。
	 * 用 AudioComponent 常驻播放，在停止飞行时手动停，而不是每次 Play 一个实例——
	 * 那样飞得久了会叠出几十个实例互相干扰。
	 *
	 * 留空表示这个方块没有飞行音效。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Projectile|Audio")
	TObjectPtr<class USoundBase> LoopSound;

	/** 循环音效音量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Projectile|Audio",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float LoopSoundVolume = 1.f;

	/** 命中音效音量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Projectile|Audio",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float ImpactSoundVolume = 1.f;

	/** 开始播放飞行循环音（发射时调用） */
	void StartLoopSound();

	/** 停止飞行循环音（落地/回收/销毁时调用） */
	void StopLoopSound();

	/** 播发射音效 */
	void PlayLaunchSound();

	/** 播命中音效（位置用当前投射物位置） */
	void PlayImpactSound();

	/** 飞行循环音组件 */
	UPROPERTY()
	TObjectPtr<class UAudioComponent> LoopSoundComp;

	/**
	 * 这次投掷是否已经播过命中音
	 *
	 * 雷电方块一次投掷可能扫到多个敌人，每个都会走 OnEnemyHitEffect，
	 * 没有这个标记就会叠放好几声，听起来是爆音。
	 */
	bool bImpactSoundPlayed = false;

public:
	/** 是否支持瞬移（雷电方块返回 true，供 F 键判断） */
	virtual bool SupportsTeleport() const { return false; }

	/** 执行瞬移（基类空实现，雷电方块覆写） */
	virtual bool ExecuteTeleport() { return false; }

protected:
	/** 停止推动 */
	void StopEnemyPush();

	/** 转为真刚体 */
	void SwitchToPhysicsOnImpact(const FHitResult& Hit, bool bIsEnemyImpact = false);

	/** 从刚体恢复为移动组件模式（回收前必须调用） */
	void RestoreFromPhysics();

	// ---------- 组件 ----------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|Components")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|Components")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	// ---------- 飞行 ----------

	/** 初速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Movement", meta = (ClampMin = "0.0"))
	float InitialSpeed = 2000.f;

	/** 重力系数，0 = 无重力直线飞行 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Movement", meta = (ClampMin = "0.0"))
	float GravityScale = 0.f;

	/**
	 * 立方体尺寸（cm）
	 *
	 * 视觉大小与碰撞大小都由这一个值控制：
	 *   网格缩放 = CubeSize / 100
	 *   碰撞球半径 = CubeSize
	 *
	 * 150 = 1.5 米见方。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Visual", meta = (ClampMin = "10.0", Units = "cm"))
	float CubeSize = 150.f;

	/** 方块颜色（默认白色；子类可覆写默认值） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Visual")
	FLinearColor CubeColor = FLinearColor::White;

	/** 是否把 CubeColor 应用到网格材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Visual")
	bool bUseCubeColor = true;

	/** 设置网格相对缩放（同时同步碰撞球大小） */
	void SetMeshRelativeScale(const FVector& NewScale);

	// ---------- 回收 ----------

	/** 撞物体后延迟多久回收（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.0"))
	float RecallDelayAfterHit = 1.f;

	/**
	 * 撞到任何物体（墙 / 道具 / 敌人）都立刻回收
	 *
	 * 开启后绕过 RecallDelayAfterHit，碰撞同帧开始回收；
	 * 默认关闭，普通方块仍保持“撞墙延迟 1 秒”的旧手感。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall")
	bool bRecallOnAnyImpact = false;

	/** 回收飞行速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.0"))
	float RecallSpeed = 4000.f;

	/** Homing 追踪加速度，越大转向越快 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.0"))
	float RecallHomingAcceleration = 12000.f;

	/** 接到距离（cm），进入此范围即销毁 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "1.0"))
	float RecallAcceptRadius = 250.f;

	/**
	 * 最大飞行距离（米）
	 *
	 * 方块距离玩家超过这个值就立即回收。
	 * 注意这里是**米**，内部会换算成厘米。
	 *
	 * 35 米。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Flight|Range", meta = (ClampMin = "1.0", Units = "m"))
	float MaxTravelDistanceMeters = 35.f;

	/** 最大飞行距离（厘米），内部使用，由 MaxTravelDistanceMeters 换算 */
	float MaxTravelDistance = 3500.f;

	/**
	 * 最大飞行时间（秒），0 = 不限
	 *
	 * 与最大飞行距离同时生效，谁先到就回收。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Flight|Range", meta = (ClampMin = "0.0", Units = "s"))
	float MaxFlightTime = 0.f;

	/** 发射时刻（世界时间秒），用于飞行时间上限判定 */
	float FlightStartTime = 0.f;

/** 回收超时（秒），防止被夹死永久滞留 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "1.0"))
	float RecallTimeout = 15.f;

	/** 回收已持续的时间（秒） */
	float RecallElapsed = 0.f;

	/** 回收开始的时间戳（世界时间），用于超时判定 */
	float RecallStartTime = 0.f;

	/** 距离检测间隔（秒），同时也是卡死兜底的检查频率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.02"))
	float DistanceCheckInterval = 0.1f;

	// ---------- 卡死兜底 ----------


/** 卡死判定距离（cm）：离玩家很近 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.0", Units = "cm"))
	float StuckTeleportRecoverDistance = 50.f;

/** 卡死判定速度（cm/s）：几乎不动 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Recall", meta = (ClampMin = "0.0"))
	float StuckSpeedThreshold = 50.f;

	// ---------- 碰撞 ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Collision")
	bool bIgnoreOwner = true;

	/** 出生保护时间（秒），期间忽略碰撞，避免出生即撞 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Collision", meta = (ClampMin = "0.0"))
	float SpawnCollisionGraceTime = 0.2f;

	// ---------- 撞敌人 ----------

	/** 推动敌人的速度（cm/s），1000 × 0.5 秒 = 5 米 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit", meta = (ClampMin = "0.0"))
	float EnemyPushSpeed = 1000.f;

	/** 推动持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit", meta = (ClampMin = "0.0"))
	float EnemyPushDuration = 0.5f;

	/** 敌人 AI 锁定时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit", meta = (ClampMin = "0.0"))
	float EnemyKnockbackLockTime = 3.f;

	/** 敌人检测半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit", meta = (ClampMin = "1.0"))
	float EnemyDetectRadius = 220.f;

	/** 敌人检测间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit", meta = (ClampMin = "0.01"))
	float EnemyDetectInterval = 0.03f;

	/**
	 * 一个球形检测范围
	 *
	 * 用自定义结构体而不是 FSphere：本项目只是传 中心+半径，
	 * 自带类型可以少一层语义歧义（FSphere 在部分模块需额外 include）。
	 */
	struct FDetectSphere
	{
		FVector Center = FVector::ZeroVector;
		float Radius = 0.f;

		FDetectSphere() = default;
		FDetectSphere(const FVector& InCenter, float InRadius)
			: Center(InCenter), Radius(InRadius) {}
	};

	/**
	 * 收集本帧要检测的球形范围（球心 + 半径）
	 *
	 * 默认实现：只有方块中心一个球（半径 EnemyDetectRadius）。
	 * 子类可覆盖以改变攻击判定的空间形态，
	 * 例如自然方块改成"左右两个面各一个球"。
	 *
	 * 为什么用"返回多个点"而不是给每个球挂 SphereComponent：
	 *   挂组件会让敌人身上出现多个重叠体，每次 Overlap 返回更多重复结果，
	 *   正是之前"一次检测重复命中 N 次"的根源；
	 *   而纯查询点不产生任何碰撞体，结果干净且天然兼容去重逻辑。
	 *
	 * @param OutSpheres 输出：本帧需要检测的所有球（含球心和半径）
	 */
	virtual void GetEnemyDetectSpheres(TArray<FDetectSphere>& OutSpheres) const;

	// ---------- 调试可视化 ----------

	/**
	 * 是否绘制检测范围（仅编辑器/PIE 有效，打包版自动编译掉）
	 *
	 * 绘制的是【真实检测发生的那一刻】的球体：
	 *   红球 = 命中检测范围（EnemyDetectRadius）
	 * 因为绘制点就在 Overlap 调用旁，所以看到的一定是实际生效的范围，
	 * 而不是另写一套逻辑推算出来的值。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Debug")
	bool bShowDebugDraw = false;

	/**
	 * 把一次球形 Overlap 的"命中瞬间"画出来
	 *
	 * 只在 bShowDebugDraw 开启时生效；生命周期取检测间隔，
	 * 这样下一帧扫描会把旧球体顶掉，画面上永远只有一个球，
	 * 不会因为高频检测而堆积出上百个球体。
	 *
	 * @param Center      球心（方块世界坐标）
	 * @param Radius      半径
	 * @param DrawColor   颜色
	 * @param LifeTime    球的存活时间（秒），传检测间隔即可
	 * @param HitEnemies  本次扫到的敌人（用于在敌人位置打点，直观看到"扫到了谁"）
	 */
	void DrawDetectDebugSphere(const FVector& Center, float Radius, const FColor& DrawColor,
		float LifeTime, TConstArrayView<TWeakObjectPtr<ACS_EnemyCharacter>> HitEnemies) const;

	/**
	 * 回收过程中是否继续检测敌人
	 *
	 * 关闭时（默认）：方块开始回收就停止敌人检测。
	 * 开启时：回收飞行途中也按 EnemyDetectInterval 持续检测并命中敌人。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit")
	bool bDetectEnemiesWhileReturning = false;

	/**
	 * 是否允许同一敌人重复命中
	 *
	 * 关闭时（默认）：一次发射中同一敌人只命中一次。
	 * 开启时：每次检测到都会重新命中并造成伤害。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|EnemyHit")
	bool bAllowRepeatEnemyHit = false;

	// ---------- 核心行为开关（蓝图可调） ----------

	/**
	 * 是否可以有碰撞
	 *
	 * 关闭后：方块不与任何物体发生物理碰撞，OnComponentHit 不再触发。
	 * 用途：做穿透类玩法（穿墙弹、穿透射击）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Switches")
	bool bEnableCollisionDetection = true;

	/**
	 * 是否可以弹开敌人
	 *
	 * 关闭后：撞到敌人不再推动对方，方块仍照常处理碰撞与回收。
	 * 用途：做"仅命中不击退"的变体方块。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Switches")
	bool bEnableEnemyKnockback = true;

	/**
	 * 是否使用基类的敌人检测
	 *
	 * 火焰方块关闭它：火焰的判定完全由火舌负责，
	 * 否则方块飞过敌人就会挂火，和火舌重复。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Switches")
	bool bEnableBaseEnemyDetection = true;

	// ---------- 碰撞转物理 ----------

	/** 碰撞后是否转为真刚体（弹开 + 翻滚 + 滚动） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Physics")
	bool bEnablePhysicsOnImpact = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Physics", meta = (ClampMin = "0.1"))
	float ImpactPhysicsMass = 15.f;

	/** 反弹系数 0~1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Physics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ImpactRestitution = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Physics", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float ImpactLinearDamping = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Physics", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float ImpactAngularDamping = 1.5f;

	// ---------- 旋转开关（蓝图可视化） ----------

	/** 撞墙/地面时是否让方块翻滚旋转 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Rotation")
	bool bEnableRotationOnSurfaceImpact = true;

	/** 撞敌人时是否让方块翻滚旋转 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Rotation")
	bool bEnableRotationOnEnemyImpact = true;

	/** 撞墙时的翻滚力度（0 = 不转） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Rotation", meta = (ClampMin = "0.0"))
	float SurfaceImpactAngularImpulse = 300.f;

	/** 撞敌人时的翻滚力度（0 = 不转） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Projectile|Rotation", meta = (ClampMin = "0.0"))
	float EnemyImpactAngularImpulse = 300.f;

	// ---------- 运行时状态 ----------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|State")
	ECSProjectileState State = ECSProjectileState::Flying;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|State")
	bool bIsFlying = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|State")
	bool bHasCollided = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Projectile|State")
	bool bIsReturning = false;

	/** 出生保护是否结束 */
	bool bCollisionArmed = false;

	/** 是否已转为刚体 */
	bool bSwitchedToPhysics = false;

	/** 是否正在推动敌人 */
	bool bIsPushingEnemy = false;

	/** 期望的发射方向 */
	FVector PendingLaunchDirection = FVector::ForwardVector;
	bool bHasPendingLaunch = false;

	/** 锁定的推力方向 */
	FVector LockedPushDirection = FVector::ZeroVector;

	/** 发射起点 */
	FVector LaunchOrigin = FVector::ZeroVector;
	bool bLaunchOriginValid = false;

	/** 发射时刻（世界时间秒），用于"发射 N 秒后才能靠近回收"的判定 */
	float LaunchStartTime = 0.f;

	/** 回收目标 */
	TWeakObjectPtr<AActor> RecallTarget;

	/** 正在被推的敌人 */
	TWeakObjectPtr<ACS_EnemyCharacter> PushedEnemy;

	/** 已命中过的敌人，避免重复推 */
	TSet<TWeakObjectPtr<ACS_EnemyCharacter>> AlreadyHitEnemies;

	/** 敌人原始移动参数，推动结束后还原 */
	float SavedEnemyMaxWalkSpeed = 600.f;
	float SavedEnemyBrakingDeceleration = 2048.f;

	// ---------- 定时器 ----------

	FTimerHandle SpawnGraceTimerHandle;      // 出生保护
	FTimerHandle DistanceCheckTimerHandle;   // 距离检测
	FTimerHandle EnemyDetectTimerHandle;     // 敌人检测
	FTimerHandle PushTimerHandle;            // 持续推动
	FTimerHandle PushStopTimerHandle;        // 停止推动
	FTimerHandle RecallDelayTimerHandle;     // 延迟回收
	FTimerHandle RecallCheckTimerHandle;     // 到达判定
};
