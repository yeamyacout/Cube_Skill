#include "Actor/CS_LightningSkyStrikeActor.h"

#include "Camera/CS_FireWallExplosionCameraShake.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

ACS_LightningSkyStrikeActor::ACS_LightningSkyStrikeActor()
{
	PrimaryActorTick.bCanEverTick = true;

	StrikeRoot = CreateDefaultSubobject<USceneComponent>(TEXT("StrikeRoot"));
	SetRootComponent(StrikeRoot);

	TelegraphMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TelegraphMesh"));
	TelegraphMesh->SetupAttachment(StrikeRoot);
	TelegraphMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TelegraphMesh->SetCastShadow(false);
	TelegraphMesh->SetRelativeRotation(FRotator(0.f, 0.f, 0.f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneFinder(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (PlaneFinder.Succeeded())
	{
		TelegraphMesh->SetStaticMesh(PlaneFinder.Object);
	}

	// 预警双槽：Cascade / Niagara 谁配了播谁
	TelegraphCascadeFX = CreateDefaultSubobject<UParticleSystemComponent>(TEXT("TelegraphCascadeFX"));
	TelegraphCascadeFX->SetupAttachment(StrikeRoot);
	TelegraphCascadeFX->bAutoActivate = false;
	TelegraphCascadeFX->SetTemplate(nullptr);

	TelegraphFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("TelegraphFX"));
	TelegraphFX->SetupAttachment(StrikeRoot);
	TelegraphFX->SetAutoActivate(false);

	StrikeCameraShake = UCS_FireWallExplosionCameraShake::StaticClass();
}

void ACS_LightningSkyStrikeActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyTelegraphScale();
	SetTelegraphHighlight(false);
	ActivateTelegraphFX();
}

void ACS_LightningSkyStrikeActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearTimers();
	Super::EndPlay(EndPlayReason);
}

void ACS_LightningSkyStrikeActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bFollowing && !bLocked)
	{
		UpdateFollowLocation();
	}
}

void ACS_LightningSkyStrikeActor::StartFollowing(AActor* InTarget)
{
	FollowTarget = InTarget;
	bFollowing = InTarget != nullptr;
	bLocked = false;
	bStrikeExecuted = false;
	SetTelegraphHighlight(false);
	ApplyTelegraphScale();
	ActivateTelegraphFX();

	if (bFollowing)
	{
		UpdateFollowLocation();
	}
}

void ACS_LightningSkyStrikeActor::LockAndArm()
{
	if (bLocked || bStrikeExecuted)
	{
		return;
	}

	// 锁定前再采一次脚底，避免升空最后一帧圈还在旧位置
	if (bFollowing)
	{
		UpdateFollowLocation();
	}

	LockedLocation = GetActorLocation();
	bFollowing = false;
	bLocked = true;
	SetTelegraphHighlight(true);

	UWorld* World = GetWorld();
	if (!World)
	{
		ExecuteStrike();
		return;
	}

	World->GetTimerManager().ClearTimer(LockTimerHandle);
	World->GetTimerManager().SetTimer(
		LockTimerHandle,
		this,
		&ACS_LightningSkyStrikeActor::ExecuteStrike,
		FMath::Max(LockDelay, 0.f),
		false);
}

void ACS_LightningSkyStrikeActor::CancelStrike()
{
	ClearTimers();
	Destroy();
}

void ACS_LightningSkyStrikeActor::UpdateFollowLocation()
{
	AActor* Target = FollowTarget.Get();
	UWorld* World = GetWorld();
	if (!Target || !World)
	{
		return;
	}

	const FVector Start = Target->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	const FVector End = Start - FVector(0.f, 0.f, GroundTraceDistance);

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_SkyStrikeGround), false, this);
	Params.AddIgnoredActor(Target);
	Params.AddIgnoredActor(this);

	FVector GroundPoint = Target->GetActorLocation();
	GroundPoint.Z -= 90.f;
	if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		GroundPoint = Hit.ImpactPoint;
	}

	GroundPoint.Z += GroundOffset;
	SetActorLocation(GroundPoint);
}

