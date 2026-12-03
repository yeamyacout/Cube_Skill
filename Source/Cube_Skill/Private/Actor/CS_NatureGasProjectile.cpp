#include "Actor/CS_NatureGasProjectile.h"

#include "Actor/CS_NatureGasZone.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Logging/LogMacros.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogNatureGasProjectile, Log, All);

namespace NatureGasProjectileLog
{
	static FString ActorLabel(const AActor* Actor)
	{
		if (!Actor)
		{
			return TEXT("<null>");
		}
		return FString::Printf(TEXT("%s(%s)"), *Actor->GetName(), *Actor->GetClass()->GetName());
	}

	static FString CompLabel(const UPrimitiveComponent* Comp)
	{
		if (!Comp)
		{
			return TEXT("<null>");
		}
		return FString::Printf(
			TEXT("%s[obj=%d]"),
			*Comp->GetName(),
			static_cast<int32>(Comp->GetCollisionObjectType()));
	}
}

ACS_NatureGasProjectile::ACS_NatureGasProjectile()
{
	// 与 CS_CubeProjectile 一致：碰撞靠 Hit 事件，不用 Tick
	PrimaryActorTick.bCanEverTick = false;

	CollisionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionSphere"));
	SetRootComponent(CollisionSphere);
	CollisionSphere->InitSphereRadius(18.f);
	CollisionSphere->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	// 对齐方块弹：默认挡一切，再单独忽略相机/可视/玩家通道，避免地面不是 WorldStatic 时穿地无毒
	CollisionSphere->SetCollisionResponseToAllChannels(ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	CollisionSphere->SetNotifyRigidBodyCollision(true);
	CollisionSphere->SetGenerateOverlapEvents(false);
	CollisionSphere->SetMobility(EComponentMobility::Movable);

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionSphere;
	ProjectileMovement->bAutoActivate = false;
	ProjectileMovement->InitialSpeed = 0.f;
	ProjectileMovement->MaxSpeed = 0.f;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->ProjectileGravityScale = 0.f;
	// Bounce+弹性0：避免第一次碰撞就把 UpdatedComponent 置空导致无法续飞
	ProjectileMovement->bShouldBounce = true;
	ProjectileMovement->Bounciness = 0.f;
	ProjectileMovement->Friction = 0.f;
	ProjectileMovement->bSweepCollision = true;
	ProjectileMovement->bInitialVelocityInLocalSpace = false;
	ProjectileMovement->bForceSubStepping = true;
	ProjectileMovement->MaxSimulationTimeStep = 0.05f;

	FlightFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("FlightFX"));
	FlightFX->SetupAttachment(CollisionSphere);
	FlightFX->SetAutoActivate(false);

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> FlightFinder(
		TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Projectile1.NS_Free_Magic_Projectile1"));
	if (FlightFinder.Succeeded())
	{
		FlightSystem = FlightFinder.Object;
	}

	static ConstructorHelpers::FClassFinder<ACS_NatureGasZone> ZoneFinder(
		TEXT("/Game/Projectile/Enemy/BP_NatureGasZone"));
	if (ZoneFinder.Succeeded())
	{
		GasZoneClass = ZoneFinder.Class;
	}
}

void ACS_NatureGasProjectile::BeginPlay()
{
	Super::BeginPlay();

	UE_LOG(LogNatureGasProjectile, Display,
		TEXT("[GasProj] BeginPlay self=%s loc=%s owner=%s instigator=%s"),
		*GetName(),
		*GetActorLocation().ToCompactString(),
		*NatureGasProjectileLog::ActorLabel(GetOwner()),
		*NatureGasProjectileLog::ActorLabel(GetInstigator()));

	IgnoreActorCollision(GetOwner());
	if (GetInstigator() != GetOwner())
	{
		IgnoreActorCollision(GetInstigator());
	}
	IgnoreActorCollision(UGameplayStatics::GetPlayerPawn(this, 0));

	CollisionSphere->OnComponentHit.AddDynamic(this, &ACS_NatureGasProjectile::OnSphereHit);
	ProjectileMovement->OnProjectileStop.AddDynamic(this, &ACS_NatureGasProjectile::OnProjectileStop);

	if (FlightSystem)
	{
		FlightFX->SetAsset(FlightSystem);
	}
	if (FlightFX->GetAsset())
	{
		FlightFX->Activate(true);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			AirTimeoutHandle,
			this,
			&ACS_NatureGasProjectile::DestroyFromAirTimeout,
			MaxAirTime,
			false);
	}
}

