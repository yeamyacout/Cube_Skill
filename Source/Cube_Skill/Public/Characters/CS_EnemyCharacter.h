// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CS_BaseCharacter.h"
#include "CS_EnemyCharacter.generated.h"

class UCS_AbilitySystemComponent;
class UCS_HealthComponent;
class UCS_ElementComponent;
class UCS_CubeAbilityDataAsset;
class UAbilitySystemComponent;
class UGameplayAbility;
class UAnimMontage;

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

	/** 属性容器：火 / 自然、毒、减速、灼烧、导电都挂在这里 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Element")
	TObjectPtr<UCS_ElementComponent> ElementComponent;

	/**
	 * 击杀本敌人后，玩家获得的能力
	 *
	 * 留空表示这个敌人不掉能力（例如孢子小怪）。
	 * 伤害归因已经由 HealthComponent 的 OnDeath(DamageCauser) 提供，
	 * 这里只声明"掉什么"，不需要关心是谁打死的。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	TObjectPtr<UCS_CubeAbilityDataAsset> GrantedAbility;

	/**
	 * 孢子小怪的同时存活上限（全项目唯一的数字来源）
	 *
	 * 为什么集中在这一处：AnimationNotify 负责生成、召唤阵负责实际落怪、
	 * BT 服务负责"满员就不播蒙太奇"，三层都要同一个值。
	 * 以前三层各写一份 2，改任何一处都会被另一处挡住，表现为"改了没反应"。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Spore", meta = (ClampMin = "0"))
	int32 SporeMaxMinions = 2;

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
	 * 设置"出招/施法中"标记（霸体）
	 *
	 * 由 CS_BTTask_PlayMontage 在播放蒙太奇期间置位、播完/截断/中止时清除。
	 * 受击能力读到这个标记后跳过受击蒙太奇，技能就不会被平A打断。
	 *
	 * @param InCastingMontage 这次霸体绑定的蒙太奇。绑定后 IsCastingSkill()
	 *        会校验它是否还在播，播完自动失效 —— 即使哪条路径漏了清标记，
	 *        也不会出现"永久霸体、再也不播受击"。传空表示只按标记判定。
	 *
	 * 注意：这里只挡"受击动画"，不挡伤害，也不挡死亡 ——
	 * 致死伤害在受击能力里排在最前面处理，优先级永远高于这个标记。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void SetCastingSkill(bool bCasting, UAnimMontage* InCastingMontage = nullptr);

	/**
	 * 当前是否处于出招/施法霸体状态
	 *
	 * 除了标记本身，还会校验绑定的蒙太奇是否仍在播放：
	 * 蒙太奇播完 / 被别的蒙太奇顶掉 / 动画蓝图重载后，标记自动视为失效。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Combat")
	bool IsCastingSkill() const;

	/**
	 * 进入僵直（导电）
	 *
	 * 只锁 AI / 移动输入 / 当前移动，不改物理速度；
	 * 与击飞互不矛盾：两者各自计时，最后结束的那个负责恢复。
	 *
	 * 自然标记、减速这些"元素状态"不放在本类，
	 * 统一由 ElementComponent 承载并驱动本类的僵直入口。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void ApplyStun(float Duration);

	/** 结束僵直；若仍在击飞中则把恢复交给击飞结束 */
	UFUNCTION(BlueprintCallable, Category = "CS|Combat")
	void EndStun();

	UFUNCTION(BlueprintPure, Category = "CS|Combat")
	bool IsStunned() const { return bIsStunned; }

protected:
	virtual void BeginPlay() override;

	/**
	 * 比 BeginPlay 更早执行：此时 Actor 还在地图摆放的位置，
	 * AI 控制器尚未开始寻路。出生点在这里记录才准确。
	 */
	virtual void PostInitializeComponents() override;
	virtual void Landed(const FHitResult& Hit) override;
	
	
	void GiveStartupAbilities();

	/**
	 * 死亡回调：把 GrantedAbility 发给击杀者（玩家）
	 *
	 * 只认 DamageCauser 是玩家角色的情况；环境伤害 / 自杀 / 被别人打死都不发。
	 * 必须标 UFUNCTION()：动态委托靠反射找函数。
	 */
	UFUNCTION()
	void HandleEnemyDeath(AActor* DamageCauser);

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

	/** 是否处于出招/施法霸体状态，见 SetCastingSkill */
	bool bIsCastingSkill = false;

	/**
	 * 本次霸体绑定的蒙太奇
	 *
	 * 只用来做"播完自动失效"的校验，不参与伤害/死亡判定。
	 * 用弱引用：蒙太奇资产被卸载或替换时不会拖住它。
	 */
	TWeakObjectPtr<UAnimMontage> CastingMontage;

	/** 是否处于僵直状态（导电） */
	bool bIsStunned = false;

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

	// ---------- 战斗激活 ----------

	/**
	 * 让敌人进入"已就位但不会动"的待命状态
	 *
	 * 用途：BOSS 一开始就摆在房间里看得见，但要等玩家进存档点才开始行动。
	 * 做法是把行为树彻底停掉（不是简单设个 bool 标记），
	 * 这样待命期间没有任何 AI 开销。
	 *
	 * 注意：必须在 AI 控制器 possession 完成之后调用，否则拿不到 BrainComponent。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Spawn|Combat")
	void EnterDormantState();

	/** 解除待命，让 AI 开始行动 */
	UFUNCTION(BlueprintCallable, Category = "CS|Spawn|Combat")
	void ActivateCombat();

	/** 是否处于待命（未激活战斗）状态 */
	UFUNCTION(BlueprintPure, Category = "CS|Spawn|Combat")
	bool IsDormant() const { return bIsDormant; }

	/** 是不是这一类里的"独一份"（按关卡初始快照判断），BOSS 为 true */
	UFUNCTION(BlueprintPure, Category = "CS|Spawn|Combat")
	bool IsUniqueInLevel() const;

private:

	/** 是否处于待命状态（行为树已停） */
	bool bIsDormant = false;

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
