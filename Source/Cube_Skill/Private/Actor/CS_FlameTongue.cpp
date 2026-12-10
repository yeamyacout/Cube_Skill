// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_FlameTongue.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "NiagaraComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCS_FlameTongue, Log, All);


ACS_FlameTongue::ACS_FlameTongue()
{
	// 需要 Tick：伤害靠 timer 驱动，但特效朝向要每帧跟随方块旋转。
	// 方块在飞行/旋转时火舌挂在上面对向会变，若不持续同步，
	// 喷射方向就会停留在生成瞬间的朝向（表现为"旋转后方块喷火方向不对"）。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	// 胶囊只作为「几何体 + 变换」使用：
	// 不开碰撞、不生成 overlap 事件，检测时直接把它的形状丢给 World 查询。
	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->SetupAttachment(Root);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Capsule->SetGenerateOverlapEvents(false);
	Capsule->SetCapsuleSize(120.f, 130.f);
}


void ACS_FlameTongue::InitFlameTongue(AActor* InSource, AController* InInstigator, const FVector& InDirection,
	const FCSFlameTongueSettings& InSettings, bool bApplyDirection)
{
	SourceActor = InSource;
	InstigatorController = InInstigator;

	// 参数以生成方（火焰方块）的 FlameSettings 为准；
	// BP_FireTougue 上的 Settings 会被这里覆盖，调参请去 BP_FireCube。
	Settings = InSettings;

	// 生成者就是伤害归属的「主人」；方块被销毁时火舌也能感知
	SetOwner(InSource);

	Direction = InDirection.GetSafeNormal();
	if (bApplyDirection)
	{
		if (Direction.IsNearlyZero())
		{
			Direction = GetActorForwardVector();
		}

		// 独立生成的火舌：用方向覆盖 Actor 旋转
		SetActorRotation(FRotationMatrix::MakeFromX(Direction).Rotator());
	}
	else
	{
		// 挂在方块上的火舌：保留 BP 摆好的相对朝向，
		// 方向由整个方块的旋转决定，不再单独改这里
		Direction = GetActorForwardVector();
	}
}


void ACS_FlameTongue::SetDirection(const FVector& InDirection)
{
	Direction = InDirection.GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		return;
	}

	SetActorRotation(FRotationMatrix::MakeFromX(Direction).Rotator());
}


void ACS_FlameTongue::StartFlame()
{
	if (bActive)
	{
		return;
	}

	bActive = true;
	SetActorHiddenInGame(false);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float Interval = FMath::Max(0.02f, Settings.DamageInterval);
	World->GetTimerManager().SetTimer(
		DamageTimerHandle, this, &ACS_FlameTongue::DamageTick, Interval, true);

	// 配置 Niagara 参数，让特效范围与胶囊判定对齐。
	// 新特效（NS_Sprayer_Flame）用 User.Distance 控制喷射长度，
	// 胶囊判定是 半径120 + 半高130 → 前方约 260cm，
	// 所以把喷射距离设成对应的值，避免"看着喷到但打不到"。
	ConfigureFXParameters();

	// 立即检测一次：贴脸生成时不用等第一个间隔
	DamageTick();
}


