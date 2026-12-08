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
	float TriggeredLifetime = 5.f;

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

	/**
	 * 设置轨迹的减速参数
	 *
	 * 轨迹范围内的减速统一由本类施加，
	 * 具体"减速多久 + 到期恢复"交给敌人身上的 UCS_ElementComponent，
	 * 保证多个来源不会互相覆盖。
	 */
	void SetTrailSlowParams(float InRatio, float InDuration, float InRadius);

	/** 对轨迹范围内的敌人施加减速 */
	void ApplySlowToEnemiesInTrail();

	/** 让整条轨迹对范围内的敌人生效（子类/蓝图可覆盖具体效果） */
	UFUNCTION(BlueprintCallable, Category = "CS|TrailGroup")
	virtual void ApplyTrailEffectToEnemies(FGameplayTag CubeTag);

	// ---------- 轨迹视觉（整条样条） ----------

	/**
	 * 登记承载整条轨迹视觉的样条特效 Actor
	 *
	 * 依赖样条数据接口的特效（NS_Spline_* 系列）粒子位置来自样条采样，
	 * 拿不到样条就全部堆在世界原点，所以视觉只能由这一个自带
	 * SplineComponent 的 Actor 承载，不能逐点生成。
	 */
	void SetTrailSplineVFXActor(AActor* InActor);

	/**
	 * 设置"路径被触发后的表现"
	 *
	 * @param InFX        要换成的系统；为空或与当前相同 = 不换系统
	 * @param InFXScale   换系统时的组件缩放
	 * @param bInOverrideTint 是否覆盖颜色参数（首选，粒子完全不中断）
	 * @param InTint      触发后的颜色（对应 User.Tint）
	 * @param InTransitionDuration 交叉淡化的过渡时长（秒）
	 */
	void SetPathTriggeredVisual(
		class UNiagaraSystem* InFX,
		float InFXScale,
		bool bInOverrideTint,
		const FLinearColor& InTint,
		float InTransitionDuration);

	/**
	 * 应用触发后的路径表现
	 *
	 * 由 TriggerWholeTrail 调用。优先级：
	 *   1. 勾了颜色覆盖 → 只改 User.Tint，粒子不中断（无空缺）
	 *   2. 否则配了不同系统 → 双组件交叉淡化（旧粒子自然排空，不会空一段）
	 * 附加层（PathExtraFX）与上面两条并存，最先处理。
	 */
	void SwapTrailSplineVisual();

	/**
	 * 设置"被雷电触发后叠加在路径上的附加特效"
	 *
	 * 与换色 / 换系统是两回事：这里只是额外再生成一层，
	 * 原来的路径特效完全不动（叠加显示）。
	 *
	 * @param InFX            附加特效系统；为空 = 不叠加
	 * @param InFXScale       组件缩放
	 * @param InSideOffset    左右偏移（cm）：0 = 居中一份，>0 = 两侧各一份
	 * @param bInOverrideTint 是否覆盖 User.Tint
	 * @param InTint          覆盖的颜色
	 */
	void SetPathExtraVisual(
		class UNiagaraSystem* InFX,
		float InFXScale,
		float InSideOffset,
		bool bInOverrideTint,
		const FLinearColor& InTint);

	/**
	 * 双组件交叉淡化：新系统挂到同一个 Actor 上，旧组件只 Deactivate
	 *
	 * 不能直接 SetAsset：它会先 DestroyInstanceNotComponent()，
	 * 已经在飞的粒子会被瞬间清空，新系统再靠发射率慢慢攒满整条路径，
	 * 中间那段时间就是肉眼可见的"特效空缺"。
	 */
	void CrossFadeTrailVisual(AActor* SplineActor, class UNiagaraComponent* OldComp, class UNiagaraSystem* NewSystem);

	/**
	 * 轨迹被激活后，持续僵直经过路径的敌人
	 *
	 * 与 ApplyTrailEffectToEnemies 的区别：
	 *   那个只在激活瞬间结算一次伤害；
	 *   这个在激活后持续运行，任何走进路径的敌人都会被定住。
	 */
	void ApplyStunToEnemiesInTrail();

	// ---------- 轨迹僵直 ----------

	/** 激活后敌人经过轨迹时的僵直时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Stun", meta = (ClampMin = "0.0", Units = "s"))
	float TrailStunDuration = 3.f;

	/** 激活后僵直检测的间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Stun", meta = (ClampMin = "0.05", Units = "s"))
	float TrailStunCheckInterval = 0.25f;

	/** 已被本条轨迹僵直过的敌人，避免重复触发变成永久定身 */
	TSet<TWeakObjectPtr<class ACS_EnemyCharacter>> StunnedEnemies;

	// ---------- 轨迹视觉数据 ----------

	/** 承载整条轨迹视觉的样条特效 Actor（弱引用，可能已被寿命定时器销毁） */
	TWeakObjectPtr<AActor> TrailSplineVFXActor;

	/** 轨迹被触发后要换成的特效；为空 = 不换系统 */
	UPROPERTY()
	TObjectPtr<class UNiagaraSystem> PathTriggeredFX;

	/** 换用特效时的组件缩放 */
	float PathTriggeredFXScale = 1.f;

	/** 触发后是否只覆盖颜色参数（首选：粒子不中断，没有空缺） */
	bool bPathOverrideTint = false;

	/** 触发后覆盖的路径颜色（对应 Niagara 的 User.Tint） */
	FLinearColor PathTriggeredTint = FLinearColor::White;

	/** 交叉淡化的过渡时长（秒） */
	float PathTransitionDuration = 1.5f;

	// ---------- 触发后叠加的附加特效 ----------

	/**
	 * 在样条 Actor 上生成附加特效
	 *
	 * 必须挂在【同一个带 SplineComponent 的 Actor】上，
	 * 样条数据接口靠"所属 Actor 的第一个 USplineComponent"取曲线，
	 * 换个 Actor 生成会直接跑到世界原点。
	 * 一条轨迹只生成一次（触发会从每个轨迹点进来）。
	 */
	void SpawnPathExtraFX();

	/** 附加特效系统；为空 = 不叠加 */
	UPROPERTY()
	TObjectPtr<class UNiagaraSystem> PathExtraFX;

	/** 附加特效的组件缩放 */
	float PathExtraFXScale = 1.f;

	/** 左右偏移（cm）；0 = 只居中一份 */
	float PathExtraFXSideOffset = 0.f;

	/** 是否给附加特效覆盖 User.Tint */
	bool bPathExtraOverrideTint = false;

	/** 覆盖的颜色（对应 User.Tint） */
	FLinearColor PathExtraTint = FLinearColor::White;

	/** 是否已经生成过附加层，避免每次触发都重复生成 */
	bool bPathExtraSpawned = false;

	/** 已生成的附加特效组件（组销毁时统一回收） */
	TArray<TWeakObjectPtr<class UNiagaraComponent>> PathExtraFXComps;

	/** 视觉是否已经切换过，避免重复换系统/重复建组件 */
	bool bTrailVisualSwapped = false;

	/** 僵直检测累计计时 */
	float ElapsedSinceStunCheck = 0.f;

	/** 是否已被激活（激活后才会持续僵直敌人） */
	bool bActivated = false;

	// ---------- 轨迹减速 ----------

	/** 减速比例（0~1，0.5 = 速度减半） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Slow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TrailSlowRatio = 0.5f;

	/** 每次施加的减速时长（秒）；敌人离开雾后仍保持这么久 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Slow", meta = (ClampMin = "0.1", Units = "s"))
	float TrailSlowDuration = 3.f;

	/** 减速检测间隔（秒），与僵直检测分开计时 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrailGroup|Slow", meta = (ClampMin = "0.05", Units = "s"))
	float TrailSlowCheckInterval = 0.5f;

	/** 减速检测累计计时 */
	float ElapsedSinceSlowCheck = 0.f;
};
