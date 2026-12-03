#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_NatureGasZone.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USphereComponent;
class ACS_PlayerCharacter;

/**
 * 自然敌人毒气残留区。
 * 球形 Overlap 只伤玩家：区内 DoT + 减速；出区后由玩家侧渐恢速度。
 */
UCLASS()
class CUBE_SKILL_API ACS_NatureGasZone : public AActor
{
	GENERATED_BODY()

public:
	ACS_NatureGasZone();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 落地生成后调用；会写黑板 GasZoneCount++（有 AI 黑板时）。 */
	UFUNCTION(BlueprintCallable, Category = "CS|NatureGas")
	void StartZone(AActor* InDamageCauser);

protected:
	UFUNCTION()
	void OnSphereBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void OnSphereEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	void ApplyDamageTick();
	void StopDamageTimer();
	void OnLifetimeElapsed();
	void AdjustGasZoneCount(int32 Delta);
	bool IsPlayerVictim(const AActor* OtherActor) const;
	ACS_PlayerCharacter* ResolveOverlappingPlayer() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureGas")
	TObjectPtr<USphereComponent> DamageSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureGas|FX")
	TObjectPtr<UNiagaraComponent> GasFX;

	/** 留空则不播；蓝图里配 Niagara。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|FX")
	TObjectPtr<UNiagaraSystem> GasSystem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas", meta = (ClampMin = "10.0", Units = "cm"))
	float Radius = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas", meta = (ClampMin = "0.1", Units = "s"))
	float Lifetime = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|Damage", meta = (ClampMin = "0.0"))
	float DamagePerTick = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|Damage", meta = (ClampMin = "0.05", Units = "s"))
	float TickInterval = 0.5f;

	/** 0.5 = 半速；与敌人 ApplySlowEffect 同约定。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|Slow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SlowRatio = 0.4f;

	/** 出区后渐恢到原速所需时间。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|Slow", meta = (ClampMin = "0.0", Units = "s"))
	float SlowRecoverySeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|Debug")
	bool bDrawDebug = true;

	TWeakObjectPtr<AActor> DamageCauser;
	TWeakObjectPtr<AActor> OverlappingPlayer;
	bool bCountedOnBlackboard = false;

	FTimerHandle DamageTimerHandle;
	FTimerHandle LifetimeTimerHandle;
};
