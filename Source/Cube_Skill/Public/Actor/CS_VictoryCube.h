// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_VictoryCube.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class ACS_EnemyCharacter;
class ACS_EnemyTriggerBox;

/**
 * 胜利方块
 *
 * 玩法设计：
 *   BOSS 被击败之前完全隐藏、不可碰；
 *   BOSS 一死就出现在【BOSS 倒下的位置】，玩家走进去弹出胜利界面。
 *
 * ============ 为什么写成一个摆在场上的 Actor ============
 *
 * 和 ACS_StagePortal 同构：策划在关卡里摆一个，位置、朝向、模型都由关卡决定。
 * 相比"BOSS 死亡时动态生成"，摆放式的好处是不改敌人代码，
 * 也不会和死亡动画、销毁时机打架；而且最终关只会有这一个方块，
 * 没必要为它引入生成时机的不确定性。
 *
 * ============ 为什么位置是"每帧缓存 BOSS 坐标" ============
 *
 * BOSS 死的时候才去问坐标已经来不及了：
 *   · 尸体靠 SetLifeSpan 收，HitReact 里 Boss 只留 1 秒
 *   · 绑 OnDeath 又踩过坑（玩家死亡会销毁重建敌人，绑定跟着失效）
 *
 * 所以改成 BOSS 活着期间每帧把坐标记下来，检测到死亡时直接搬过去。
 * 这样既不绑死亡委托，也不需要在死亡瞬间抢时序。
 *
 * 关卡里摆的位置不再是"最终位置"，而是【兜底位置】：
 *   玩家打死 BOSS 后自己也死了、关卡重载时，场景里没有 BOSS 实例，
 *   拿不到坐标，方块就留在摆放的位置上（击杀记录还在，照样会亮）。
 *
 * ============ 为什么查击杀记录而不是监听 OnDeath ============
 *
 * 项目里已经踩过这个坑（见 ACS_StagePortal::EnsureBossBinding 的注释）：
 * 玩家死亡时敌人会被整体销毁重建，绑在旧对象上的 OnDeath 会跟着一起消失，
 * 新刷出来的 BOSS 死了没人通知。所以这里只查"这个类被击杀过没有"。
 *
 * 附带的好处：玩家打死了 BOSS 但没来得及碰方块就死了，
 * 关卡重载后击杀记录还在，方块会立刻出现，不会让玩家白打一遍。
 *
 * ============ 碰撞为什么这样配 ============
 *
 * 沿用 CS_AbilityPickup / CS_EnemyTriggerBox 那套已验证的配置：
 *   QueryOnly            —— 只检测，不参与物理，不会把玩家顶开；
 *   全通道 Ignore         —— 方块、投射物、陷阱穿过去都不误触；
 *   只放开 Pawn 的 Overlap —— 只有角色能让它响应；
 *   SetGenerateOverlapEvents(true) —— 漏了它就是最常见的"重叠没反应"。
 * 事件里再按类型过滤一次，只认玩家角色。
 */
UCLASS()
class CUBE_SKILL_API ACS_VictoryCube : public AActor
{
	GENERATED_BODY()

public:
	ACS_VictoryCube();

	/**
	 * 让方块立刻出现（BOSS 死亡之外的触发方式可用，例如剧情强制通关）
	 *
	 * 幂等：已经出现过就什么都不做。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Victory")
	void ActivateCube();

	/** 方块是否已经出现（可被玩家触碰） */
	UFUNCTION(BlueprintPure, Category = "CS|Victory")
	bool IsCubeActive() const { return bCubeActive; }

	/**
	 * BOSS 是否已被击败
	 *
	 * 按下面三个来源依次判定（和 ACS_StagePortal 保持同一套优先级）：
	 *   1) BossSpawnBox  —— 刷怪盒已经刷过怪、且那只怪被打死了
	 *   2) BossClass     —— GameInstance 的击杀记录里有这个类
	 *   3) 都没配         —— 视为"不需要等 BOSS"，返回 true
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Victory")
	bool HasBossBeenDefeated() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 玩家进入范围 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/**
	 * 真正的触发判定（重叠回调和激活时的补检都走这里）
	 *
	 * 单独抽出来是因为方块可能出现得比玩家晚：玩家本来就站在方块位置上，
	 * 打开碰撞的那一刻未必会补发 BeginOverlap，激活后要主动查一次重叠。
	 */
	void TryTriggerVictory(AActor* OtherActor);

