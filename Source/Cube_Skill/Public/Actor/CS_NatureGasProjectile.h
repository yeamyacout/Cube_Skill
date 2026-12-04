#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_NatureGasProjectile.generated.h"

class ACS_NatureGasZone;
class UProjectileMovementComponent;
class USphereComponent;
class UNiagaraComponent;
class UNiagaraSystem;

/** 毒气弹：PMC 扫掠飞行，Hit/Stop 后在落点生成毒区。 */
UCLASS()
class CUBE_SKILL_API ACS_NatureGasProjectile : public AActor
{
	GENERATED_BODY()

public:
	ACS_NatureGasProjectile();

	virtual void BeginPlay() override;

	UFUNCTION(BlueprintCallable, Category = "CS|NatureGas")
	void LaunchToward(const FVector& AimLocation);

protected:
	UFUNCTION()
	void OnSphereHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	UFUNCTION()
	void OnProjectileStop(const FHitResult& ImpactResult);

	void DestroyFromAirTimeout();
	void IgnoreActorCollision(AActor* Actor);
	bool IsIgnoredHitActor(const AActor* OtherActor) const;
	void ResumeFlight();
	void SpawnGasZoneAtHit(const FHitResult& Hit);
	FVector SnapToGround(const FVector& Location) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureGas")
	TObjectPtr<USphereComponent> CollisionSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureGas")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureGas|FX")
	TObjectPtr<UNiagaraComponent> FlightFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas|FX")
	TObjectPtr<UNiagaraSystem> FlightSystem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas")
	TSubclassOf<ACS_NatureGasZone> GasZoneClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas", meta = (ClampMin = "100.0"))
	float FlightSpeed = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureGas", meta = (ClampMin = "0.5", Units = "s"))
	float MaxAirTime = 4.f;

private:
	bool bHasLanded = false;
	FVector LaunchDir = FVector::ForwardVector;
	FTimerHandle AirTimeoutHandle;
};
