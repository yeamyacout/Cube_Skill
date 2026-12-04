// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CS_BaseCharacter.h"
#include "CS_EnemyCharacter.generated.h"

class UCS_AbilitySystemComponent;
class UCS_HealthComponent;
class UAbilitySystemComponent;
class UGameplayAbility;

UCLASS()
class CUBE_SKILL_API ACS_EnemyCharacter : public ACS_BaseCharacter
{
	GENERATED_BODY()

public:
	ACS_EnemyCharacter();
	
	UAbilitySystemComponent* GetAbilitySystemComponent() const;

	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Health")
	TObjectPtr<UCS_HealthComponent> HealthComponent;

	/**
	 * 开始"被击飞"状态
	 *
	 * 效果：
	 *   1. 立刻停止 AI 移动与当前寻路
	 *   2. 关闭移动到移动逻辑（让角色完全受物理/外力支配）
	 *   3. 由 Tick 监测落地，落地后自动恢复
	 *
	 * @param MaxKnockDuration  最长锁定时间（秒），防止卡在地下等异常情况永久锁定
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void StartKnockback(float MaxKnockDuration = 3.f, bool bRequireLandingToEnd = true);

	/** 结束击飞状态，恢复 AI 与移动控制 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void EndKnockback();

	/** 当前是否处于被击飞（不可移动）状态 */
	UFUNCTION(BlueprintPure, Category = "CS|Combat")
	bool IsBeingKnockedBack() const { return bIsKnockedBack; }

	/**
	 * 施加"自然标记"（自然方块命中时调用）
	 *
	 * 标记只是状态记录，本身不产生效果；
	 * 它的作用是让雷电方块知道"这个敌人已经被自然属性命中过"，
	 * 从而在雷击时触发额外的僵直反应。
	 *
	 * @param Duration 标记持续多久（秒）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat|Mark")
	void ApplyNatureMark(float Duration);

	/** 是否有自然标记（未过期的才算） */
	UFUNCTION(BlueprintPure, Category = "CS|Combat|Mark")
	bool HasNatureMark() const;

	/**
	 * 清除自然标记
	 *
	 * 同时销毁挂在身上的标记特效 —— 状态与视觉必须同步，
	 * 否则会出现"标记已清除但红橙特效还在飘"的错位。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat|Mark")
	void ClearNatureMark();

	/**
	 * 绑定自然标记的视觉特效组件
	 *
	 * 由自然方块在生成特效后调用；敌人清除标记时会一并销毁它。
	 * 只做弱引用，特效组件仍由生成方持有并按时销毁。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat|Mark")
	void BindNatureMarkFX(class UNiagaraComponent* InFX);

	/**
	 * 进入僵直：锁定 AI 与移动，原地不动
	 *
	 * 复用击飞的锁定机制（关闭输入、暂停 AI），
	 * 但不施加任何推力，所以表现为"定住"而不是"被打飞"。
	 *
	 * @param Duration 僵直持续时间（秒）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void ApplyStun(float Duration);

	/**
	 * 施加减速（统一入口）
	 *
	 * 所有来源（方块命中、轨迹雾、其它元素）都走这里，
	 * 由本类统一管理原始速度与恢复计时。
	 *
	 * 为什么必须集中管理：
	 *   旧实现里每个来源各自读 MaxWalkSpeed 再乘倍率，
	 *   同一敌人被连续施加减速时会读到"已减速的值"继续乘，
	 *   速度 100→50→25→12.5 一路掉到近乎静止，且永远恢复不回去。
	 *
	 * @param Ratio    减速比例（0~1，0.5 = 速度减半）
	 * @param Duration 持续时间（秒），期间再次施加只会刷新计时，不会重复乘算
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat|Slow")
	void ApplySlowEffect(float Ratio, float Duration);

	/** 当前是否处于减速状态 */
	UFUNCTION(BlueprintPure, Category = "CS|Combat|Slow")
	bool IsSlowed() const { return bIsSlowed; }

	/** 立即解除减速，恢复原速 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat|Slow")
	void ClearSlowEffect();

protected:
	virtual void BeginPlay() override;

	/**
	 * 比 BeginPlay 更早执行：此时 Actor 还在地图摆放的位置，
	 * AI 控制器尚未开始寻路。出生点在这里记录才准确。
	 */
	virtual void PostInitializeComponents() override;
	virtual void Landed(const FHitResult& Hit) override;
	
	
	void GiveStartupAbilities();

private:
	/** 出生点缓存（BeginPlay 时记录，供读档点复活使用） */
	FVector SpawnLocationCache = FVector::ZeroVector;
	FRotator SpawnRotationCache = FRotator::ZeroRotator;
	bool bSpawnCacheValid = false;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCS_AbilitySystemComponent> CS_AbilitySystemComponent;

	UPROPERTY(EditDefaultsOnly,Category = "CS|Abilities")
	TArray<TSubclassOf<UGameplayAbility>> StartupAbilities;

	// ---------- 击飞状态 ----------

	/** 是否处于被击飞状态 */
	bool bIsKnockedBack = false;

	// ---------- 自然标记 ----------

	/**
	 * 自然标记剩余时间（秒）
	 *
	 * > 0 表示身上带着自然属性标记；
	 * 每帧递减，到 0 自动失效（不需要额外定时器）。
	 */
	float NatureMarkRemaining = 0.f;

	/**
	 * 自然标记的视觉特效（弱引用）
	 *
	 * 清除标记时一并销毁，保证"状态没了特效也没了"。
	 * 用弱引用是因为特效组件的生命周期由生成它的方块管理。
	 */
	TWeakObjectPtr<class UNiagaraComponent> NatureMarkFXComp;

