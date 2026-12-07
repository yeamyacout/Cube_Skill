#include "Actor/CS_BlackHoleActor.h"

#include "Camera/CameraShakeBase.h"
#include "CollisionQueryParams.h"
#include "Components/CS_HealthComponent.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

ACS_BlackHoleActor::ACS_BlackHoleActor()
{
	// 只在吸附期间需要每帧插值，平时关掉 Tick 省开销
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 黑洞不参与碰撞：判定用的是世界球形 Overlap，不需要自带碰撞组件挡路
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	LoopFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("LoopFX"));
	LoopFX->SetupAttachment(SceneRoot);
	LoopFX->bAutoActivate = false;
	LoopFX->SetAutoDestroy(false);

	CollapseFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("CollapseFX"));
	CollapseFX->SetupAttachment(SceneRoot);
	CollapseFX->bAutoActivate = false;
	CollapseFX->SetAutoDestroy(false);
}

void ACS_BlackHoleActor::BeginPlay()
{
	Super::BeginPlay();

	if (bSnapToGround)
	{
		SnapToGround();
	}

	// 贴地和不贴地都要往上抬：贴地结果是地面高度，不贴地是 GA 给的脚底高度，
	// 两种情况都不够高，黑洞球体会埋在地下 / 贴在脚边。
	if (!FMath::IsNearlyZero(SpawnHeightOffset))
	{
		AddActorWorldOffset(
			FVector(0.f, 0.f, SpawnHeightOffset),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
	}

	ActivateFX(LoopFX, LoopFXAsset, LoopFXScale, true);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			CollapseTimerHandle,
			this,
			&ACS_BlackHoleActor::HandleCollapse,
			FMath::Max(CollapseDelay, 0.f),
			false);
	}
	else
	{
		HandleCollapse();
	}
}

void ACS_BlackHoleActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CollapseTimerHandle);
		World->GetTimerManager().ClearTimer(DestroyTimerHandle);
	}

	// 黑洞被提前销毁（切关、Boss 被清理）时，别把角色永久锁在 DisableMovement 状态
	for (FCSBlackHolePullState& Pull : ActivePulls)
	{
		RestorePullMovement(Pull);
	}
	ActivePulls.Reset();

	Super::EndPlay(EndPlayReason);
}

void ACS_BlackHoleActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	for (int32 Index = ActivePulls.Num() - 1; Index >= 0; --Index)
	{
		FCSBlackHolePullState& Pull = ActivePulls[Index];
		ACharacter* Character = Pull.Character.Get();
		if (!Character)
		{
			ActivePulls.RemoveAtSwap(Index);
			continue;
		}

		Pull.Elapsed += DeltaSeconds;

		const float Duration = FMath::Max(PullDuration, KINDA_SMALL_NUMBER);
		const float Alpha = FMath::Clamp(Pull.Elapsed / Duration, 0.f, 1.f);
		// 慢 → 快：越接近中心被吸得越急，比匀速更像"被拽进去"
		const float Eased = FMath::InterpEaseIn(0.f, 1.f, Alpha, 2.f);

		FVector NewLocation = FMath::Lerp(Pull.StartLocation, Pull.TargetLocation, Eased);
		// 竖直保持原位：黑洞贴地，硬拉 Z 会把角色塞进地面
		NewLocation.Z = Character->GetActorLocation().Z;
		// 先带扫掠移动；被挡（Boss 站在中心、贴墙）时退回不扫掠，
		// 否则会卡在半路，"吸到中心"直接失效
		if (!Character->SetActorLocation(NewLocation, true, nullptr, ETeleportType::TeleportPhysics))
		{
			Character->SetActorLocation(NewLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}

		if (Alpha >= 1.f)
		{
			// 先恢复移动，再结算伤害：伤害里的受击/死亡逻辑可能需要正常移动状态
			RestorePullMovement(Pull);
			ApplyCollapseDamage(Character);
			ActivePulls.RemoveAtSwap(Index);
		}
	}

	if (ActivePulls.Num() == 0)
	{
		SetActorTickEnabled(false);
	}
}