void ACS_NatureGasProjectile::IgnoreActorCollision(AActor* Actor)
{
	if (!IsValid(Actor) || !CollisionSphere)
	{
		return;
	}

	CollisionSphere->IgnoreActorWhenMoving(Actor, true);

	TArray<UPrimitiveComponent*> Prims;
	Actor->GetComponents<UPrimitiveComponent>(Prims);
	for (UPrimitiveComponent* Prim : Prims)
	{
		if (Prim && Prim != CollisionSphere)
		{
			CollisionSphere->IgnoreComponentWhenMoving(Prim, true);
		}
	}

	if (APawn* AsPawn = Cast<APawn>(Actor))
	{
		if (AController* Ctrl = AsPawn->GetController())
		{
			TArray<UPrimitiveComponent*> CtrlPrims;
			Ctrl->GetComponents<UPrimitiveComponent>(CtrlPrims);
			for (UPrimitiveComponent* Prim : CtrlPrims)
			{
				if (Prim)
				{
					CollisionSphere->IgnoreComponentWhenMoving(Prim, true);
				}
			}
		}
	}
}

bool ACS_NatureGasProjectile::IsIgnoredHitActor(const AActor* OtherActor) const
{
	// 无 Actor 的阻挡面（部分关卡几何）应视为落地，不能当忽略
	if (!OtherActor)
	{
		return false;
	}

	if (OtherActor == GetOwner() || OtherActor == GetInstigator())
	{
		return true;
	}

	if (const APawn* OtherPawn = Cast<APawn>(OtherActor))
	{
		if (OtherPawn->IsPlayerControlled())
		{
			return true;
		}
	}

	return false;
}

void ACS_NatureGasProjectile::ResumeFlight()
{
	if (!ProjectileMovement || bHasLanded)
	{
		return;
	}

	UE_LOG(LogNatureGasProjectile, Display,
		TEXT("[GasProj] ResumeFlight loc=%s vel=%s"),
		*GetActorLocation().ToCompactString(),
		*(LaunchDir * FlightSpeed).ToCompactString());

	ProjectileMovement->SetUpdatedComponent(CollisionSphere);
	ProjectileMovement->bSimulationEnabled = true;
	ProjectileMovement->SetComponentTickEnabled(true);
	ProjectileMovement->Activate(true);
	ProjectileMovement->InitialSpeed = 0.f;
	ProjectileMovement->MaxSpeed = FlightSpeed + 1.f;
	ProjectileMovement->Velocity = LaunchDir * FlightSpeed;
	ProjectileMovement->UpdateComponentVelocity();
}

void ACS_NatureGasProjectile::DestroyFromAirTimeout()
{
	if (bHasLanded)
	{
		return;
	}

	UE_LOG(LogNatureGasProjectile, Warning,
		TEXT("[GasProj] AirTimeout -> SpawnGas loc=%s"),
		*GetActorLocation().ToCompactString());

	// 超时仍无 Hit：在当前位置贴地生成毒区，避免整段技能无毒气
	FHitResult FakeHit;
	FakeHit.ImpactPoint = GetActorLocation();
	FakeHit.Location = FakeHit.ImpactPoint;
	FakeHit.bBlockingHit = true;
	SpawnGasZoneAtHit(FakeHit);
}

void ACS_NatureGasProjectile::LaunchToward(const FVector& AimLocation)
{
	if (!ProjectileMovement || !CollisionSphere)
	{
		Destroy();
		return;
	}

	LaunchDir = (AimLocation - GetActorLocation()).GetSafeNormal();
	if (LaunchDir.IsNearlyZero())
	{
		LaunchDir = GetActorForwardVector().GetSafeNormal();
	}
	if (LaunchDir.IsNearlyZero())
	{
		LaunchDir = FVector::ForwardVector;
	}

	const FVector BeforePush = GetActorLocation();
	SetActorLocation(GetActorLocation() + LaunchDir * 40.f, false, nullptr, ETeleportType::TeleportPhysics);
	SetActorRotation(LaunchDir.Rotation());

	ProjectileMovement->SetUpdatedComponent(CollisionSphere);
	ProjectileMovement->bSimulationEnabled = true;
	ProjectileMovement->SetComponentTickEnabled(true);
	ProjectileMovement->Activate(true);
	ProjectileMovement->InitialSpeed = 0.f;
	ProjectileMovement->MaxSpeed = FlightSpeed + 1.f;
	ProjectileMovement->Velocity = LaunchDir * FlightSpeed;
	ProjectileMovement->UpdateComponentVelocity();

	UE_LOG(LogNatureGasProjectile, Display,
		TEXT("[GasProj] Launch before=%s after=%s aim=%s dir=%s speed=%.1f"),
		*BeforePush.ToCompactString(),
		*GetActorLocation().ToCompactString(),
		*AimLocation.ToCompactString(),
		*LaunchDir.ToCompactString(),
		FlightSpeed);
}

