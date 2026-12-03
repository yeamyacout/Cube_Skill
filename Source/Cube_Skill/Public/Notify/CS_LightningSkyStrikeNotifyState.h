#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "CS_LightningSkyStrikeNotifyState.generated.h"

class ACS_LightningSkyStrikeActor;
class ACharacter;
class UNiagaraComponent;
class UNiagaraSystem;
class UParticleSystem;
class UParticleSystemComponent;

/** 按网格分开存：Notify 资产共用，不能写在成员 UPROPERTY 上。 */
struct FCS_LightningSkyStrikeRuntime
{
	TWeakObjectPtr<ACharacter> Character;
	TWeakObjectPtr<ACS_LightningSkyStrikeActor> StrikeActor;
	TWeakObjectPtr<UParticleSystemComponent> RiseCascadeComp;
	TWeakObjectPtr<UNiagaraComponent> RiseNiagaraComp;
	FVector StartLocation = FVector::ZeroVector;
	float SavedGravityScale = 1.f;
	uint8 SavedMovementMode = 0;
	bool bMovementModified = false;
	bool bHasLocked = false;
	bool bHasLanded = false;
	float Elapsed = 0.f;
};

/**
 * 天雷：缓慢升空 → 到顶锁定圈并悬停 → 停留结束后落回。
 * 落雷由 Actor 的 LockDelay 单独计时，可与悬停重叠。
 * 升空期间可挂身周小闪电（Cascade / Niagara 双槽）。
 */
UCLASS(meta = (DisplayName = "天雷落击"))
class CUBE_SKILL_API UCS_LightningSkyStrikeNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UCS_LightningSkyStrikeNotifyState();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 选 BP（父类 ACS_LightningSkyStrikeActor）；留空用 C++ 基类。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike")
	TSubclassOf<ACS_LightningSkyStrikeActor> SkyStrikeActorClass;

	/** 升空到最高点的时间（秒）。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike", meta = (ClampMin = "0.01", Units = "s"))
	float RiseDuration = 1.f;

	/**
	 * 到达最高点后的悬停等待（秒），可在 Montage 通知 Details 里改。
	 * 建议 Notify 总时长 ≥ RiseDuration + HoverHoldDuration。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike", meta = (ClampMin = "0.0", Units = "s"))
	float HoverHoldDuration = 1.f;

	/** 相对起点抬升高度（cm）。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike", meta = (ClampMin = "0.0", Units = "cm"))
	float HoverHeight = 350.f;

	/** 升空身周小闪电 · Cascade（如 P_ky_lightning1）。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX")
	TObjectPtr<UParticleSystem> RiseCascadeFX;

	/** 升空身周小闪电 · Niagara（如 NS_Lightning_01a）。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX")
	TObjectPtr<UNiagaraSystem> RiseFX;

	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX", meta = (ClampMin = "0.01"))
	float RiseFXScale = 1.f;

	/** 挂点骨骼/插槽；空则挂在 Mesh 根上。 */
	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX")
	FName RiseFXSocketName;

	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX")
	FVector RiseFXLocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "CS|SkyStrike|RiseFX")
	FRotator RiseFXRotationOffset = FRotator::ZeroRotator;

private:
	void BeginRise(ACharacter* Character, FCS_LightningSkyStrikeRuntime& State) const;
	void ApplyRiseLocation(ACharacter* Character, const FCS_LightningSkyStrikeRuntime& State, float Alpha) const;
	void RestoreAndLand(ACharacter* Character, FCS_LightningSkyStrikeRuntime& State) const;
	void StartRiseBodyFX(USkeletalMeshComponent* MeshComp, FCS_LightningSkyStrikeRuntime& State) const;
	void StopRiseBodyFX(FCS_LightningSkyStrikeRuntime& State) const;
	AActor* FindFollowTarget(ACharacter* Character) const;

	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FCS_LightningSkyStrikeRuntime> ActiveStates;
};
