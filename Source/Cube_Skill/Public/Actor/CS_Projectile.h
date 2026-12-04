// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_Projectile.generated.h"

class UProjectileMovementComponent;
class UParticleSystem;
class UCameraShakeBase;

UCLASS()
class CUBE_SKILL_API ACS_Projectile : public AActor
{
	GENERATED_BODY()

public:
	ACS_Projectile();
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	/** 按世界方向发射。速度用组件上的 InitialSpeed，蓝图里调过的速度继续生效。 */
	void LaunchInDirection(const FVector& WorldDirection);
	
	
	UPROPERTY(EditAnywhere , BlueprintReadOnly , Category = "CS|Damage" , meta =(ExposeOnSpawn , ClampMin = "0.0"))
	float Damage{20.f};

	/** 命中时在原地播放。投射物马上销毁，特效不能挂在它身上，否则粒子会一起消失。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Projectile")
	TObjectPtr<UParticleSystem> ExplosionEffect;

	/**
	 * 砸到玩家时给玩家相机一次的震动。
	 *
	 * 用 APlayerCameraManager::StartCameraShake 直接对本地玩家播，
	 * 不走 PlayWorldCameraShake —— 那个按距离衰减，
	 * 而火球必然砸在玩家身上，不需要削弱。
	 * 留空则命中不震。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Camera")
	TSubclassOf<UCameraShakeBase> HitCameraShake;

	/**
	 * 震动强度倍率（1 = 资产原始强度）。
	 *
	 * 默认 0.5：火球比火墙合拢爆炸轻，用同一个 shake 但压一半强度。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Camera", meta = (ClampMin = "0.0"))
	float HitCameraShakeScale = 0.5f;
	
protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovementComponent;

};