void ACS_LightningSkyStrikeActor::ApplyTelegraphScale()
{
	const float Highlight = bLocked ? HighlightScaleMultiplier : 1.f;

	if (TelegraphMesh)
	{
		const float Base = FMath::Max(TelegraphMeshBaseSize, 1.f);
		const float Uniform = (StrikeRadius * 2.f) / Base;
		TelegraphMesh->SetWorldScale3D(FVector(Uniform * Highlight, Uniform * Highlight, 1.f));
		TelegraphMesh->SetVisibility(bShowTelegraphMesh);
	}

	// 预警 FX：以 100cm 为 1.0 基准，再乘 TelegraphFXScale / 锁定高亮
	const float FxUniform = FMath::Max((StrikeRadius / 100.f) * TelegraphFXScale * Highlight, 0.01f);
	const FVector FxScale(FxUniform, FxUniform, FxUniform);
	if (TelegraphCascadeFX)
	{
		TelegraphCascadeFX->SetRelativeScale3D(FxScale);
	}
	if (TelegraphFX)
	{
		TelegraphFX->SetRelativeScale3D(FxScale);
		// 部分 Niagara 用 User 参数控半径；没有该参数时会被忽略
		TelegraphFX->SetFloatParameter(TEXT("Radius"), StrikeRadius);
		TelegraphFX->SetFloatParameter(TEXT("RadiusScale"), FxUniform);
	}
}

void ACS_LightningSkyStrikeActor::ActivateTelegraphFX()
{
	ApplyTelegraphScale();

	if (TelegraphCascadeFX && TelegraphCascadeFX->Template)
	{
		TelegraphCascadeFX->Activate(true);
	}

	if (TelegraphFX && TelegraphFX->GetAsset())
	{
		TelegraphFX->Activate(true);
	}
}

void ACS_LightningSkyStrikeActor::SetTelegraphHighlight(bool bHighlight)
{
	ApplyTelegraphScale();
	if (TelegraphFX)
	{
		TelegraphFX->SetBoolParameter(TEXT("Locked"), bHighlight);
	}
}

void ACS_LightningSkyStrikeActor::ExecuteStrike()
{
	if (bStrikeExecuted)
	{
		return;
	}
	bStrikeExecuted = true;
	bFollowing = false;

	UWorld* World = GetWorld();
	const FVector StrikeLocation = bLocked ? LockedLocation : GetActorLocation();
	const float FXScale = FMath::Max(StrikeFXScale, 0.01f);

	// 落雷双槽：Cascade / Niagara 谁配了播谁，都能配就一起播
	if (StrikeCascadeFX && World)
	{
		UGameplayStatics::SpawnEmitterAtLocation(
			World,
			StrikeCascadeFX,
			StrikeLocation,
			FRotator::ZeroRotator,
			FVector(FXScale),
			true);
	}

	if (StrikeFX && World)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			StrikeFX,
			StrikeLocation,
			FRotator::ZeroRotator,
			FVector(FXScale),
			true,
			true);
	}

	if (StrikeCameraShake && World)
	{
		UGameplayStatics::PlayWorldCameraShake(
			World,
			StrikeCameraShake,
			StrikeLocation,
			CameraShakeInnerRadius,
			FMath::Max(CameraShakeOuterRadius, CameraShakeInnerRadius),
			FMath::Max(CameraShakeScale, 0.f),
			false);
	}

	TArray<FOverlapResult> Overlaps;
	if (World)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_SkyStrikeDamage), false, this);
		Params.AddIgnoredActor(this);
		if (AActor* OwnerActor = GetOwner())
		{
			Params.AddIgnoredActor(OwnerActor);
		}

		World->OverlapMultiByChannel(
			Overlaps,
			StrikeLocation,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeSphere(StrikeRadius),
			Params);
	}

	TSet<AActor*> Damaged;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Other = Overlap.GetActor();
		if (!Other || Damaged.Contains(Other) || !IsPlayerVictim(Other))
		{
			continue;
		}

		Damaged.Add(Other);
		Other->TakeDamage(
			StrikeDamage,
			FDamageEvent(),
			GetInstigatorController(),
			GetOwner() ? GetOwner() : this);

		// 被天雷劈到：镜头前起电弧，命中一次刷新时长。
		// 和上面的伤害判定用同一个 IsPlayerVictim，避免只认 ACS_PlayerCharacter 而漏判。
		if (IsPlayerVictim(Other))
		{
			UCS_ScreenEffectComponent::AddExposureTo(Other, CSTag::CSStatus::Lightning);
		}
	}

	if (World)
	{
		// Destroy 有默认参数，不能直接 CreateUObject 绑成员函数指针
		World->GetTimerManager().SetTimer(
			DestroyTimerHandle,
			FTimerDelegate::CreateLambda([WeakThis = TWeakObjectPtr<ACS_LightningSkyStrikeActor>(this)]()
			{
				if (ACS_LightningSkyStrikeActor* Self = WeakThis.Get())
				{
					Self->Destroy();
				}
			}),
			DestroyAfterStrikeDelay,
			false);
	}
	else
	{
		Destroy();
	}
}

void ACS_LightningSkyStrikeActor::ClearTimers()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LockTimerHandle);
		World->GetTimerManager().ClearTimer(DestroyTimerHandle);
	}
}

bool ACS_LightningSkyStrikeActor::IsPlayerVictim(const AActor* OtherActor) const
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	return Pawn && Pawn->IsPlayerControlled();
}
