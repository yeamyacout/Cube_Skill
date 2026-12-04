#include "Projectile/CS_LightningArcProjectile.h"

#include "Camera/CS_FireWallExplosionCameraShake.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/SphereComponent.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

ACS_LightningArcProjectile::ACS_LightningArcProjectile()
{
	PrimaryActorTick.bCanEverTick = false;

	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionComponent"));
	CollisionComponent->InitSphereRadius(20.f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionComponent->SetGenerateOverlapEvents(true);
	// ProjectileMovement 要求根组件可移动
	CollisionComponent->SetMobility(EComponentMobility::Movable);
	SetRootComponent(CollisionComponent);

	ProjectileMovementComponent = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovementComponent"));
	ProjectileMovementComponent->InitialSpeed = 1800.f;
	ProjectileMovementComponent->MaxSpeed = 1800.f;
	ProjectileMovementComponent->ProjectileGravityScale = 0.f;
	ProjectileMovementComponent->bRotationFollowsVelocity = true;

	HitCameraShake = UCS_FireWallExplosionCameraShake::StaticClass();
}

void ACS_LightningArcProjectile::BeginPlay()
{
	Super::BeginPlay();

	const FVector BodyScale(FMath::Max(BodyFXScale, 0.01f));
	const FVector TrailScale(FMath::Max(TrailFXScale, 0.01f));

	if (BodyCascadeFX)
	{
		if (UParticleSystemComponent* Comp = UGameplayStatics::SpawnEmitterAttached(
			BodyCascadeFX,
			CollisionComponent,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true))
		{
			Comp->SetRelativeScale3D(BodyScale);
		}
	}

	if (BodyFX)
	{
		if (UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			BodyFX,
			CollisionComponent,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true,
			true))
		{
			Comp->SetRelativeScale3D(BodyScale);
		}
	}

	if (TrailCascadeFX)
	{
		if (UParticleSystemComponent* Comp = UGameplayStatics::SpawnEmitterAttached(
			TrailCascadeFX,
			CollisionComponent,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true))
		{
			Comp->SetRelativeScale3D(TrailScale);
		}
	}

	if (TrailFX)
	{
		if (UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			TrailFX,
			CollisionComponent,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true,
			true))
		{
			Comp->SetRelativeScale3D(TrailScale);
		}
	}
}

void ACS_LightningArcProjectile::LaunchInDirection(const FVector& WorldDirection)
{
	const FVector Direction = WorldDirection.GetSafeNormal();
	if (Direction.IsNearlyZero() || !ProjectileMovementComponent)
	{
		return;
	}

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

void ACS_LightningArcProjectile::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	if (!IsValid(OtherActor) || OtherActor == this || OtherActor == GetOwner() || OtherActor == GetInstigator())
	{
		return;
	}

	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor);
	if (!IsValid(Player))
	{
		return;
	}

	if (Damage > 0.f)
	{
		UGameplayStatics::ApplyDamage(Player, Damage, GetInstigatorController(), this, nullptr);
	}

	// 被电弧打到：镜头前起电弧，命中一次刷新时长。
	// 放在伤害判定之外：表现不该依赖伤害数值是否大于 0。
	UCS_ScreenEffectComponent::AddExposureTo(Player, CSTag::CSStatus::Lightning);

	const FVector HitScale(FMath::Max(HitFXScale, 0.01f));
	const FVector HitLoc = GetActorLocation();
	const FRotator HitRot = GetActorRotation();

	// 命中特效在世界坐标生成，避免跟着投射物一起销毁
	if (HitCascadeFX)
	{
		UGameplayStatics::SpawnEmitterAtLocation(
			this,
			HitCascadeFX,
			HitLoc,
			HitRot,
			HitScale,
			true,
			EPSCPoolMethod::None,
			true);
	}

	if (HitFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			this,
			HitFX,
			HitLoc,
			HitRot,
			HitScale,
			true,
			true,
			ENCPoolMethod::None,
			true);
	}

	if (HitCameraShake)
	{
		UGameplayStatics::PlayWorldCameraShake(
			this,
			HitCameraShake,
			HitLoc,
			CameraShakeInnerRadius,
			FMath::Max(CameraShakeOuterRadius, CameraShakeInnerRadius),
			FMath::Max(CameraShakeScale, 0.f),
			false);
	}

	Destroy();
}