void ACS_BlackHoleActor::SetCaster(AActor* InCaster)
{
	Caster = InCaster;
}

void ACS_BlackHoleActor::HandleCollapse()
{
	// 预警特效开始收尾，坍塌特效接管
	if (LoopFX)
	{
		LoopFX->Deactivate();
	}

	ActivateFX(CollapseFX, CollapseFXAsset, CollapseFXScale, true);
	PlayCollapseCameraShake();

	UWorld* World = GetWorld();
	if (!World)
	{
		DestroySelf();
		return;
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugRadius)
	{
		DrawDebugSphere(World, GetActorLocation(), PullRadius, 24, FColor::Purple, false, 1.f, 0, 2.f);
	}
#endif

	// 球形 Overlap 找范围内的 Pawn，不依赖组件重叠事件：
	// 黑洞本身没有碰撞体，靠 Shape Overlap 才能覆盖"生成后才走进范围"的玩家
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_BlackHoleCollapse), false, this);
	Params.AddIgnoredActor(this);
	if (AActor* CasterActor = Caster.Get())
	{
		Params.AddIgnoredActor(CasterActor);
	}

	// 同时查 Pawn 和 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams EnemyQueryTypes;
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	World->OverlapMultiByObjectType(
		Overlaps,
		GetActorLocation(),
		FQuat::Identity,
		FCollisionObjectQueryParams(EnemyQueryTypes),
		FCollisionShape::MakeSphere(PullRadius),
		Params);

	// 一个角色可能被多个碰撞体返回，先去重
	TSet<APawn*> Victims;
	for (const FOverlapResult& Result : Overlaps)
	{
		APawn* Pawn = Cast<APawn>(Result.GetActor());
		if (!Pawn || Victims.Contains(Pawn) || !ShouldAffect(Pawn))
		{
			continue;
		}
		Victims.Add(Pawn);
	}

	for (APawn* Pawn : Victims)
	{
		if (bPullToCenter && PullDuration > 0.f)
		{
			if (ACharacter* Character = Cast<ACharacter>(Pawn))
			{
				if (BeginPull(Character))
				{
					// 伤害在拉到位那一刻结算，见 Tick
					continue;
				}

				// 移动已被别的吸力/定身接管：不抢移动模式，只结算伤害
				ApplyCollapseDamage(Pawn);
				continue;
			}
		}

		if (bPullToCenter)
		{
			// 没有吸附过程（PullDuration=0）或不是角色：直接对齐到中心再伤害
			const FVector Center(
				GetActorLocation().X,
				GetActorLocation().Y,
				Pawn->GetActorLocation().Z);
			Pawn->SetActorLocation(Center, false, nullptr, ETeleportType::TeleportPhysics);
		}

		ApplyCollapseDamage(Pawn);
	}

	World->GetTimerManager().SetTimer(
		DestroyTimerHandle,
		this,
		&ACS_BlackHoleActor::DestroySelf,
		FMath::Max(DestroyAfterCollapse, 0.1f),
		false);
}