void ACS_FlameTongue::ConfigureFXParameters()
{
	UNiagaraComponent* FXComp = nullptr;
	TArray<UNiagaraComponent*> Comps;
	GetComponents<UNiagaraComponent>(Comps);
	if (Comps.Num() > 0)
	{
		FXComp = Comps[0];
	}

	if (!FXComp)
	{
		return;
	}

	// 关键：把 Niagara 组件校正到喷射方向。
	// 火舌 Actor 的旋转是 MakeFromX(Direction)，即本地 +X = 喷射方向；
	// 而 NS_Sprayer_Flame 原本给"角色手持喷火器"用，喷射锥轴并非 +X
	// （角色蓝图里靠组件自身旋转对齐）。
	// 这里给组件一个补偿旋转，把它掰回 +X。
	FXComp->SetRelativeLocation(FVector::ZeroVector);
	FXComp->SetRelativeRotation(FRotator(FXRelativePitch, FXRelativeYaw, FXRelativeRoll));
	FXComp->SetRelativeScale3D(FVector(1.f));

	// 用胶囊的实际尺寸换算喷射距离，保证视觉与判定一致
	if (Capsule)
	{
		const float Radius = Capsule->GetScaledCapsuleRadius();
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		const float ReachDistance = HalfHeight + Radius;

		// 喷射长度
		FXComp->SetNiagaraVariableFloat(TEXT("User.Distance"), ReachDistance);

		// 碰撞截断：喷到墙就停，长度用同一值
		FXComp->SetNiagaraVariableFloat(TEXT("User.BlockDistance"), ReachDistance);
		FXComp->SetNiagaraVariableBool(TEXT("User.isBlock"), false);

		// 扩散角稍小一点，让火柱更集中、更贴近胶囊形状
		FXComp->SetNiagaraVariableFloat(TEXT("User._SpreadAngleScale"), 0.8f);
	}

	// 关闭资源自带的喷射音效：两侧同时喷射会很吵，
	// 需要声音时在蓝图里单独配置。
	FXComp->SetNiagaraVariableBool(TEXT("User.AudioON"), false);

	FXComp->ReinitializeSystem();
	FXComp->Activate(true);
}


void ACS_FlameTongue::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 参照自然方块两侧喷毒：每帧把特效对齐到当前朝向。
	// 火舌挂在方块上，方块飞行/旋转时本 Actor 的世界朝向会变，
	// 但 Niagara 组件是相对挂载的，若只在生成时设一次，
	// 旋转后方块喷火方向就会与判定胶囊错开。
	UNiagaraComponent* FXComp = nullptr;
	TArray<UNiagaraComponent*> Comps;
	GetComponents<UNiagaraComponent>(Comps);
	if (Comps.Num() > 0)
	{
		FXComp = Comps[0];
	}

	if (!FXComp)
	{
		return;
	}

	// 每帧重置相对变换，让特效严格朝本 Actor 的 +X（即喷射方向）。
	// 用 SetRelativeRotation 而不是 SetWorldRotation：
	// 本 Actor 已由 AttachToActor 跟随方块，相对变换保持(0,0,0)即可自动跟随。
	FXComp->SetRelativeLocation(FVector::ZeroVector);
	FXComp->SetRelativeRotation(FRotator(FXRelativePitch, FXRelativeYaw, FXRelativeRoll));
}


void ACS_FlameTongue::StopFlame()
{
	bActive = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageTimerHandle);
	}

	SetActorHiddenInGame(true);
}


void ACS_FlameTongue::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageTimerHandle);
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_FlameTongue::DamageTick()
{
	if (!bActive)
	{
		return;
	}

	// 先画判定体，方便在 PIE 里对齐胶囊和实际伤害范围
	DrawDebugCapsuleIfNeeded();

	// 生成者已经没了：火舌自动停，避免悬空 timer
	if (!SourceActor.IsValid())
	{
		StopFlame();
		return;
	}

	TSet<AActor*> TargetsThisTick;
	CollectTargets(TargetsThisTick);

	for (AActor* Target : TargetsThisTick)
	{
		if (!IsValid(Target))
		{
			continue;
		}

		const TWeakObjectPtr<AActor> WeakTarget(Target);
		const bool bFirstHit = !HitTargets.Contains(WeakTarget);
		HitTargets.Add(WeakTarget);

		// 诊断：确认实际伤害频率与来源
		UE_LOG(LogTemp, Warning,
			TEXT("[火舌诊断] %s 命中 %s（首次=%d 直接伤害=%d 伤害=%.1f 间隔=%.2f）"),
			*GetName(), *Target->GetName(), bFirstHit ? 1 : 0,
			bApplyDamageDirectly ? 1 : 0, Settings.FlameDamage,
			Settings.DamageInterval);

		// 火焰方块接入统一管线后关闭直接伤害：
		// 火舌只负责判定与广播，避免“火舌 + 方块”双份结算。
		if (bApplyDamageDirectly && Settings.FlameDamage > 0.f)
		{
			// DamageCauser = 本 Actor（火焰），不是方块碰撞
			Target->TakeDamage(Settings.FlameDamage, FDamageEvent(), InstigatorController.Get(), this);
		}

		// 火焰属性 / 火星事件仍然只对敌人广播；玩家受伤不触发这套
		if (ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Target))
		{
			OnFlameHit.Broadcast(Enemy, bFirstHit, Settings.FlameDamage);
		}
	}
}