	/** 定时检查 BOSS 状态，已死就点亮；没配任何 BOSS 来源时不会启动 */
	void CheckBossState();

	/** 推断本关 BOSS 类（配置的类 > 拖入的实例 > 独一份规则 > 场景里第一个敌人） */
	void ResolveBossClassFromScene();

	/**
	 * 把配置的 BOSS 类登记到 GameInstance
	 *
	 * 不登记的话，运行时生成的 BOSS 不在关卡初始快照里，
	 * 击杀记录会被"独一份"规则挡掉，方块永远不出现。
	 */
	void RegisterConfiguredBossClass();

	/**
	 * 进入"还没出现"的状态：隐藏 + 关碰撞 + 关 Tick
	 *
	 * 注意：等 BOSS 期间 BeginPlay 会把 Tick 重新打开（要靠它缓存死亡位置），
	 * 这里关掉只是为了让"不需要等 BOSS"的路径不必白跑每帧。
	 */
	void PrepareInactiveState();

	/**
	 * 还没出现时每帧调用：把活着的 BOSS 坐标记下来
	 *
	 * 为什么是每帧：BOSS 会冲刺、会走位，0.5 秒一次会差出好几米。
	 * 每帧只读一个 FVector，开销可以忽略。
	 *
	 * @param DeltaSeconds 用来推进"重新找 BOSS"的冷却，找不到时不要每帧扫场景
	 */
	void UpdateBossLocationCache(float DeltaSeconds);

	/** 找当前活着的 BOSS 实例（刷怪盒刷出的那只 > 显式指定的实例 > 按类在场景里找） */
	ACS_EnemyCharacter* FindLiveBossActor() const;

	// ---------- 组件 ----------

