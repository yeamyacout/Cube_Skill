#include "Actor/CS_NatureRootZone.h"

#include "Characters/CS_PlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

ACS_NatureRootZone::ACS_NatureRootZone()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	ZoneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ZoneRoot"));
	SetRootComponent(ZoneRoot);

	TelegraphFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("TelegraphFX"));
	TelegraphFX->SetupAttachment(ZoneRoot);
	TelegraphFX->SetAutoActivate(false);

	ConfirmFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("ConfirmFX"));
	ConfirmFX->SetupAttachment(ZoneRoot);
	ConfirmFX->SetAutoActivate(false);
}

void ACS_NatureRootZone::BeginPlay()
{
	Super::BeginPlay();
}

void ACS_NatureRootZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopAllTimers();

	if (bRootApplied)
	{
		if (ACS_PlayerCharacter* Player = ResolvePlayer())
		{
			Player->ClearNatureRoot();
		}
		bRootApplied = false;
	}

	Super::EndPlay(EndPlayReason);
}

void ACS_NatureRootZone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	DrawDebugSphereIfEnabled();

	// 定身期间每帧清速度，防止击退/惯性把人推离。
	if (!bRootApplied)
	{
		return;
	}

	if (ACS_PlayerCharacter* Player = ResolvePlayer())
	{
		Player->ForceNatureRootHold();
	}
}

void ACS_NatureRootZone::StartZone(APawn* InPlayer, AActor* InDamageCauser)
{
	APawn* PlayerPawn = InPlayer;
	if (!IsValid(PlayerPawn))
	{
		PlayerPawn = UGameplayStatics::GetPlayerPawn(this, 0);
	}
	if (!IsValid(PlayerPawn))
	{
		Destroy();
		return;
	}

	if (ACS_PlayerCharacter* PlayerChar = Cast<ACS_PlayerCharacter>(PlayerPawn))
	{
		if (PlayerChar->IsNatureRooted())
		{
			// 已在定身中不再套第二层；通知侧也会拦，这里双保险。
			Destroy();
			return;
		}
	}

	TrackedPlayer = PlayerPawn;
	DamageCauser = InDamageCauser;

	FVector Feet = PlayerPawn->GetActorLocation();
	if (const ACharacter* AsCharacter = Cast<ACharacter>(PlayerPawn))
	{
		if (const UCapsuleComponent* Capsule = AsCharacter->GetCapsuleComponent())
		{
			Feet.Z -= Capsule->GetScaledCapsuleHalfHeight();
		}
	}

	SphereCenter = Feet;
	SetActorLocation(Feet);

	if (TelegraphSystem)
	{
		TelegraphFX->SetAsset(TelegraphSystem);
	}
	if (ConfirmSystem)
	{
		ConfirmFX->SetAsset(ConfirmSystem);
	}

	TelegraphFX->Activate(true);
	ConfirmFX->Deactivate();

	bRootApplied = false;
	// Debug 开启时预警阶段也要 Tick 画球；否则等定身再开。
	SetActorTickEnabled(bDrawDebug);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			ArmTimerHandle,
			this,
			&ACS_NatureRootZone::OnArmDelayElapsed,
			FMath::Max(0.01f, ArmDelay),
			false);
	}
}

void ACS_NatureRootZone::OnArmDelayElapsed()
{
	if (!IsPlayerOverlappingSphere())
	{
		Destroy();
		return;
	}

	ACS_PlayerCharacter* Player = ResolvePlayer();
	if (!Player || Player->IsNatureRooted())
	{
		Destroy();
		return;
	}

	if (!Player->ApplyNatureRoot(RootDuration))
	{
		Destroy();
		return;
	}

	bRootApplied = true;
	SwitchToConfirmFX();
	SetActorTickEnabled(true);

	ApplyDamageTick();

	if (UWorld* World = GetWorld())
	{
		if (DamageTickInterval < RootDuration - KINDA_SMALL_NUMBER)
		{
			World->GetTimerManager().SetTimer(
				DamageTimerHandle,
				this,
				&ACS_NatureRootZone::ApplyDamageTick,
				DamageTickInterval,
				true);
		}

		World->GetTimerManager().SetTimer(
			RootEndTimerHandle,
			this,
			&ACS_NatureRootZone::OnRootDurationElapsed,
			RootDuration,
			false);
	}
}

void ACS_NatureRootZone::OnRootDurationElapsed()
{
	StopAllTimers();

	if (bRootApplied)
	{
		if (ACS_PlayerCharacter* Player = ResolvePlayer())
		{
			Player->ClearNatureRoot();
		}
		bRootApplied = false;
	}

	SetActorTickEnabled(false);
	Destroy();
}

void ACS_NatureRootZone::ApplyDamageTick()
{
	APawn* PlayerPawn = TrackedPlayer.Get();
	AActor* Causer = DamageCauser.Get();
	if (!IsValid(PlayerPawn) || DamagePerTick <= 0.f)
	{
		return;
	}

	UGameplayStatics::ApplyDamage(
		PlayerPawn,
		DamagePerTick,
		Causer ? Causer->GetInstigatorController() : nullptr,
		Causer,
		UDamageType::StaticClass());
}

void ACS_NatureRootZone::StopAllTimers()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ArmTimerHandle);
		World->GetTimerManager().ClearTimer(RootEndTimerHandle);
		World->GetTimerManager().ClearTimer(DamageTimerHandle);
	}
}

void ACS_NatureRootZone::SwitchToConfirmFX()
{
	TelegraphFX->Deactivate();
	if (ConfirmSystem)
	{
		ConfirmFX->SetAsset(ConfirmSystem);
	}
	ConfirmFX->Activate(true);
}

bool ACS_NatureRootZone::IsPlayerOverlappingSphere() const
{
	const APawn* PlayerPawn = TrackedPlayer.Get();
	UWorld* World = GetWorld();
	if (!IsValid(PlayerPawn) || !World)
	{
		return false;
	}

	FCollisionObjectQueryParams ObjectQuery;
	ObjectQuery.AddObjectTypesToQuery(ECC_Pawn);
	// 敌人胶囊用的是自定义 Enemy 通道，只查 Pawn 会漏掉敌人
	ObjectQuery.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_NatureRootSphere), false, this);
	QueryParams.AddIgnoredActor(this);

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(
		Overlaps,
		SphereCenter,
		FQuat::Identity,
		ObjectQuery,
		FCollisionShape::MakeSphere(Radius),
		QueryParams);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		if (Overlap.GetActor() == PlayerPawn)
		{
			return true;
		}
	}
	return false;
}

void ACS_NatureRootZone::DrawDebugSphereIfEnabled() const
{
	if (!bDrawDebug)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const bool bOverlapping = IsPlayerOverlappingSphere();
	const FColor Color = bOverlapping ? FColor::Green : FColor::Red;
	DrawDebugSphere(World, SphereCenter, Radius, 24, Color, false, -1.f, 0, 2.f);
}

ACS_PlayerCharacter* ACS_NatureRootZone::ResolvePlayer() const
{
	return Cast<ACS_PlayerCharacter>(TrackedPlayer.Get());
}
