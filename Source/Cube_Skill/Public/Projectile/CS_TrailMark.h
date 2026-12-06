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
	 * 触发只切换紫色特效，不改变本点寿命（按出生时间到期）。
	 * @param InEffectLifetime 兼容旧调用保留，当前不参与寿命计算
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Trail")
	void ExecuteTrailEffect(FGameplayTag CubeTag, float InEffectLifetime);

	/** 设置寿命（秒），到时自动销毁并通知 Group 注销 */
	void SetMarkLifetime(float InLifetime);

	/** 设置视觉特效 */
	void SetTrailFX(UNiagaraSystem* InFX, float InScale);

	/**
	 * 设置"被触发后"使用的特效（不设置则被触发时不生成额外特效）
	 * @param InScale 该特效的缩放；轨迹点很密时调小可以避免过曝
	 */
	void SetTriggeredFX(UNiagaraSystem* InFX, float InScale = 1.f)
	{
		TriggeredFX = InFX;
		TriggeredFXScale = FMath::Max(InScale, 0.01f);
	}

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

	/**
	 * 待生成的特效资源。
	 *
	 * 运行期由生成它的自然方块传入（见 ACS_NatureCubeProjectile::TrailFX），
	 * 所以这里不暴露到蓝图；要改轨迹特效请改方块的 TrailFX。
	 */
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> PendingFX;

	/** 特效缩放 */
	float PendingFXScale = 1.f;

	/**
	 * 被触发后使用的特效（可为空）
	 *
	 * 为空时【不生成任何额外特效】，只保留纯逻辑（整条轨迹导电僵直），
	 * 视觉由状态系统按数据资产的 Mark FX 表现。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Trail")
	TObjectPtr<UNiagaraSystem> TriggeredFX;

	/** 取得触发后特效：只返回配置值，不做任何硬编码兜底 */
	UNiagaraSystem* LoadTriggeredFX() const;

	/** 触发后特效的缩放（由 SetTriggeredFX 传入） */
	float TriggeredFXScale = 1.f;

	/**
	 * @deprecated 触发不改寿命后本字段不再参与逻辑，保留以兼容旧蓝图。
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
