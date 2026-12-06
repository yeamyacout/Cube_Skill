#include "Actor/CS_NatureGasZone.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Camera/CS_PoisonTickCameraShake.h"
#include "Camera/CameraModifier_CameraShake.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/SphereComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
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

	// 中毒跳伤默认就带一下镜头晃动；不想要的话在蓝图里把 PoisonCameraShake 清空。
	PoisonCameraShake = UCS_PoisonTickCameraShake::StaticClass();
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

		// 毒气区到寿命销毁时玩家可能还站在里面，EndOverlap 不保证会来：
		// 这里主动收掉持续中毒标记，否则镜头前的毒雾会一直亮着。
		UCS_ScreenEffectComponent::SetSustainedOn(Player, CSTag::CSStatus::Poison, false);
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
	if (!IsPlayerVictim(OtherActor))
	{
		return;
	}

	// StartZone 会手动补扫一次「生成时就已站在里面」的玩家；
	// 如果引擎随后又发了一遍 BeginOverlap，这里会被调用两次。
	// 用 OverlappingPlayer 拦掉重复，避免持续计数被加两遍。
	const bool bAlreadyTracked = (OverlappingPlayer.Get() == OtherActor);
	OverlappingPlayer = OtherActor;

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor))
	{
		Player->EnterNatureGasSlow(SlowRatio);
	}

	// 站进毒气区：镜头前持续起毒雾，离开后才开始算残留。
	// 走 Sustained 而不是 AddExposure：毒气是「在里面就一直中毒」，不是命中一下。
	// 组件内部按计数记，多个毒气区重叠时不会互相取消。
	// 放在伤害判定之前：表现不该依赖 DamagePerTick 是否配了值。
	if (!bAlreadyTracked)
	{
		UCS_ScreenEffectComponent::SetSustainedOn(OtherActor, CSTag::CSStatus::Poison, true);
	}

	if (DamagePerTick <= 0.f)
	{
		return;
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

	// 只有「这个毒区确实登记过这个玩家」才处理。
	// EndPlay 里已经主动收过持续标记并 Reset 了 OverlappingPlayer，
	// 销毁时引擎再补发一次 EndOverlap，这里直接忽略，避免重复扣减持续计数、
	// 也避免把减速恢复算两遍。
	if (OverlappingPlayer.Get() != OtherActor)
	{
		return;
	}

	OverlappingPlayer.Reset();
	StopDamageTimer();

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor))
	{
		Player->ExitNatureGasSlow(SlowRecoverySeconds);
	}

	// 离开毒气区：进入残留计时，毒雾自己淡掉。
	UCS_ScreenEffectComponent::SetSustainedOn(OtherActor, CSTag::CSStatus::Poison, false);
}

void ACS_NatureGasZone::ApplyDamageTick()
{
	AActor* PlayerActor = OverlappingPlayer.Get();
	if (!IsValid(PlayerActor) || DamagePerTick <= 0.f)
	{
		StopDamageTimer();
		return;
	}

	// 记下跳伤前的血量：ApplyDamage 不返回结果，只能靠前后对比判断这次有没有真的扣血。
	// 玩家已死亡 / 无敌时伤害会被吞掉，那时候不该晃屏。
	const ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(PlayerActor);
	const UCS_HealthComponent* Health = Player ? Player->HealthComponent : nullptr;
	const float HealthBefore = Health ? Health->GetHealth() : -1.f;

	AActor* Causer = DamageCauser.Get();
	UGameplayStatics::ApplyDamage(
		PlayerActor,
		DamagePerTick,
		Causer ? Causer->GetInstigatorController() : GetInstigatorController(),
		Causer ? Causer : this,
		nullptr);

	// 只有这次确实掉了血才震屏。
	// 拿不到血量的情况（理论上不会：毒气只伤 ACS_PlayerCharacter）按「扣了血」处理，
	// 免得以后换了别的玩家类就再也震不动。
	const bool bHealthKnown = Health != nullptr && HealthBefore >= 0.f;
	if (!bHealthKnown || Health->GetHealth() < HealthBefore)
	{
		PlayPoisonCameraShake(PlayerActor);
	}
}

void ACS_NatureGasZone::PlayPoisonCameraShake(AActor* Victim) const
{
	if (!PoisonCameraShake || !Victim)
	{
		return;
	}

	// 专用服务器不渲染画面，震动白跑一次，直接跳过。
	const UWorld* World = Victim->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 优先震动「中毒的这个玩家」自己的相机；拿不到时退回 0 号玩家控制器，
	// 和近战、火球命中同一套写法。
	APawn* Pawn = Cast<APawn>(Victim);
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !PC->IsLocalController())
	{
		PC = UGameplayStatics::GetPlayerController(Victim, 0);
		if (!PC || !PC->IsLocalController())
		{
			return;
		}
	}

	APlayerCameraManager* CameraManager = PC->PlayerCameraManager;
	if (!CameraManager)
	{
		return;
	}

	// 走 FAddCameraShakeParams 而不是 StartCameraShake(Class, Scale)：
	// 只有这个重载能传 DurationOverride，让时长能在毒气区蓝图里直接调。
	FAddCameraShakeParams Params;
	Params.Scale = FMath::Max(CameraShakeScale, 0.f);
	if (CameraShakeDuration > 0.f)
	{
		Params.DurationOverride = CameraShakeDuration;
	}
	CameraManager->StartCameraShake(PoisonCameraShake, Params);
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