void ACS_NatureGasProjectile::OnSphereHit(
	UPrimitiveComponent* HitComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	if (bHasLanded)
	{
		return;
	}

	const bool bIgnored = IsIgnoredHitActor(OtherActor);
	UE_LOG(LogNatureGasProjectile, Display,
		TEXT("[GasProj] Hit other=%s comp=%s ignored=%d blocking=%d impact=%s selfLoc=%s owner=%s"),
		*NatureGasProjectileLog::ActorLabel(OtherActor),
		*NatureGasProjectileLog::CompLabel(OtherComp),
		bIgnored ? 1 : 0,
		Hit.bBlockingHit ? 1 : 0,
		*Hit.ImpactPoint.ToCompactString(),
		*GetActorLocation().ToCompactString(),
		*NatureGasProjectileLog::ActorLabel(GetOwner()));

	if (bIgnored)
	{
		IgnoreActorCollision(const_cast<AActor*>(OtherActor));
		ResumeFlight();
		return;
	}

	SpawnGasZoneAtHit(Hit);
}

void ACS_NatureGasProjectile::OnProjectileStop(const FHitResult& ImpactResult)
{
	if (bHasLanded)
	{
		return;
	}

	const AActor* StopActor = ImpactResult.GetActor();
	const bool bIgnored = IsIgnoredHitActor(StopActor);
	const float Speed = ProjectileMovement ? ProjectileMovement->Velocity.Size() : -1.f;
	UE_LOG(LogNatureGasProjectile, Warning,
		TEXT("[GasProj] Stop other=%s comp=%s ignored=%d blocking=%d impact=%s selfLoc=%s speed=%.1f"),
		*NatureGasProjectileLog::ActorLabel(StopActor),
		*NatureGasProjectileLog::CompLabel(ImpactResult.GetComponent()),
		bIgnored ? 1 : 0,
		ImpactResult.bBlockingHit ? 1 : 0,
		*ImpactResult.ImpactPoint.ToCompactString(),
		*GetActorLocation().ToCompactString(),
		Speed);

	if (bIgnored)
	{
		ResumeFlight();
		return;
	}

	// Stop 时若 Hit 无效，用自身位置贴地生成，保证有毒区
	if (ImpactResult.bBlockingHit)
	{
		SpawnGasZoneAtHit(ImpactResult);
		return;
	}

	UE_LOG(LogNatureGasProjectile, Warning,
		TEXT("[GasProj] Stop fallback spawn at self (no blocking hit)"));

	FHitResult FallbackHit;
	FallbackHit.ImpactPoint = GetActorLocation();
	FallbackHit.Location = FallbackHit.ImpactPoint;
	FallbackHit.bBlockingHit = true;
	SpawnGasZoneAtHit(FallbackHit);
}

FVector ACS_NatureGasProjectile::SnapToGround(const FVector& Location) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return Location;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(NatureGasSnapGround), false, this);
	Params.AddIgnoredActor(this);
	if (AActor* OwnerActor = GetOwner())
	{
		Params.AddIgnoredActor(OwnerActor);
	}
	if (APawn* InstigatorPawn = GetInstigator())
	{
		Params.AddIgnoredActor(InstigatorPawn);
	}
	if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		Params.AddIgnoredActor(PlayerPawn);
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	FHitResult GroundHit;
	const FVector Start = Location + FVector(0.f, 0.f, 120.f);
	const FVector End = Location - FVector(0.f, 0.f, 3000.f);
	if (World->LineTraceSingleByObjectType(GroundHit, Start, End, ObjectParams, Params)
		&& GroundHit.bBlockingHit)
	{
		return GroundHit.ImpactPoint;
	}

	return Location;
}

void ACS_NatureGasProjectile::SpawnGasZoneAtHit(const FHitResult& Hit)
{
	if (bHasLanded)
	{
		return;
	}
	bHasLanded = true;

	UWorld* World = GetWorld();
	if (!World)
	{
		Destroy();
		return;
	}

	World->GetTimerManager().ClearTimer(AirTimeoutHandle);

	const FVector LandLocation = SnapToGround(
		Hit.bBlockingHit ? FVector(Hit.ImpactPoint) : GetActorLocation());

	UE_LOG(LogNatureGasProjectile, Warning,
		TEXT("[GasProj] SpawnGas hitActor=%s impact=%s land=%s zoneClass=%s"),
		*NatureGasProjectileLog::ActorLabel(Hit.GetActor()),
		*Hit.ImpactPoint.ToCompactString(),
		*LandLocation.ToCompactString(),
		GasZoneClass ? *GasZoneClass->GetName() : TEXT("CS_NatureGasZone"));

	UClass* ZoneClass = GasZoneClass ? GasZoneClass.Get() : ACS_NatureGasZone::StaticClass();
	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.Instigator = GetInstigator();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (ACS_NatureGasZone* Zone = World->SpawnActor<ACS_NatureGasZone>(
			ZoneClass, LandLocation, FRotator::ZeroRotator, Params))
	{
		AActor* Causer = GetOwner() ? GetOwner() : static_cast<AActor*>(GetInstigator());
		Zone->StartZone(Causer);
	}

	Destroy();
}
