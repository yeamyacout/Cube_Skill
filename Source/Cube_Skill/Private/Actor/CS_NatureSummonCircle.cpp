#include "Actor/CS_NatureSummonCircle.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BrainComponent.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

const FName ACS_NatureSummonCircle::MinionTag(TEXT("SporeMinion"));

ACS_NatureSummonCircle::ACS_NatureSummonCircle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Movable);

	CircleFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("CircleFX"));
	CircleFX->SetupAttachment(SceneRoot);
	CircleFX->SetAutoActivate(false);

	static ConstructorHelpers::FClassFinder<APawn> MinionFinder(TEXT("/Game/Character/BP_Enemy2"));
	if (MinionFinder.Succeeded())
	{
		DefaultMinionClass = MinionFinder.Class;
	}
}

int32 ACS_NatureSummonCircle::CountLivingMinions(const UWorld* World, const AActor* InSummoner)
{
	if (!World || !InSummoner)
	{
		return 0;
	}

	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsWithTag(World, MinionTag, Found);

	int32 Count = 0;
	for (const AActor* Actor : Found)
	{
		if (!IsValid(Actor))
		{
			continue;
		}

		// 归属不能用 Owner：小怪升起结束时 SpawnDefaultController 会走 APawn::PossessedBy，
		// 引擎在里面 SetOwner(Controller)，Owner 立刻变成 AIController，拿 Owner 比就永远数不到怪，
		// 上限形同虚设。Instigator 不会被占据改掉，才是真正的召唤者。
		if (Actor->GetInstigator() != InSummoner && Actor->GetOwner() != InSummoner)
		{
			continue;
		}

		// 已死亡但还没销毁的实体不占上限，否则会永久卡住召唤。
		if (const ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Actor))
		{
			if (Enemy->HealthComponent && Enemy->HealthComponent->IsDead())
			{
				continue;
			}
		}

		++Count;
	}

	return Count;
}

void ACS_NatureSummonCircle::BeginPlay()
{
	Super::BeginPlay();
}

void ACS_NatureSummonCircle::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DestroyTimerHandle);
	}

	// 阵被提前销毁时，把小怪立刻贴地并解除无敌，避免永久埋地。
	if (bRising && !bRiseFinished)
	{
		FinishRise();
	}

	Super::EndPlay(EndPlayReason);
}

void ACS_NatureSummonCircle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bRising || bRiseFinished)
	{
		return;
	}

	APawn* Minion = SpawnedMinion.Get();
	if (!IsValid(Minion))
	{
		bRising = false;
		ScheduleSelfDestroy();
		return;
	}

	RiseElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(RiseElapsed / FMath::Max(RiseDuration, KINDA_SMALL_NUMBER), 0.f, 1.f);
	const FVector NewLoc = FMath::Lerp(RiseStartLocation, RiseEndLocation, Alpha);
	Minion->SetActorLocation(NewLoc, false, nullptr, ETeleportType::TeleportPhysics);

	if (bDrawDebug)
	{
		if (UWorld* World = GetWorld())
		{
			DrawDebugSphere(World, NewLoc, 30.f, 12, FColor::Cyan, false, -1.f, 0, 1.5f);
			DrawDebugSphere(World, RiseEndLocation, 20.f, 8, FColor::Green, false, -1.f, 0, 1.f);
		}
	}

	if (Alpha >= 1.f)
	{
		FinishRise();
	}
}

void ACS_NatureSummonCircle::StartSummon(AActor* InSummoner, TSubclassOf<APawn> InMinionClass)
{
	Summoner = InSummoner;

	FVector GroundLoc = GetActorLocation();
	TryResolveGround(GroundLoc);
	SetActorLocation(GroundLoc);

	PlayCircleFX(GroundLoc);

	// 满了就收阵：上限统一从召唤者身上读，阵自己不再存一份数字。
	const AActor* LimitSource = Summoner.Get() ? Summoner.Get() : GetOwner();
	if (!CanSummonMore(GetWorld(), LimitSource))
	{
		ScheduleSelfDestroy();
		return;
	}

	TSubclassOf<APawn> UseClass = InMinionClass;
	if (!UseClass)
	{
		UseClass = DefaultMinionClass;
	}
	if (!UseClass)
	{
		UseClass = StaticLoadClass(
			APawn::StaticClass(),
			nullptr,
			TEXT("/Game/Character/BP_Enemy2.BP_Enemy2_C"));
	}
	if (!UseClass)
	{
		ScheduleSelfDestroy();
		return;
	}

	if (!SpawnAndBuryMinion(UseClass))
	{
		ScheduleSelfDestroy();
		return;
	}

	BeginRise();
}

