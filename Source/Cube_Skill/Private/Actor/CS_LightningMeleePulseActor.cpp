#include "Actor/CS_LightningMeleePulseActor.h"

#include "Characters/CS_PlayerCharacter.h"
#include "Components/SceneComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

ACS_LightningMeleePulseActor::ACS_LightningMeleePulseActor()
{
	PrimaryActorTick.bCanEverTick = true;

	PulseRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PulseRoot"));
	SetRootComponent(PulseRoot);
}

void ACS_LightningMeleePulseActor::BeginPlay()
{
	Super::BeginPlay();

	if (AActor* OwnerActor = GetOwner())
	{
		// 钉在敌人身上，中心跟着走；扩张相对中心往外长
		AttachToActor(OwnerActor, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		SetActorRelativeLocation(FVector::ZeroVector);
	}

	if (PulseCascadeFX)
	{
		ActiveCascadeFX = UGameplayStatics::SpawnEmitterAttached(
			PulseCascadeFX,
			PulseRoot,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true);
	}

	if (PulseFX)
	{
		ActiveNiagaraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(
			PulseFX,
			PulseRoot,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true,
			true);
	}

	ApplyFXScale(0.f);
}

void ACS_LightningMeleePulseActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bFinished)
	{
		return;
	}

	Elapsed += DeltaSeconds;
	const float Duration = FMath::Max(ExpandDuration, 0.01f);
	const float Alpha = FMath::Clamp(Elapsed / Duration, 0.f, 1.f);
	const float CurrentRadius = PulseRadius * Alpha;

	ApplyFXScale(CurrentRadius);
	DamagePlayersInRadius(CurrentRadius);

	if (Alpha >= 1.f)
	{
		bFinished = true;
		Destroy();
	}
}

void ACS_LightningMeleePulseActor::ApplyFXScale(float CurrentRadius)
{
	// 用半径驱动整体缩放，特效看起来从中心往外推开
	const float Scale = FMath::Max((CurrentRadius / 100.f) * PulseFXScale, 0.01f);
	const FVector Scale3D(Scale);

	if (ActiveCascadeFX)
	{
		ActiveCascadeFX->SetRelativeScale3D(Scale3D);
	}
	if (ActiveNiagaraFX)
	{
		ActiveNiagaraFX->SetRelativeScale3D(Scale3D);
	}
}

void ACS_LightningMeleePulseActor::DamagePlayersInRadius(float CurrentRadius)
{
	UWorld* World = GetWorld();
	if (!World || CurrentRadius <= 0.f || Damage <= 0.f)
	{
		return;
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_LightningMeleePulse), false, this);
	Params.AddIgnoredActor(this);
	if (AActor* OwnerActor = GetOwner())
	{
		Params.AddIgnoredActor(OwnerActor);
	}

	World->OverlapMultiByChannel(
		Overlaps,
		GetActorLocation(),
		FQuat::Identity,
		ECC_Pawn,
		FCollisionShape::MakeSphere(CurrentRadius),
		Params);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Other = Overlap.GetActor();
		if (!Other || AlreadyDamaged.Contains(Other) || !IsPlayerVictim(Other))
		{
			continue;
		}

		AlreadyDamaged.Add(Other);

		if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(Other))
		{
			UGameplayStatics::ApplyDamage(Player, Damage, GetInstigatorController(), GetOwner() ? GetOwner() : this, nullptr);
		}
		else
		{
			Other->TakeDamage(Damage, FDamageEvent(), GetInstigatorController(), GetOwner() ? GetOwner() : this);
		}
	}
}

bool ACS_LightningMeleePulseActor::IsPlayerVictim(const AActor* OtherActor) const
{
	if (Cast<ACS_PlayerCharacter>(OtherActor))
	{
		return true;
	}

	const APawn* Pawn = Cast<APawn>(OtherActor);
	return Pawn && Pawn->IsPlayerControlled();
}
