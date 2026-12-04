// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_Projectile.h"

#include "Camera/CS_FireWallExplosionCameraShake.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"


ACS_Projectile::ACS_Projectile()
{
	PrimaryActorTick.bCanEverTick = false;
	
	ProjectileMovementComponent = CreateDefaultSubobject<UProjectileMovementComponent>("ProjectileMovementComponent");

	// 复用火墙合拢用的那个短促 shake，火球命中时靠 HitCameraShakeScale 压到一半强度。
	HitCameraShake = UCS_FireWallExplosionCameraShake::StaticClass();
}

void ACS_Projectile::LaunchInDirection(const FVector& WorldDirection)
{
	const FVector Direction = WorldDirection.GetSafeNormal();
	if (Direction.IsNearlyZero() || !ProjectileMovementComponent)
	{
		return;
	}

	// 组件初始化时会把默认的本地 X 轴速度转到生成旋转上。这里改成瞄准方向，手上插槽的朝向就不再决定弹道。
	SetActorRotation(Direction.Rotation());

	const float Speed = ProjectileMovementComponent->InitialSpeed > 0.f
		? ProjectileMovementComponent->InitialSpeed
		: ProjectileMovementComponent->Velocity.Size();
	if (Speed <= 0.f)
	{
		return;
	}

	ProjectileMovementComponent->Velocity = Direction * Speed;
	ProjectileMovementComponent->UpdateComponentVelocity();
}

void ACS_Projectile::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	// 出生时会和发射者重叠。发射者不是这次要打的目标。
	if (!IsValid(OtherActor) || OtherActor == this || OtherActor == GetOwner() || OtherActor == GetInstigator())
	{
		return;
	}

	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor);
	if (!IsValid(Player))
	{
		return;
	}

	// 和近战同一条路径，玩家的 HealthComponent 在 OnTakeAnyDamage 里扣血。
	if (Damage > 0.f)
	{
		UGameplayStatics::ApplyDamage(Player, Damage, GetInstigatorController(), this, nullptr);
	}

	// 砸到玩家：屏幕两侧起火焰，残留一会儿再淡出。
	UCS_ScreenEffectComponent::AddExposureTo(Player, CSTag::CSStatus::Fire);

	// 命中即震屏：直接对本地玩家相机管理器播，满强度 × Scale，不做距离衰减。
	// 放在 Destroy 之前，本帧内就把震动发出去。
	if (HitCameraShake)
	{
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		{
			if (APlayerCameraManager* CameraManager = PC->PlayerCameraManager)
			{
				CameraManager->StartCameraShake(HitCameraShake, FMath::Max(HitCameraShakeScale, 0.f));
			}
		}
	}

	// 先在当前位置单独生成。销毁投射物时粒子不会跟着没掉。
	if (IsValid(ExplosionEffect))
	{
		UGameplayStatics::SpawnEmitterAtLocation(
			this,
			ExplosionEffect,
			GetActorLocation(),
			GetActorRotation(),
			FVector(1.f),
			true,
			EPSCPoolMethod::None,
			true);
	}

	// 人还站在重叠体积里时，这个回调会反复进来。命中后销毁，保证只扣一次。
	Destroy();
}


void ACS_Projectile::BeginPlay()
{
	Super::BeginPlay();
	
}

