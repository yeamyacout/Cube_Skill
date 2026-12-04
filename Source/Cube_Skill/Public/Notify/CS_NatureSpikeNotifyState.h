#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "CS_NatureSpikeNotifyState.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;

/** 地刺推进状态：特效只在 Begin 播一次；Tick 只推进伤害范围。 */
struct FCS_NatureSpikeRuntime
{
	FVector Origin = FVector::ZeroVector;
	FVector Dir = FVector::ForwardVector;
	float CoveredDistance = 0.f;
	float PathDamageCooldown = 0.f;
	bool bTipHitApplied = false;
};

/**
 * 自然地刺：Begin 沿敌人朝前生成一次 Attack_Line。
 * 窗口内尖端虚拟往前推进，玩家碰巧在路径/尖端上才受伤。不锁玩家。
 */
UCLASS(meta = (DisplayName = "自然地刺"))
class CUBE_SKILL_API UCS_NatureSpikeNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UCS_NatureSpikeNotifyState();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|FX")
	TObjectPtr<UNiagaraSystem> SpikeSystem;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|FX", meta = (ClampMin = "0.1"))
	float FXScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|FX")
	FRotator RotationOffset = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike", meta = (ClampMin = "0.0", Units = "cm"))
	float FrontOffset = 100.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike", meta = (ClampMin = "100.0", Units = "cm"))
	float MaxLength = 800.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike", meta = (ClampMin = "50.0", Units = "cm/s"))
	float AdvanceSpeed = 600.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Damage", meta = (ClampMin = "10.0", Units = "cm"))
	float HitRadius = 100.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Damage", meta = (ClampMin = "0.0"))
	float TipDamage = 10.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Damage", meta = (ClampMin = "0.0"))
	float PathDamagePerTick = 5.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Damage", meta = (ClampMin = "0.05", Units = "s"))
	float PathDamageInterval = 0.5f;

	/** 地刺破土瞬间的镜头震动；默认用自然地刺的专用低频震动。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Camera")
	TSubclassOf<UCameraShakeBase> SpikeCameraShake;

	/** 满强度半径 = MaxLength * 本值。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeInnerRadiusScale = 0.3f;

	/** 衰减到 0 的半径 = MaxLength * 本值。要覆盖整条地刺路径。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeOuterRadiusScale = 1.2f;

	/**
	 * 震动时长（秒）。
	 *
	 * 会覆盖 UCS_NatureSpikeCameraShake 里配的 0.45s，不用改 C++ 就能调。
	 * 填 0 或负数 = 不覆盖，回到震动类自己配的时长。
	 * 调短到比震动类的 BlendOutTime(0.25s) 还短时，引擎会把淡出压缩到时长以内。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Camera", meta = (ClampMin = "0.0", Units = "s"))
	float CameraShakeDuration = 0.45f;

	/** 震动整体强度倍率。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureSpike|Debug")
	bool bDrawDebug = false;

private:
	void SpawnFXOnce(UWorld* World, const FCS_NatureSpikeRuntime& State) const;

	/** 以地刺起点为震源放一次按距离衰减的震动，并把 CameraShakeDuration 作为时长覆盖传下去 */
	void PlaySpikeCameraShake(UWorld* World, const FVector& Epicenter) const;
	bool IsPlayerNearPath(const FCS_NatureSpikeRuntime& State, const AActor* Player) const;
	bool IsPlayerNearTip(const FCS_NatureSpikeRuntime& State, const AActor* Player) const;
	void ApplyDamageToPlayer(AActor* OwnerActor, AActor* Player, float Damage) const;

	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FCS_NatureSpikeRuntime> ActiveSpikes;
};
