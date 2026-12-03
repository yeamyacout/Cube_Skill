// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Actor.h"
#include "CS_TrailGroup.generated.h"

class ACS_CubeProjectile;
class ACS_TrailMark;
class ACS_EnemyCharacter;

/**
 * 轨迹组（中介者）
 *
 * 管理同一条轨迹上生成的所有 ACS_TrailMark。
 * 任意一个点被方块触发时，由它统一广播给整条轨迹，
 * 实现"电一个点 → 整条路径一起生效"。
 *
 * 为什么需要中介者而不是让点之间互相引用：
 *   链式引用要递归传播几百层，容易栈溢出且要手动防环；
 *   集中到 Group 后传播是 O(1) 转发 + O(N) 广播，天然无环。
 */
UCLASS()
class CUBE_SKILL_API ACS_TrailGroup : public AActor
{
	GENERATED_BODY()

public:
	ACS_TrailGroup();

	/** 登记一个路径点（生成点时调用） */
	void RegisterMark(ACS_TrailMark* Mark);

	/** 注销一个已销毁的路径点（点到期时调用，避免数组里堆积失效指针） */
	void UnregisterMark(ACS_TrailMark* Mark);

	/**
	 * 整条轨迹一起触发
	 *
	 * 由任意一个 Mark 转发进来，所以必须在这里做去重：
	 * 方块每 0.03 秒检测一次，飞过轨迹会连续撞到十几个点，
	 * 不去重的话整条轨迹会被触发十几次。
	 *
	 * @param Cube    触发方
	 * @param CubeTag 方块元素标签
	 */
	void TriggerWholeTrail(ACS_CubeProjectile* Cube, FGameplayTag CubeTag);

	/** 当前登记的点数量（调试用） */
	int32 GetMarkCount() const { return Marks.Num(); }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 当前轨迹上的所有点 */
	TArray<TWeakObjectPtr<ACS_TrailMark>> Marks;

	/** 已触发过本轨迹的方块（同一颗方块只触发一次） */
	TSet<TWeakObjectPtr<ACS_CubeProjectile>> TriggeredBy;

	/** 轨迹整体寿命（秒），到时自动销毁自身与所有点 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup", meta = (ClampMin = "0.1", Units = "s"))
	float GroupLifetime = 6.f;

	/**
	 * @deprecated 触发不再重置轨迹寿命，本字段已不参与逻辑。
	 *
	 * 保留是为了不破坏旧蓝图引用；要恢复"激活后统一延长"，
	 * 在 TriggerWholeTrail 里对组和点重新赋值即可。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup", meta = (ClampMin = "0.1", Units = "s"))
	float TriggeredLifetime = 3.f;

	// ---------- 调试 ----------

	/**
	 * 是否绘制轨迹的判定范围（仅编辑器/PIE 有效）
	 *
	 * 绘制的是真实检测发生的范围：
	 *   灰色球 = 轨迹点自身的探测范围（未激活）
	 *   红色球 = 激活后的伤害判定范围
	 * 与 ApplyTrailEffectToEnemies 用的是同一份坐标与半径，不会出现"画的和算的不一致"。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Debug")
	bool bShowDebugDraw = false;

	/** 剩余寿命 */
	float RemainingLifetime = 0.f;

	/** 轨迹失效半径（cm）：用于判断方块是否离轨迹足够近 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup", meta = (ClampMin = "1.0", Units = "cm"))
	float TrailDetectRadius = 150.f;

	/** 雷触发整条轨迹时，对轨迹上敌人结算的雷属性伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup", meta = (ClampMin = "0.0"))
	float TrailLightningDamage = 30.f;

	/** 本次触发的方块（用于伤害归因；为空则直接结算） */
	TWeakObjectPtr<ACS_CubeProjectile> TriggeringCube;

	/** 需要排除的 Actor（玩家自己） */
	TWeakObjectPtr<AActor> IgnoredActor;

public:
	/** 设置排除对象（通常是玩家） */
	void SetIgnoredActor(AActor* InActor) { IgnoredActor = InActor; }

	/** 设置寿命 */
	void SetLifetime(float InLifetime);

	/** 是否绘制判定范围 */
	void SetShowDebugDraw(bool bInShow) { bShowDebugDraw = bInShow; }

	/** 让整条轨迹对范围内的敌人生效（子类/蓝图可覆盖具体效果） */
	UFUNCTION(BlueprintCallable, Category = "CS|TrailGroup")
	virtual void ApplyTrailEffectToEnemies(FGameplayTag CubeTag);
};