bool ACS_BlackHoleActor::ShouldAffect(const APawn* Pawn) const
{
	if (!Pawn || Pawn == Caster.Get())
	{
		return false;
	}

	// 已死亡的目标不吸也不补刀
	if (const UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
	{
		if (Health->IsDead())
		{
			return false;
		}
	}

	if (Pawn->IsPlayerControlled())
	{
		return true;
	}

	return bAffectEnemies;
}

bool ACS_BlackHoleActor::BeginPull(ACharacter* Victim)
{
	if (!Victim)
	{
		return false;
	}

	UCharacterMovementComponent* Move = Victim->GetCharacterMovement();
	if (!Move)
	{
		return false;
	}

	// MOVE_None 说明移动已经被别的系统接管（另一个黑洞、自然扎根等）。
	// 这里再抢一次会把对方的 SavedMovementMode 覆盖成 None，
	// 两个效果先后结束时角色就会永久停在 None —— 所以直接不吸。
	if (Move->MovementMode == MOVE_None)
	{
		return false;
	}

	FCSBlackHolePullState Pull;
	Pull.Character = Victim;
	Pull.StartLocation = Victim->GetActorLocation();
	// 只吸 XY，Z 在 Tick 里保持目标当前高度
	Pull.TargetLocation = FVector(GetActorLocation().X, GetActorLocation().Y, Pull.StartLocation.Z);

	// 关掉移动再手动插值：否则 CharacterMovement 每帧会把位置拉回去，
	// 表现就是"吸不动"。这和自然扎根用的是同一套做法。
	Pull.SavedMovementMode = static_cast<uint8>(Move->MovementMode);
	Move->StopMovementImmediately();
	Move->DisableMovement();
	Pull.bMovementDisabled = true;

	ActivePulls.Add(Pull);
	SetActorTickEnabled(true);
	return true;
}

void ACS_BlackHoleActor::RestorePullMovement(FCSBlackHolePullState& Pull)
{
	if (!Pull.bMovementDisabled)
	{
		return;
	}

	if (ACharacter* Character = Pull.Character.Get())
	{
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
		{
			Move->SetMovementMode(static_cast<EMovementMode>(Pull.SavedMovementMode));
		}
	}

	Pull.bMovementDisabled = false;
}

void ACS_BlackHoleActor::ApplyCollapseDamage(APawn* Victim)
{
	if (!Victim || CollapseDamage <= 0.f)
	{
		return;
	}

	AActor* CasterActor = Caster.Get();
	AController* InstigatorController = CasterActor ? CasterActor->GetInstigatorController() : nullptr;

	// 走引擎标准伤害：玩家的 UCS_HealthComponent 在 BeginPlay 里绑了 OnTakeAnyDamage
	Victim->TakeDamage(
		CollapseDamage,
		FDamageEvent(),
		InstigatorController,
		CasterActor ? CasterActor : this);
}

void ACS_BlackHoleActor::SnapToGround()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 只查 WorldStatic：生成点就在玩家脚下，查 Pawn 会打到玩家自己
	FHitResult Hit;
	const FVector Start = GetActorLocation();
	const FVector End = Start - FVector(0.f, 0.f, FMath::Max(GroundTraceDistance, 10.f));

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_BlackHoleGround), false, this);
	if (World->LineTraceSingleByObjectType(
			Hit,
			Start,
			End,
			FCollisionObjectQueryParams(ECC_WorldStatic),
			Params))
	{
		SetActorLocation(FVector(Start.X, Start.Y, Hit.ImpactPoint.Z + GroundOffset));
	}
}

void ACS_BlackHoleActor::ActivateFX(UNiagaraComponent* Component, UNiagaraSystem* System, float Scale, bool bReset)
{
	if (!Component || !System)
	{
		return;
	}

	if (Component->GetAsset() != System)
	{
		Component->SetAsset(System);
	}

	Component->SetRelativeScale3D(FVector(FMath::Max(Scale, 0.01f)));
	Component->Activate(bReset);
}

void ACS_BlackHoleActor::PlayCollapseCameraShake()
{
	if (!CollapseCameraShake)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const float Inner = FMath::Max(CameraShakeInnerRadius, 0.f);
	const float Outer = FMath::Max(CameraShakeOuterRadius, Inner);

	UGameplayStatics::PlayWorldCameraShake(
		World,
		CollapseCameraShake,
		GetActorLocation(),
		Inner,
		Outer,
		FMath::Max(CameraShakeScale, 0.f),
		false);
}

void ACS_BlackHoleActor::DestroySelf()
{
	Destroy();
}
