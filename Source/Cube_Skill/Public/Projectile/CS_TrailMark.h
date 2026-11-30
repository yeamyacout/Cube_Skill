// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Actor.h"
#include "Interface/CS_TrailInterfaces.h"
#include "CS_TrailMark.generated.h"

class ACS_CubeProjectile;
class ACS_TrailGroup;
class USphereComponent;
class UNiagaraSystem;

/**
 * 路径点 Actor
 *
 * 沿路径每隔一段距离生成一个，自身带碰撞体与 ICS_TrailReactive 接口。
 * 方块飞过时通过球形检测命中它，进而触发整条轨迹。
 *
 * 设计要点：
 *   · 点自己不决定效果，一律转发给 Group，保证"电一个 = 电全部"
 *   · 对 Group 只持有弱引用：点的寿命与 Group 可能错开，弱引用能安全失效
 */
UCLASS()
class CUBE_SKILL_API ACS_TrailMark : public AActor, public ICS_TrailReactive
{
	GENERATED_BODY()

public:
	ACS_TrailMark();

	/** 由 Group 在登记时调用，建立"我属于哪条轨迹"的关系 */
	void SetOwningGroup(ACS_TrailGroup* InGroup);

	/**
	 * 方块撞到这个点时调用（接口实现）
	 *
	 * 本函数只负责把请求转给 Group，绝不在这里做效果，
	 * 否则 Group 广播时会再转回来造成无限递归。
	 */
	virtual bool OnCubeOverlap_Implementation(
		ACS_CubeProjectile* Cube, FGameplayTag CubeTag) override;

	/**
	 * 真正执行单点效果（由 Group 广播时调用）
	 *
	 * 与 OnCubeOverlap 分开是为了打断递归。
	 * @param InEffectLifetime 触发后本点的存活时长（秒），由 Group 统一指定，
	 *                          保证同一条轨迹所有点同时消失
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Trail")
	void ExecuteTrailEffect(FGameplayTag CubeTag, float InEffectLifetime);

	/** 设置寿命（秒），到时自动销毁并通知 Group 注销 */
	void SetMarkLifetime(float InLifetime);

	/** 设置视觉特效 */
	void SetTrailFX(UNiagaraSystem* InFX, float InScale);

	/** 设置"被触发后"使用的特效（默认 NS_Absorption_Purple） */
	void SetTriggeredFX(UNiagaraSystem* InFX) { TriggeredFX = InFX; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 用于被方块 Overlap 扫到的碰撞体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Trail")
	TObjectPtr<USphereComponent> DetectBody;

	/** 所属轨迹（弱引用：Group 可能比点先销毁） */
	TWeakObjectPtr<ACS_TrailGroup> OwningGroup;

	/** 剩余寿命（秒） */
	float RemainingLifetime = 5.f;

	/** 是否已被触发过（单点层面再挡一层） */
	bool bTriggered = false;

	/** 已生成的特效组件 */
	UPROPERTY()
	TObjectPtr<class UNiagaraComponent> TrailFXComponent;

	/** 待生成的特效资源 */
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> PendingFX;

	/** 特效缩放 */
	float PendingFXScale = 1.f;

	/** 被触发后使用的特效（为空时按路径兜底加载 NS_Absorption_Purple） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Trail")
	TObjectPtr<UNiagaraSystem> TriggeredFX;

	/** 取得触发后特效：优先用蓝图配置，否则加载默认紫色特效 */
	UNiagaraSystem* LoadPurpleFX() const;

	/**
	 * 被触发后再额外存活的时间（秒）
	 *
	 * 紫色特效是一次性爆发型，播完就透明；
	 * 若点立即销毁，玩家会完全看不到变色，所以触发时延长寿命。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Trail", meta = (ClampMin = "0.0", Units = "s"))
	float TriggeredExtraLifetime = 5.f;

	/** 触发后特效的重播间隔（秒），让爆发型特效看起来是持续的 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Trail", meta = (ClampMin = "0.05", Units = "s"))
	float BurstReplayInterval = 0.8f;

	/** 重播计时 */
	float BurstReplayElapsed = 0.f;

	/** 当前特效是否为爆发型（需要重播） */
	bool bUsesBurstFX = false;
};