bool ACS_NatureSummonCircle::TryResolveGround(FVector& OutGroundLocation, const AActor* IgnoreActor) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// 从略高处往下打，优先 WorldStatic，避免 Visibility 打空停在胸口高度。
	const FVector Start = OutGroundLocation + FVector(0.f, 0.f, 400.f);
	const FVector End = OutGroundLocation - FVector(0.f, 0.f, 2000.f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_NatureSummonCircleGround), false, this);
	if (AActor* OwnerActor = GetOwner())
	{
		Params.AddIgnoredActor(OwnerActor);
	}
	if (AActor* SummonerActor = Summoner.Get())
	{
		Params.AddIgnoredActor(SummonerActor);
	}
	// 贴地时若不忽略小怪自己，射线会打在它自己的胶囊顶，再往上加半高 → 悬空。
	if (IgnoreActor)
	{
		Params.AddIgnoredActor(IgnoreActor);
	}

	FHitResult Hit;
	const bool bHit =
		World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params)
		|| World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);

	if (bHit)
	{
		OutGroundLocation = Hit.ImpactPoint;
		return true;
	}

	// Trace 失败时至少把落点降到施法者脚底，避免整套升起停在半空。
	if (const ACharacter* SummonerChar = Cast<ACharacter>(Summoner.Get()))
	{
		if (const UCapsuleComponent* Cap = SummonerChar->GetCapsuleComponent())
		{
			OutGroundLocation.Z = SummonerChar->GetActorLocation().Z - Cap->GetScaledCapsuleHalfHeight();
			return true;
		}
	}

	return false;
}

void ACS_NatureSummonCircle::PlayCircleFX(const FVector& GroundLocation)
{
	UNiagaraSystem* SystemToPlay = CircleSystem;
	if (!SystemToPlay && CircleFX)
	{
		SystemToPlay = CircleFX->GetAsset();
	}
	if (!SystemToPlay)
	{
		return;
	}

	// SpawnAtLocation：不绑阵 Actor 生命周期，升起后阵销毁不会立刻掐灭特效。
	if (UWorld* World = GetWorld())
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			SystemToPlay,
			GroundLocation,
			GetActorRotation(),
			FVector(1.f),
			true,
			true,
			ENCPoolMethod::None,
			true);
	}
}

bool ACS_NatureSummonCircle::CanSummonMore(const UWorld* World, const AActor* InSummoner)
{
	// 上限只认召唤者身上的配置；召唤者不是敌人（比如手动摆阵测试）就不做限制。
	const ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(InSummoner);
	if (!Enemy)
	{
		return true;
	}

	return CountLivingMinions(World, InSummoner) < Enemy->SporeMaxMinions;
}

