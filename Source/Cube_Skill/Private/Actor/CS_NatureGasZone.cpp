#include "Actor/CS_NatureGasZone.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/SphereComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

ACS_NatureGasZone::ACS_NatureGasZone()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	DamageSphere = CreateDefaultSubobject<USphereComponent>(TEXT("DamageSphere"));
	SetRootComponent(DamageSphere);
	DamageSphere->InitSphereRadius(Radius);
	DamageSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	DamageSphere->SetCollisionObjectType(ECC_WorldDynamic);
	DamageSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	DamageSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	DamageSphere->SetGenerateOverlapEvents(true);
	DamageSphere->SetMobility(EComponentMobility::Movable);

	GasFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("GasFX"));
	GasFX->SetupAttachment(DamageSphere);
	GasFX->SetAutoActivate(false);

	// 兜底地面雾；蓝图 GasSystem 可覆盖。
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> GasFinder(
		TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Area1.NS_Free_Magic_Area1"));
	if (GasFinder.Succeeded())
	{
		GasSystem = GasFinder.Object;
	}
}

void ACS_NatureGasZone::BeginPlay()
{
	Super::BeginPlay();

	DamageSphere->SetSphereRadius(Radius);
	DamageSphere->OnComponentBeginOverlap.AddDynamic(this, &ACS_NatureGasZone::OnSphereBeginOverlap);
	DamageSphere->OnComponentEndOverlap.AddDynamic(this, &ACS_NatureGasZone::OnSphereEndOverlap);
}

void ACS_NatureGasZone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bDrawDebug)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		const bool bHasPlayer = OverlappingPlayer.IsValid();
		DrawDebugSphere(
			World,
			GetActorLocation(),
			Radius,
			24,
			bHasPlayer ? FColor::Green : FColor::Yellow,
			false,
			-1.f,
			0,
			2.f);
	}
}

void ACS_NatureGasZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopDamageTimer();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LifetimeTimerHandle);
	}

	if (ACS_PlayerCharacter* Player = ResolveOverlappingPlayer())
	{
		Player->ExitNatureGasSlow(SlowRecoverySeconds);
		OverlappingPlayer.Reset();
	}

	if (bCountedOnBlackboard)
	{
		AdjustGasZoneCount(-1);
		bCountedOnBlackboard = false;
	}

	Super::EndPlay(EndPlayReason);
}

void ACS_NatureGasZone::StartZone(AActor* InDamageCauser)
{
	DamageCauser = InDamageCauser;

	DamageSphere->SetSphereRadius(Radius);

	// 特效贴在毒区原点（地面落点），避免蓝图里残留的 RelativeLocation 把圈抬到空中。
	if (GasFX)
	{
		GasFX->SetRelativeLocation(FVector::ZeroVector);
		GasFX->SetRelativeRotation(FRotator::ZeroRotator);
	}

	if (GasSystem)
	{
		GasFX->SetAsset(GasSystem);
	}
	if (GasFX->GetAsset())
	{
		GasFX->Activate(true);
	}

	AdjustGasZoneCount(+1);
	bCountedOnBlackboard = true;

	SetActorTickEnabled(bDrawDebug);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			LifetimeTimerHandle,
			this,
			&ACS_NatureGasZone::OnLifetimeElapsed,
			FMath::Max(0.1f, Lifetime),
			false);

		// 生成时玩家可能已站在球内，手动扫一次重叠。
		TArray<AActor*> Overlaps;
		DamageSphere->GetOverlappingActors(Overlaps, APawn::StaticClass());
		for (AActor* Actor : Overlaps)
		{
			if (IsPlayerVictim(Actor))
			{
				OnSphereBeginOverlap(DamageSphere, Actor, nullptr, 0, false, FHitResult());
				break;
			}
		}
	}
}

void ACS_NatureGasZone::OnSphereBeginOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (!IsPlayerVictim(OtherActor) || DamagePerTick <= 0.f)
	{
		return;
	}

	OverlappingPlayer = OtherActor;

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor))
	{
		Player->EnterNatureGasSlow(SlowRatio);
	}

	UWorld* World = GetWorld();
	if (!World || World->GetTimerManager().IsTimerActive(DamageTimerHandle))
	{
		return;
	}

	// 只 DoT：进区不立刻跳伤，等第一个间隔。
	World->GetTimerManager().SetTimer(
		DamageTimerHandle,
		this,
		&ACS_NatureGasZone::ApplyDamageTick,
		TickInterval,
		true);
}

void ACS_NatureGasZone::OnSphereEndOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	if (!IsPlayerVictim(OtherActor))
	{
		return;
	}

	if (OverlappingPlayer.Get() == OtherActor)
	{
		OverlappingPlayer.Reset();
	}

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor))
	{
		Player->ExitNatureGasSlow(SlowRecoverySeconds);
	}

	StopDamageTimer();
}

void ACS_NatureGasZone::ApplyDamageTick()
{
	AActor* PlayerActor = OverlappingPlayer.Get();
	if (!IsValid(PlayerActor) || DamagePerTick <= 0.f)
	{
		StopDamageTimer();
		return;
	}

	AActor* Causer = DamageCauser.Get();
	UGameplayStatics::ApplyDamage(
		PlayerActor,
		DamagePerTick,
		Causer ? Causer->GetInstigatorController() : GetInstigatorController(),
		Causer ? Causer : this,
		nullptr);
}

void ACS_NatureGasZone::StopDamageTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageTimerHandle);
	}
}

void ACS_NatureGasZone::OnLifetimeElapsed()
{
	Destroy();
}

void ACS_NatureGasZone::AdjustGasZoneCount(int32 Delta)
{
	AActor* Source = DamageCauser.Get();
	if (!Source)
	{
		Source = GetOwner();
	}
	if (!Source)
	{
		Source = GetInstigator();
	}

	APawn* SourcePawn = Cast<APawn>(Source);
	if (!SourcePawn && Source)
	{
		SourcePawn = Source->GetInstigator();
	}
	if (!SourcePawn)
	{
		return;
	}

	AAIController* AI = Cast<AAIController>(SourcePawn->GetController());
	UBlackboardComponent* BB = AI ? AI->GetBlackboardComponent() : nullptr;
	if (!BB)
	{
		return;
	}

	static const FName GasZoneCountName(TEXT("GasZoneCount"));
	const int32 Current = BB->GetValueAsInt(GasZoneCountName);
	BB->SetValueAsInt(GasZoneCountName, FMath::Max(0, Current + Delta));
}

bool ACS_NatureGasZone::IsPlayerVictim(const AActor* OtherActor) const
{
	const APawn* AsPawn = Cast<APawn>(OtherActor);
	return AsPawn && AsPawn->IsPlayerControlled() && Cast<ACS_PlayerCharacter>(OtherActor) != nullptr;
}

ACS_PlayerCharacter* ACS_NatureGasZone::ResolveOverlappingPlayer() const
{
	return Cast<ACS_PlayerCharacter>(OverlappingPlayer.Get());
}
