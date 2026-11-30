// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_CubeProjectile.h"
#include "CS_NatureCubeProjectile.generated.h"

class ACS_EnemyCharacter;
class UNiagaraComponent;

/**
 * 自然方块
 *
 * 三套效果（对应设计文档的三个分支）：
 *   1. 发射神秘气液体 —— 方块飞行时沿途留下轨迹标记，轨迹存活一段时间后消失；
 *      敌人走进轨迹范围会被减速
 *   2. 命中敌人留下自然标记 —— 敌人身上保留自然属性，持续一段时间
 *   3. 命中敌人触发的负面状态 —— 中毒（持续伤害）+ 减速
 *
 * 所有时长、半径、倍率都暴露在蓝图，可直接调整。
 */
UCLASS()
class CUBE_SKILL_API ACS_NatureCubeProjectile : public ACS_CubeProjectile
{
	GENERATED_BODY()

public:
	ACS_NatureCubeProjectile();

	/**
	 * 把手上方块的翻转姿态写进方块自身的旋转
	 *
	 * 这是"两个球永远贴在方块自己的左右面上"的关键：
	 *   球的朝向取自方块自身坐标系的 ±Y，
	 *   所以只要把玩家的翻转结果作用到方块自己的旋转上，
	 *   无论方块飞向世界哪个方向，两球都会跟着方块的面走。
	 *
	 * @param ModelRotation 手上方块相对基准的姿态（来自旋转组件的 DisplayQuat）
	 */
	void ApplyHandCubeRotation(const FQuat& ModelRotation);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 命中敌人时施加中毒、减速、自然标记 */
	virtual void OnEnemyHitEffect(ACS_EnemyCharacter* Enemy) override;

	/**
	 * 攻击判定形态：方块【左右两个面】各一个球
	 *
	 * 之前是"以方块为中心的一整圈球"，
	 * 现在改成"贴住左右两个外表面各生成一个球"，
	 * 玩家旋转手中方块即可改变这两个球的朝向，
	 * 与设计中"通过旋转方块决定能力释放朝向"一致。
	 */
	virtual void GetEnemyDetectSpheres(TArray<FDetectSphere>& OutSpheres) const override;

	/** 取方块水平面的半边长（cm），用于把球心推到外表面 */
	float GetCubeHalfExtent() const;

	// ========== 1. 飞行轨迹 ==========

	/** 在方块当前位置留下一个轨迹标记 */
	void SpawnTrailMark();

	/**
	 * 在该位置生成一个路径点 Actor
	 *
	 * 该点会登记到 ACS_TrailGroup，
	 * 后续的减速、被雷电激活、激活后僵直全部由轨迹组统一处理。
	 */
	void SpawnTrailMarkActor(const FVector& Location, UNiagaraSystem* FX);

	/** 取得（必要时创建）本颗方块所属的轨迹组 */
	class ACS_TrailGroup* EnsureTrailGroup();

	// ========== 2. 敌人在身上的标记 ==========

	/** 对敌人施加中毒（持续伤害） */
	void ApplyPoison(ACS_EnemyCharacter* Enemy);

	/** 对敌人施加减速，到时自动恢复原速 */
	void ApplySlow(ACS_EnemyCharacter* Enemy, float Duration);

	/**
	 * 在敌人身上挂一个限时标记特效
	 *
	 * @return 生成的组件，调用方可据此做后续控制（如绑定到敌人身上同步销毁）
	 */
	class UNiagaraComponent* AttachMarkEffect(ACS_EnemyCharacter* Enemy, UNiagaraSystem* Effect, float Duration);

	// ========== 轨迹参数 ==========

	/** 轨迹标记使用的特效（发射神秘气液体） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	TObjectPtr<UNiagaraSystem> TrailFX;

	/** 轨迹标记存活时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.1", Units = "s"))
	float TrailLifetime = 5.f;

	/** 相邻两个轨迹标记的最小间距（cm），越小轨迹越连贯 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "1.0", Units = "cm"))
	float TrailSpacing = 80.f;

	/** 轨迹标记的缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.01"))
	float TrailFXScale = 1.f;

	/** 轨迹减速的生效半径（cm），会传给轨迹组作为判定半径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "1.0", Units = "cm"))
	float TrailSlowRadius = 150.f;

	/**
	 * 轨迹判定球的调试显示持续时间（秒）
	 *
	 * 轨迹组的检测是低频的，若球存活时间太短会闪烁断续，
	 * 给一个明显大于检测间隔的值让球持续可见。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail|Debug", meta = (ClampMin = "0.05", Units = "s"))
	float TrailDebugDrawDuration = 3.f;

	// ========== 负面状态参数 ==========

	/** 中毒总伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Poison", meta = (ClampMin = "0.0"))
	float PoisonTotalDamage = 25.f;

	/** 中毒持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Poison", meta = (ClampMin = "0.1", Units = "s"))
	float PoisonDuration = 3.f;

	/** 中毒跳伤间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Poison", meta = (ClampMin = "0.05", Units = "s"))
	float PoisonTickInterval = 0.5f;

	/** 中毒时在敌人身上挂的特效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Poison")
	TObjectPtr<UNiagaraSystem> PoisonMarkFX;

	/** 减速比例（0~1，0.5 = 速度减半） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Slow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SlowRatio = 0.5f;

	/** 命中后的减速持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Slow", meta = (ClampMin = "0.1", Units = "s"))
	float SlowDuration = 3.f;

	/** 减速时在敌人身上挂的特效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Slow")
	TObjectPtr<UNiagaraSystem> SlowMarkFX;

	// ========== 自然标记参数 ==========

	/** 命中后在敌人身上保留自然属性的时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|NatureMark", meta = (ClampMin = "0.1", Units = "s"))
	float NatureMarkDuration = 10.f;

	/** 自然标记使用的特效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|NatureMark")
	TObjectPtr<UNiagaraSystem> NatureMarkFX;

	/** 敌人身上三种标记特效的统一缩放倍数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|NatureMark", meta = (ClampMin = "0.01"))
	float MarkFXScale = 1.f;

	// ========== 左右两面攻击判定 ==========

	/** 左右两面攻击球的半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "1.0", Units = "cm"))
	float SideSphereRadius = 120.f;

	/** 调整左右两球相对方块外表面的额外外扩距离（cm），0 = 正好贴着表面 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "0.0", Units = "cm"))
	float SideSphereSurfaceGap = 0.f;

	/** 拿不到方块网格时使用的半边长兜底值（cm），引擎默认 Cube 是 100cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "1.0", Units = "cm"))
	float HalfSizeFallback = 50.f;

private:
	/**
	 * 本颗方块生成的轨迹组（弱引用）
	 *
	 * 同一次飞行产生的所有 ACS_TrailMark 都登记到这一个组里，
	 * 方块销毁后组仍独立存活，负责在"电一个点"时广播整条路径。
	 */
	TWeakObjectPtr<class ACS_TrailGroup> ActiveTrailGroup;

	/** 上次生成轨迹标记的位置，用于控制间距 */
	FVector LastTrailLocation = FVector::ZeroVector;

	/** 是否已经生成过第一个轨迹标记 */
	bool bTrailStarted = false;

	/** 方块是否仍在飞行（回收后不再生成轨迹） */
	bool bTrailActive = true;
};
