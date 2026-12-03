#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_LightningArcProjectile.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;
class UParticleSystem;
class UProjectileMovementComponent;
class USphereComponent;

/**
 * 敌人远程电弧球：自带身周/拖尾特效，命中玩家后播命中特效并销毁。
 * 每组特效都是 Cascade + Niagara 双槽，可只填一边。
 */
UCLASS()
class CUBE_SKILL_API ACS_LightningArcProjectile : public AActor
{
	GENERATED_BODY()

public:
	ACS_LightningArcProjectile();

	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	/** 按世界方向发射。速度用组件 InitialSpeed。 */
	void LaunchInDirection(const FVector& WorldDirection);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Damage", meta = (ClampMin = "0.0"))
	float Damage = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Body")
	TObjectPtr<UParticleSystem> BodyCascadeFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Body")
	TObjectPtr<UNiagaraSystem> BodyFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Body", meta = (ClampMin = "0.01"))
	float BodyFXScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Trail")
	TObjectPtr<UParticleSystem> TrailCascadeFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Trail")
	TObjectPtr<UNiagaraSystem> TrailFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Trail", meta = (ClampMin = "0.01"))
	float TrailFXScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Hit")
	TObjectPtr<UParticleSystem> HitCascadeFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Hit")
	TObjectPtr<UNiagaraSystem> HitFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|FX|Hit", meta = (ClampMin = "0.01"))
	float HitFXScale = 1.f;

	/** 命中玩家时镜头震动；默认复用火墙爆炸震动。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Camera")
	TSubclassOf<UCameraShakeBase> HitCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeInnerRadius = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeOuterRadius = 800.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeScale = 0.8f;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovementComponent;
};