	// ---------- 减速状态 ----------

	/** 是否正处于减速状态 */
	bool bIsSlowed = false;

	/** 减速前记录的原始步行速度，恢复时写回 */
	float SlowOriginalSpeed = 0.f;

	/** 减速剩余时间（秒），每帧递减 */
	float SlowRemaining = 0.f;

	/**
	 * 是否需要"落地"才解除锁定
	 *
	 * ============ 为什么需要这个开关 ============
	 * 原来的逻辑是：Tick 里检测到 IsMovingOnGround() 就解除锁定。
	 *
	 * 问题：方块把敌人**水平**推走时，敌人全程贴在地面上，
	 * IsMovingOnGround() 一直为 true，
	 * 于是 Tick 第一帧就调用了 EndKnockback()，
	 * AI 立刻恢复寻路把速度拉回去 —— 表现为"推不动"。
	 *
	 * 所以水平推的场景要传 false：只靠超时（KnockbackMaxDuration）解除，
	 * 让敌人安安静静被推完。
	 */
	bool bRequireLandingToEndKnockback = true;

	/** 击飞开始的时间戳（秒），用于超时保护 */
	float KnockbackStartTime = 0.f;

	/** 最长锁定时间（秒） */
	float KnockbackMaxDuration = 3.f;

	/** 被击飞前 AiController 是否处于暂停状态，用于恢复原状 */
	bool bWasAIPausedBeforeKnockback = false;

	/** 击飞前的重力缩放，用于恢复 */
	float SavedGravityScale = 1.f;

	/**
	 * 击飞前是否启用"控制器期望朝向"旋转
	 *
	 * 击飞期间会临时关闭，避免敌人一边被推一边转身，
	 * 转身时身体旋转会把推它的方块挤开。
	 */
	bool SavedbUseControllerDesiredRotation = false;

	/** 击飞前是否启用"朝移动方向旋转" */
	bool SavedbOrientRotationToMovement = true;

	// ---------- 推动期间临时改写、结束后要还原的移动参数 ----------

	/** 原始 MaxWalkSpeed（推动时会被临时抬高） */
	float SavedMaxWalkSpeed = 600.f;

	/** 原始地面摩擦（推动时清零） */
	float SavedGroundFriction = 8.f;

	/** 原始刹车减速度（推动时清零） */
	float SavedBrakingDecelerationWalking = 2048.f;

	/**
	 * 击飞期间的速度覆盖（实际是"每帧位移速度"）
	 *
	 * 由方块在推动时设置。敌人 Tick 里会每帧执行：
	 *     SetActorLocation(位置 + 本值 × DeltaTime, bSweep=true)
	 *
	 * 即**直接移动位置**，不经过 CharacterMovement 的速度系统。
	 * 这样 AI 控制器、行为树、MaxWalkSpeed 钳制都完全无法干扰。
	 */
	FVector KnockbackVelocityOverride = FVector::ZeroVector;

	/** 是否启用击飞速度覆盖 */
	bool bUseKnockbackVelocityOverride = false;

public:
	/**
	 * 设置/清除击飞期间的速度覆盖
	 * @param NewVelocity  要强制施加的速度；传 zero 并设 bEnable=false 可清除
	 * @param bEnable      是否启用
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void SetKnockbackVelocityOverride(const FVector& NewVelocity, bool bEnable);

	/** 是否正在被外力推动 */
	UFUNCTION(BlueprintPure, Category = "CS|Combat")
	bool HasKnockbackVelocityOverride() const { return bUseKnockbackVelocityOverride; }

	/**
	 * 出生点位置（第一次 BeginPlay 时记录）
	 *
	 * 读档点复活敌人要用它：魂类做法是让怪回到关卡里摆放的位置，
	 * 而不是玩家存档时它追到哪儿了。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Spawn")
	FVector GetSpawnLocationCached() const { return SpawnLocationCache; }

	/** 出生点朝向 */
	UFUNCTION(BlueprintPure, Category = "CS|Spawn")
	FRotator GetSpawnRotationCached() const { return SpawnRotationCache; }

	/**
	 * 让敌人从死亡状态复活过来
	 *
	 * 只调 HealthComponent->ResetHealth() 是不够的：
	 * 击退时把行为树 StopLogic 掉了，死亡期间也不会自动恢复，
	 * 所以复活后敌人会站着不动。这里把 AI、移动、碰撞一并还原。
	 *
	 * @param NewLocation  复活位置（一般传出生点）
	 * @param NewRotation  复活朝向
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Spawn")
	void ReviveEnemy(const FVector& NewLocation, const FRotator& NewRotation);

private:

	/** 击飞起点的世界 Z 高度，用于计算抬升量 */
	float KnockbackStartHeight = 0.f;

	/**
	 * 击飞允许的最大抬升高度（cm）
	 *
	 * 需求：允许向上击飞，但高度不超过 2 米。
	 * 击飞期间每帧检查相对起点的高度，超过这个值就清零向上速度，
	 * 角色靠重力自然回落。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Combat|Knockback", meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float MaxKnockbackHeight = 200.f;

	/**
	 * 落地检测射线的长度（cm）
	 * 击飞期间每帧从胶囊体底部向下打一条短射线，
	 * 若脚下有地面且垂直速度不是向上，就认为已落地并解除锁定。
	 * 这样比只依赖 Landed 回调更可靠。
	 */
	float GroundCheckDistance = 20.f;
	
};