void ACS_FlameTongue::DrawDebugCapsuleIfNeeded() const
{
#if ENABLE_DRAW_DEBUG
	if (!Settings.bShowDebugCapsule || !Capsule)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float Radius = FMath::Max(1.f, Capsule->GetScaledCapsuleRadius());
	const float HalfHeight = FMath::Max(1.f, Capsule->GetScaledCapsuleHalfHeight());

	// 直接用胶囊当前的世界变换 / 缩放，画出来的就是真正参与 Overlap 的那块形状
	DrawDebugCapsule(
		World,
		Capsule->GetComponentLocation(),
		HalfHeight,
		Radius,
		Capsule->GetComponentQuat(),
		FColor(255, 120, 0),
		false,
		FMath::Max(0.05f, Settings.DamageInterval),
		0,
		2.f);
#endif
}


void ACS_FlameTongue::CollectTargets(TSet<AActor*>& OutTargets) const
{
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_FlameTongueOverlap), false, this);
	if (SourceActor.IsValid())
	{
		QueryParams.AddIgnoredActor(SourceActor.Get());
	}

	const float Radius = FMath::Max(1.f, Capsule->GetScaledCapsuleRadius());
	const float HalfHeight = FMath::Max(1.f, Capsule->GetScaledCapsuleHalfHeight());
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);

	TArray<FOverlapResult> Overlaps;

	// 同时查 Pawn 与 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams EnemyQueryTypes;
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);
	const bool bFound = World->OverlapMultiByObjectType(
		Overlaps,
		Capsule->GetComponentLocation(),
		Capsule->GetComponentQuat(),
		FCollisionObjectQueryParams(EnemyQueryTypes),
		Shape,
		QueryParams);

#if ENABLE_DRAW_DEBUG
	// 在真实检测处画胶囊：与上面的 Overlap 用同一份中心、朝向、半径、半高，
	// 所以看到的就是实际生效的伤害范围。
	// 灰色 = 空跑，红色 = 扫到目标。
	if (bShowDebugDraw)
	{
		const bool bHasTarget = bFound && Overlaps.Num() > 0;
		const FColor DebugColor = bHasTarget ? FColor::Red : FColor(90, 90, 90);

		DrawDebugCapsule(
			World,
			Capsule->GetComponentLocation(),
			HalfHeight,
			Radius,
			Capsule->GetComponentQuat(),
			DebugColor,
			/*bPersistentLines=*/false,
			/*LifeTime=*/Settings.DamageInterval * 2.f,
			/*DepthPriority=*/0,
			/*Thickness=*/1.5f);

		// 连线到命中的目标，直观看出打到了谁
		if (bHasTarget)
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (const AActor* HitActor = Overlap.GetActor())
				{
					DrawDebugLine(World, Capsule->GetComponentLocation(),
						HitActor->GetActorLocation(), FColor::Orange,
						false, Settings.DamageInterval * 2.f, 0, 1.5f);
				}
			}
		}
	}
#endif

	if (!bFound)
	{
		return;
	}

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Actor = Overlap.GetActor();
		if (!Actor)
		{
			continue;
		}

		if (Cast<ACS_EnemyCharacter>(Actor))
		{
			OutTargets.Add(Actor);
		}
		else if (Settings.bDamagePlayer && Cast<ACS_PlayerCharacter>(Actor))
		{
			OutTargets.Add(Actor);
		}
	}
}



