// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Status/CS_StatusTypes.h"
#include "CS_ElementComponent.generated.h"

class ACS_EnemyCharacter;
class UCS_StatusSetDataAsset;
class UNiagaraComponent;
class UNiagaraSystem;

/** 状态添加 / 刷新 / 移除 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCSOnElementStatusChanged,
	ACS_EnemyCharacter*, Target, FGameplayTag, StatusTag, bool, bAdded);

/** 反应触发（表现层挂爆炸 / 灼烧 / 导电特效） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FCSOnElementReaction,
	ACS_EnemyCharacter*, Target, FGameplayTag, IncomingTag, FGameplayTag, RequiredTag, FGameplayTag, ResultTag);

/**
 * UCS_ElementComponent - 敌人身上的属性容器
 *
 * 职责：
 *   · 存状态（元素 / 毒 / 减速 / 灼烧 / 导电），推进时长与周期伤害；
 *   · 新元素命中时按反应表匹配、消耗、执行结果；
 *   · 通过委托把「状态变化 / 反应」抛给表现层，C++ 不硬依赖特效。
 *
 * 设计要点：
 *   · 不叠层：同状态重复命中只刷新时长；
 *   · 雷只作触发源：由状态定义的 bAttachable=false 表达，代码不做特判；
 *   · 反应后消耗参与属性（整条）。
 */
UCLASS(ClassGroup = (CS), meta = (BlueprintSpawnableComponent), DisplayName = "CS 元素属性")
class CUBE_SKILL_API UCS_ElementComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCS_ElementComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * 统一元素伤害结算（静态，方便爆炸连锁调用）
	 *
	 * 1. 有伤害就 TakeDamage（Causer=玩家角色，Instigator=玩家控制器）；
	 * 2. 交给目标的 ElementComponent 处理属性与反应。
	 */
	static void ApplyElementalHit(const FCSElementHitContext& Context);

	/** 元素命中入口：先挂载可挂载元素，再匹配反应表 */
	void ReceiveHit(const FCSElementHitContext& Context);

	/** 直接挂一个状态（轨迹挂“仅反应自然”、绿雾挂减速用） */
	void ApplyStatus(const FGameplayTag& StatusTag, AActor* SourceActor,
		AController* SourceController, bool bApplyPayload = true, float DurationOverride = -1.f);

	UFUNCTION(BlueprintCallable, Category = "CS|Status")
	void RemoveStatus(FGameplayTag StatusTag);

	UFUNCTION(BlueprintPure, Category = "CS|Status")
	bool HasStatus(FGameplayTag StatusTag) const;

	/** 剩余时长（秒），没有该状态返回 0 */
	UFUNCTION(BlueprintPure, Category = "CS|Status")
	float GetStatusRemainingTime(FGameplayTag StatusTag) const;

	UFUNCTION(BlueprintPure, Category = "CS|Status")
	FGameplayTagContainer GetStatusTags() const;

	// ---------- 配置（全部蓝图可调） ----------

	/** 状态定义；为空时使用 C++ 内置默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	TArray<FCSStatusDef> Statuses;

	/** 反应规则；为空时使用 C++ 内置默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	TArray<FCSReactionRule> Reactions;

	/** 可选：共享配置资产；有内容时优先于组件上的数组 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	TObjectPtr<UCS_StatusSetDataAsset> StatusSet;

	/** 爆炸连锁深度上限（保险丝，默认 99） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0"))
	int32 MaxChainDepth = 99;

	// ---------- 调试可视化 ----------

	/**
	 * 在敌人头顶显示当前状态与剩余时间
	 *
	 * 也可以不改蓝图，直接用控制台：CS.Debug.Elements 1
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status|Debug")
	bool bShowDebugDraw = false;

	/** 调试文字刷新间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status|Debug", meta = (ClampMin = "0.05", Units = "s"))
	float DebugDrawInterval = 0.2f;

	UPROPERTY(BlueprintAssignable, Category = "CS|Status")
	FCSOnElementStatusChanged OnStatusChanged;

	UPROPERTY(BlueprintAssignable, Category = "CS|Reaction")
	FCSOnElementReaction OnReaction;

protected:
	/** 一个运行时状态 */
	struct FCSActiveStatus
	{
		FGameplayTag Tag;
		ECS_StatusKind Kind = ECS_StatusKind::Element;
		float RemainingTime = 0.f;
		float TickAccum = 0.f;
		float DamagePerTick = 0.f;
		float TickInterval = 0.5f;
		float SlowRatio = 0.f;
		float SavedWalkSpeed = 0.f;

		TWeakObjectPtr<AActor> SourceActor;
		TWeakObjectPtr<AController> SourceCtrl;
		TObjectPtr<UNiagaraSystem> MarkFX = nullptr;
		TWeakObjectPtr<UNiagaraComponent> FXComp;
	};

	TMap<FGameplayTag, FCSActiveStatus> ActiveStatuses;

	const FCSStatusDef* FindStatusDef(const FGameplayTag& StatusTag) const;
	const TArray<FCSStatusDef>& GetStatusDefs() const;
	const TArray<FCSReactionRule>& GetReactionRules() const;

	void ApplyStatusInternal(const FCSStatusDef& Def, AActor* SourceActor,
		AController* SourceController, float DurationOverride, bool bApplyPayload);
	void ApplyPayloads(const FCSStatusDef& Def, AActor* SourceActor, AController* SourceController);
	void EndStatusEffects(const FCSActiveStatus& Status);
	void DealPeriodicDamage(FCSActiveStatus& Status);
	void ExecuteReaction(const FCSReactionRule& Rule, const FCSElementHitContext& Context);
	void ExecuteExplosion(const FCSReactionRule& Rule, const FCSElementHitContext& Context);

	void SpawnMarkFX(FCSActiveStatus& Status, const FCSStatusDef& Def);
	void DestroyMarkFX(FCSActiveStatus& Status);

	/** 爆炸表现：取"爆炸"状态行上的 MarkFX，在爆炸中心播一次；没配则不播 */
	void SpawnExplosionFX(const FCSStatusDef& Def);

	ACS_EnemyCharacter* GetOwnerEnemy() const;
	void EnsureDefaultStatuses();

	/** 调试：头顶状态文字 */
	void DrawStatusDebug();

	/** 组件开关或控制台变量任一开启就绘制 */
	bool ShouldDrawDebug() const;

	/** 调试文字计时 */
	float DebugDrawElapsed = 0.f;

	/** 只有状态列表为空时才重建默认值，避免覆盖蓝图配置 */
	bool bDefaultsBuilt = false;
};
