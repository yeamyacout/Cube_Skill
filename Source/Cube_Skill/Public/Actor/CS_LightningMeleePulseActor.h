#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_LightningMeleePulseActor.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class UParticleSystem;
class UParticleSystemComponent;
class USceneComponent;

/**
 * 近身雷电脉冲：从敌人中心半径 0→PulseRadius 短时扩张，圈内玩家只伤一次。
 * Cascade / Niagara 双槽，谁配播谁。
 */
UCLASS()
class CUBE_SKILL_API ACS_LightningMeleePulseActor : public AActor
{
	GENERATED_BODY()

public:
	ACS_LightningMeleePulseActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse|Damage", meta = (ClampMin = "0.0"))
	float Damage = 20.f;

	/** 扩张结束时的最大半径（cm）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse", meta = (ClampMin = "1.0", Units = "cm"))
	float PulseRadius = 300.f;

	/** 从 0 扩到 PulseRadius 的时长（秒）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse", meta = (ClampMin = "0.01", Units = "s"))
	float ExpandDuration = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse|FX")
	TObjectPtr<UParticleSystem> PulseCascadeFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse|FX")
	TObjectPtr<UNiagaraSystem> PulseFX;

	/**
	 * 特效相对「半径/100」的额外缩放。
	 * 最终 Scale ≈ (CurrentRadius / 100) * PulseFXScale。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Pulse|FX", meta = (ClampMin = "0.01"))
	float PulseFXScale = 1.f;

protected:
	void ApplyFXScale(float CurrentRadius);
	void DamagePlayersInRadius(float CurrentRadius);
	bool IsPlayerVictim(const AActor* OtherActor) const;

	UPROPERTY(VisibleAnywhere, Category = "CS|Pulse")
	TObjectPtr<USceneComponent> PulseRoot;

	UPROPERTY(Transient)
	TObjectPtr<UParticleSystemComponent> ActiveCascadeFX;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveNiagaraFX;

	float Elapsed = 0.f;
	bool bFinished = false;

	/** 本波已伤过的玩家，扩张全程只扣一次。 */
	TSet<TWeakObjectPtr<AActor>> AlreadyDamaged;
};