	/** 触发区（根）：按 ECC_Pawn 做 Overlap，不阻挡任何东西 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Victory")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 视觉网格体（可选，蓝图里填）；无碰撞，只负责好看 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Victory")
	TObjectPtr<UStaticMeshComponent> CubeMesh;

	/** 出现时播放的特效（可选） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Victory")
	TObjectPtr<UNiagaraComponent> VictoryFXComp;

	// ---------- BOSS 判定来源（三选一，优先级从高到低） ----------

	/**
	 * 产出 BOSS 的刷怪盒（BOSS 是刷出来的时候用这个）
	 *
	 * 最可靠：不依赖类名匹配，也不受"同类小怪"干扰，
	 * 直接问盒子"你刷的怪死了没有"。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|BossSource")
	TObjectPtr<ACS_EnemyTriggerBox> BossSpawnBox;

	/**
	 * 本关 BOSS 的类（BOSS 直接摆在场景里、或想按类判定时用）
	 *
	 * 填了会被登记到 GameInstance 的显式 BOSS 名单，
	 * 保证运行时生成的同类 BOSS 击杀也能被记录。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|BossSource")
	TSubclassOf<ACS_EnemyCharacter> BossClass;

	/**
	 * 场景里的 BOSS 实例（旧的配置方式，兼容已经摆好的关卡）
	 *
	 * 注意：只用来反推它的类，不会绑定它的 OnDeath（原因见类注释）。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|Victory|BossSource")
	TObjectPtr<ACS_EnemyCharacter> BossActor;

	// ---------- 行为配置 ----------

	/**
	 * 是否必须等 BOSS 被击败才出现
	 *
	 * 关掉就是"摆上就能用"，适合测试关、或者没有 BOSS 的关卡。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory")
	bool bRequireBossDefeated = true;

	/**
	 * 玩家碰到时是否再校验一次 BOSS 确实已经死了
	 *
	 * 默认开：防止蓝图用其他方式提前打开碰撞后，玩家绕过 BOSS 摸到方块通关。
	 * 想在编辑器里手动 ActivateCube 调试通关界面时，把它关掉即可。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory",
		meta = (EditCondition = "bRequireBossDefeated"))
	bool bVerifyBossOnOverlap = true;

	/**
	 * BOSS 状态检查间隔（秒）
	 *
	 * "死了没有"用定时器查就够：0.5 秒的延迟玩家完全感知不到。
	 * 但"死在哪"必须每帧记 —— 那个走 Tick，见 UpdateBossLocationCache。
	 * 这个值同时用作"重新找 BOSS 实例"的冷却。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory",
		meta = (ClampMin = "0.1", EditCondition = "bRequireBossDefeated", Units = "s"))
	float BossCheckInterval = 0.5f;

	/** 触发区半尺寸（cm）。要比网格体略大一圈，跑过去才不会擦边错过 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Shape",
		meta = (ClampMin = "10.0", Units = "cm"))
	FVector TriggerExtent = FVector(120.f, 120.f, 120.f);

	/**
	 * 出现在 BOSS 死亡位置时额外加的偏移（cm）
	 *
	 * BOSS 的 ActorLocation 是胶囊中心（大概在胸口高度），
	 * 想让方块贴地就用 (0, 0, -胶囊半高)，想让它飘在尸体上方就给正数。
	 * 只在"有 BOSS 死亡坐标"时生效；回退到摆放位置时不受影响。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Shape", meta = (Units = "cm"))
	FVector DeathLocationOffset = FVector(0.f, 0.f, -90.f);

	/** 弹出胜利界面时显示的正文 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|UI", meta = (MultiLine = true))
	FText VictoryMessage;

	/** 出现时播放的特效（可选） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual")
	TObjectPtr<UNiagaraSystem> VictoryFX;

	/** 网格体是否自转 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual")
	bool bRotateMesh = true;

	/** 自转速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual",
		meta = (EditCondition = "bRotateMesh", ClampMin = "0.0"))
	float RotationSpeed = 45.f;

	/** 网格体是否上下浮动 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual")
	bool bFloatMesh = true;

	/** 浮动幅度（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual",
		meta = (EditCondition = "bFloatMesh", ClampMin = "0.0", Units = "cm"))
	float FloatAmplitude = 15.f;

	/** 浮动速度（弧度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Visual",
		meta = (EditCondition = "bFloatMesh", ClampMin = "0.0"))
	float FloatSpeed = 1.6f;

	/** 在视口里画出触发区，对位置用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Victory|Debug")
	bool bShowDebugShape = false;

private:
	/** 方块是否已经出现 */
	bool bCubeActive = false;

	/**
	 * 是否已经触发过胜利界面
	 *
	 * 同一帧里玩家胶囊和别的形状可能同时进入触发区，
	 * 而且界面弹出后世界已经暂停，没必要再让后面的回调继续走一遍。
	 */
	bool bVictoryTriggered = false;

	/** 推断出来的 BOSS 类（缓存下来，避免每帧扫场景） */
	UPROPERTY()
	TSubclassOf<ACS_EnemyCharacter> BossClassCache;

	/**
	 * 当前盯着的 BOSS 实例
	 *
	 * 用弱引用：BOSS 被复活管理器销毁 / 关卡重载时能干净失效，
	 * 不会拖住一个已销毁的 Actor。
	 */
	TWeakObjectPtr<ACS_EnemyCharacter> CachedBossActor;

	/** BOSS 最后一次活着时的坐标（死亡位置的近似值） */
	FVector CachedDeathLocation = FVector::ZeroVector;

	/** CachedDeathLocation 是否有效。无效时方块留在摆放位置，不做搬移 */
	bool bHasCachedDeathLocation = false;

	/** "重新找 BOSS"的冷却（秒）。找不到时不要每帧 GetAllActorsOfClass */
	float BossSearchCooldown = 0.f;

	/** BOSS 状态轮询定时器 */
	FTimerHandle BossCheckTimer;

	/** 浮动用的基准位置 */
	FVector MeshBaseRelativeLocation = FVector::ZeroVector;

	/** 浮动用的累计时间（自己累加而不是读世界时间，暂停/切关都能干净重置） */
	float FloatElapsedTime = 0.f;
};