bool ACS_NatureSummonCircle::SpawnAndBuryMinion(TSubclassOf<APawn> UseClass)
{
	UWorld* World = GetWorld();
	if (!World || !UseClass)
	{
		return false;
	}

	const FVector Ground = GetActorLocation();

	// 先用 CDO 估埋深；生成后再用实际胶囊校正终点。
	float ExtraHalfHeight = 88.f;
	if (const ACharacter* CDO = Cast<ACharacter>(UseClass->GetDefaultObject()))
	{
		if (const UCapsuleComponent* Cap = CDO->GetCapsuleComponent())
		{
			ExtraHalfHeight = Cap->GetScaledCapsuleHalfHeight();
		}
	}

	RiseEndLocation = Ground + FVector(0.f, 0.f, ExtraHalfHeight);
	RiseStartLocation = RiseEndLocation - FVector(0.f, 0.f, BuryDepth + ExtraHalfHeight);

	AActor* OwnerActor = Summoner.Get() ? Summoner.Get() : GetOwner();

	// 必须 Deferred：普通 Spawn 会带着"胶囊埋在土里"的状态直接进入 CMC Tick，
	// 穿透修正把整只怪顶出地面（表现为瞬移到天上）。Deferred 允许我们在
	// FinishSpawning（BeginPlay 之前）就关掉碰撞与移动。
	APawn* Minion = World->SpawnActorDeferred<APawn>(
		UseClass,
		FTransform(GetActorRotation(), RiseStartLocation),
		OwnerActor,
		Cast<APawn>(OwnerActor),
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(Minion))
	{
		return false;
	}

	// 打标记：上限判断靠它，死亡后随 Actor 消失，不需要任何减计数回调。
	Minion->Tags.AddUnique(MinionTag);

	if (ACharacter* AsChar = Cast<ACharacter>(Minion))
	{
		// 在这里一次性存好原值再动手：SetCollisionEnabled 会把 profile 名改写成 Custom，
		// 事后再读就恢复不回来了。
		bSavedCanBeDamaged = Minion->CanBeDamaged();
		if (UCapsuleComponent* Cap = AsChar->GetCapsuleComponent())
		{
			SavedCollisionProfileName = Cap->GetCollisionProfileName();
			Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (UCharacterMovementComponent* Move = AsChar->GetCharacterMovement())
		{
			SavedGravityScale = Move->GravityScale;
			bSavedMovementTickEnabled = Move->IsComponentTickEnabled();
			Move->StopMovementImmediately();
			Move->SetMovementMode(MOVE_None);
			Move->SetComponentTickEnabled(false);
		}
		bRisingStateSaved = true;
	}

	UGameplayStatics::FinishSpawningActor(Minion, FTransform(GetActorRotation(), RiseStartLocation));

	SpawnedMinion = Minion;

	if (const ACharacter* AsChar = Cast<ACharacter>(Minion))
	{
		if (const UCapsuleComponent* Cap = AsChar->GetCapsuleComponent())
		{
			ExtraHalfHeight = Cap->GetScaledCapsuleHalfHeight();
			RiseEndLocation = Ground + FVector(0.f, 0.f, ExtraHalfHeight);
			RiseStartLocation = RiseEndLocation - FVector(0.f, 0.f, BuryDepth + ExtraHalfHeight);
			Minion->SetActorLocation(RiseStartLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	// 升起期间不给 Controller：没有行为树就没有 MoveTo，否则 BT 第一帧就能把埋着的怪带飞。
	ApplyRisingInvulnerability(true);

	return true;
}

void ACS_NatureSummonCircle::EnsureMinionAI(APawn* Minion)
{
	if (!IsValid(Minion))
	{
		return;
	}

	// 关卡里拖的怪会自带 AI；运行时 Spawn 常没有 Controller，必须补一次。
	if (!Minion->GetController())
	{
		Minion->SpawnDefaultController();
	}
}

void ACS_NatureSummonCircle::BeginRise()
{
	bRising = true;
	bRiseFinished = false;
	RiseElapsed = 0.f;
	SetActorTickEnabled(true);
}

void ACS_NatureSummonCircle::FinishRise()
{
	if (bRiseFinished)
	{
		return;
	}

	bRiseFinished = true;
	bRising = false;
	SetActorTickEnabled(false);

	if (APawn* Minion = SpawnedMinion.Get())
	{
		// 顺序很重要：先贴地（此时碰撞和移动仍关着），再开碰撞/移动，最后才给 AI。
		// 反过来会让 CMC 一启用就做穿透修正，把怪顶到天上。
		SnapMinionToGround(Minion);
		ApplyRisingInvulnerability(false);
	}

	// 任务完成即收阵：上限靠 Tag 统计，不需要阵活到小怪死亡。
	ScheduleSelfDestroy();
}

void ACS_NatureSummonCircle::SnapMinionToGround(APawn* Minion)
{
	if (!IsValid(Minion))
	{
		return;
	}

	FVector FeetGuess = Minion->GetActorLocation();
	float HalfHeight = 88.f;
	if (const ACharacter* AsChar = Cast<ACharacter>(Minion))
	{
		if (const UCapsuleComponent* Cap = AsChar->GetCapsuleComponent())
		{
			HalfHeight = Cap->GetScaledCapsuleHalfHeight();
			FeetGuess.Z -= HalfHeight;
		}
	}

	// 必须忽略小怪自己：否则射线打在自己胶囊顶，再补半高就是悬空。
	FVector Ground = FeetGuess;
	if (!TryResolveGround(Ground, Minion))
	{
		Ground = GetActorLocation();
	}

	const FVector StandLoc = Ground + FVector(0.f, 0.f, HalfHeight);
	Minion->SetActorLocation(StandLoc, false, nullptr, ETeleportType::TeleportPhysics);
}

void ACS_NatureSummonCircle::ApplyRisingInvulnerability(bool bEnable)
{
	APawn* Minion = SpawnedMinion.Get();
	if (!IsValid(Minion))
	{
		return;
	}

	ACharacter* AsChar = Cast<ACharacter>(Minion);

	if (bEnable)
	{
		// 只保存一次：生成时已由 SpawnAndBuryMinion 保存过，
		// 重复进入会把"已改成 0"的值当成原值保存，恢复后就没有重力了。
		if (!bRisingStateSaved)
		{
			bSavedCanBeDamaged = Minion->CanBeDamaged();
			if (AsChar)
			{
				if (const UCharacterMovementComponent* Move = AsChar->GetCharacterMovement())
				{
					SavedGravityScale = Move->GravityScale;
					bSavedMovementTickEnabled = Move->IsComponentTickEnabled();
				}
				if (const UCapsuleComponent* Capsule = AsChar->GetCapsuleComponent())
				{
					SavedCollisionProfileName = Capsule->GetCollisionProfileName();
				}
			}
			bRisingStateSaved = true;
		}

		Minion->SetCanBeDamaged(false);

		if (AsChar)
		{
			if (UCapsuleComponent* Capsule = AsChar->GetCapsuleComponent())
			{
				Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			if (UCharacterMovementComponent* Move = AsChar->GetCharacterMovement())
			{
				Move->StopMovementImmediately();
				Move->GravityScale = 0.f;
				Move->SetMovementMode(MOVE_None);
				Move->SetComponentTickEnabled(false);
			}
		}

		if (AAIController* AI = Cast<AAIController>(Minion->GetController()))
		{
			AI->StopMovement();
			if (UBrainComponent* Brain = AI->GetBrainComponent())
			{
				Brain->StopLogic(TEXT("SporeRising"));
			}
			AI->SetIgnoreMoveInput(true);
		}
	}
	else
	{
		Minion->SetCanBeDamaged(bSavedCanBeDamaged);

		if (AsChar)
		{
			if (UCapsuleComponent* Capsule = AsChar->GetCapsuleComponent())
			{
				// 还原生成时存下的蓝图 profile；不能现读，现读已被 NoCollision 改写成 Custom。
				if (SavedCollisionProfileName != NAME_None)
				{
					Capsule->SetCollisionProfileName(SavedCollisionProfileName);
				}
				else
				{
					Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				}
			}
			if (UCharacterMovementComponent* Move = AsChar->GetCharacterMovement())
			{
				Move->SetComponentTickEnabled(bSavedMovementTickEnabled);
				Move->Velocity = FVector::ZeroVector;
				Move->GravityScale = SavedGravityScale > KINDA_SMALL_NUMBER ? SavedGravityScale : 1.f;
				// Falling 让 CMC 自己在下一帧落到地面；Walking 在悬空时会走"穿透修正"。
				Move->SetMovementMode(MOVE_Falling);
			}
		}

		// 升起期间刻意没有 Controller；这里补上并启动行为树。
		EnsureMinionAI(Minion);
		if (AAIController* AI = Cast<AAIController>(Minion->GetController()))
		{
			// IgnoreMoveInput 是计数器，必须 Reset，单次 false 可能解不开。
			AI->ResetIgnoreMoveInput();
			if (UBrainComponent* Brain = AI->GetBrainComponent())
			{
				Brain->RestartLogic();
			}
		}

		bRisingStateSaved = false;
	}
}

void ACS_NatureSummonCircle::ScheduleSelfDestroy()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		Destroy();
		return;
	}

	World->GetTimerManager().ClearTimer(DestroyTimerHandle);
	if (CircleLingerAfterRise <= KINDA_SMALL_NUMBER)
	{
		Destroy();
		return;
	}

	World->GetTimerManager().SetTimer(
		DestroyTimerHandle,
		FTimerDelegate::CreateLambda([WeakThis = TWeakObjectPtr<ACS_NatureSummonCircle>(this)]()
		{
			if (ACS_NatureSummonCircle* Self = WeakThis.Get())
			{
				Self->Destroy();
			}
		}),
		CircleLingerAfterRise,
		false);
}
