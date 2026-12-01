// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailGroup.h"

#include "Characters/CS_EnemyCharacter.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Projectile/CS_CubeProjectile.h"
#include "Projectile/CS_TrailMark.h"
#include "TimerManager.h"

ACS_TrailGroup::ACS_TrailGroup()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 纯逻辑管理器，不参与碰撞与渲染
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
}


void ACS_TrailGroup::BeginPlay()
{
	Super::BeginPlay();

	RemainingLifetime = GroupLifetime;
}


void ACS_TrailGroup::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_TrailGroup::SetLifetime(float InLifetime)
{
	GroupLifetime = FMath::Max(InLifetime, 0.1f);
	RemainingLifetime = GroupLifetime;
}


void ACS_TrailGroup::RegisterMark(ACS_TrailMark* Mark)
{
	if (!Mark)
	{
		return;
	}

	Marks.AddUnique(Mark);
	Mark->SetOwningGroup(this);
}


void ACS_TrailGroup::UnregisterMark(ACS_TrailMark* Mark)
{
	Marks.RemoveAll([Mark](const TWeakObjectPtr<ACS_TrailMark>& Weak)
	{
		// 同时清掉已失效的弱引用，避免数组无限增长
		ACS_TrailMark* Existing = Weak.Get();
		return Existing == nullptr || Existing == Mark;
	});
}


void ACS_TrailGroup::TriggerWholeTrail(ACS_CubeProjectile* Cube, FGameplayTag CubeTag)
{
	// ★ 去重：同一颗方块只触发一次整条轨迹
	if (TriggeredBy.Contains(Cube))
	{
		return;
	}
	TriggeredBy.Add(Cube);

	// 广播给整条轨迹上的每个点。
	// 注意调用的是 ExecuteTrailEffect 而不是 OnCubeOverlap，
	// 否则点会把请求再转回 Group，造成无限递归。
	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		if (ACS_TrailMark* Mark = WeakMark.Get())
		{
			Mark->ExecuteTrailEffect(CubeTag, TriggeredLifetime);
		}
	}

	// 组自身的寿命也要一起延长，否则组先到期会把所有点销毁，
	// 紫色特效会在中途被掐断。
	RemainingLifetime = TriggeredLifetime;

	// 进入"已激活"状态：之后经过这条轨迹的敌人都会被僵直
	bActivated = true;

	// 整条轨迹对范围内敌人统一结算一次效果（瞬时伤害）
	ApplyTrailEffectToEnemies(CubeTag);
}


void ACS_TrailGroup::ApplyStunToEnemiesInTrail()
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupStun), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		if (!World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn), Shape, QueryParams))
		{
			continue;
		}

		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
			{
				UniqueEnemies.Add(Found);
			}
		}
	}

	// 已经在这条轨迹上被僵直过的敌人不再重复触发，
	// 否则每 0.25 秒重新计时会变成永久定身。
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy || StunnedEnemies.Contains(Enemy))
		{
			continue;
		}

		StunnedEnemies.Add(Enemy);
		Enemy->ApplyStun(TrailStunDuration);
	}
}


void ACS_TrailGroup::ApplyTrailEffectToEnemies(FGameplayTag CubeTag)
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupEffect), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	// 多个点会重复扫到同一敌人，先去重
	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		const bool bFound = World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn), Shape, QueryParams);

		if (bFound)
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
				{
					UniqueEnemies.Add(Found);
				}
			}
		}

#if ENABLE_DRAW_DEBUG
		// 在真实检测点绘制判定范围，用的是同一份坐标与半径，
		// 所以"看到的球"就是"实际生效的范围"。
		if (bShowDebugDraw)
		{
			// 扫到敌人画红色（说明这里正在造成伤害），空的范围画灰色
			const FColor DebugColor = bFound ? FColor::Red : FColor(90, 90, 90);
			DrawDebugSphere(World, Mark->GetActorLocation(), TrailDetectRadius,
				/*Segments=*/12, DebugColor, /*bPersistentLines=*/false,
				/*LifeTime=*/1.f, /*DepthPriority=*/0, /*Thickness=*/1.f);

			// 有敌人时连线，能直接看出是哪几个敌人被结算
			if (bFound)
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					if (const ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						DrawDebugLine(World, Mark->GetActorLocation(),
							Found->GetActorLocation(), FColor::Orange,
							false, 1.f, 0, 1.5f);
					}
				}
			}
		}
#endif
	}

	// 只有"雷电"能力触发时才造成雷击伤害。
	// 其它能力（火焰/自然）撞上来不应莫名扣血 —— 那属于各自元素的独立效果。
	const FGameplayTag LightningTag =
		FGameplayTag::RequestGameplayTag(TEXT("CSTags.Cube.Lightning"), /*ErrorIfNotFound=*/false);

	if (!LightningTag.IsValid() || !CubeTag.MatchesTag(LightningTag))
	{
		return;
	}

	// 具体效果：对轨迹范围内的敌人造成雷击伤害（一次性 30 点）。
	const float ShockDamage = 30.f;
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (Enemy)
		{
			Enemy->TakeDamage(ShockDamage, FDamageEvent(), nullptr, this);
		}
	}
}


void ACS_TrailGroup::SetTrailSlowParams(float InRatio, float InDuration, float InRadius)
{
	TrailSlowRatio = FMath::Clamp(InRatio, 0.f, 1.f);
	TrailSlowDuration = FMath::Max(InDuration, 0.f);

	// 轨迹点的判定半径与减速范围保持一致，
	// 这样"看到雾的地方"和"被减速的地方"不会错位。
	if (InRadius > 0.f)
	{
		TrailDetectRadius = InRadius;
	}
}


void ACS_TrailGroup::ApplySlowToEnemiesInTrail()
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0 || TrailSlowDuration <= 0.f)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupSlow), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		const bool bFound = World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn), Shape, QueryParams);

		if (bFound)
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
				{
					UniqueEnemies.Add(Found);
				}
			}
		}

#if ENABLE_DRAW_DEBUG
		// 调试绘制放在这里而不是 ApplyTrailEffectToEnemies：
		// 那个函数只在轨迹被雷电激活时调用一次，
		// 而方块飞行时真正每 0.5 秒执行的是本函数。
		// 画在检测现场，看到的球就是实际生效的判定范围。
		if (bShowDebugDraw)
		{
			const FColor DebugColor = bFound ? FColor::Red : FColor(90, 90, 90);
			DrawDebugSphere(World, Mark->GetActorLocation(), TrailDetectRadius,
				/*Segments=*/12, DebugColor, /*bPersistentLines=*/false,
				/*LifeTime=*/TrailSlowCheckInterval * 2.f, /*DepthPriority=*/0, /*Thickness=*/1.5f);

			if (bFound)
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					if (const ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						DrawDebugLine(World, Mark->GetActorLocation(),
							Found->GetActorLocation(), FColor::Orange,
							false, TrailSlowCheckInterval * 2.f, 0, 1.5f);
					}
				}
			}
		}
#endif
	}

	// 减速由敌人自己管理：这里每 0.5 秒刷新一次，
	// 敌人只会延长计时，不会重复乘算倍率。
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (Enemy)
		{
			Enemy->ApplySlowEffect(TrailSlowRatio, TrailSlowDuration);
		}
	}
}


void ACS_TrailGroup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 轨迹减速：独立于"是否被激活"，只要雾还在就持续生效
	if (RemainingLifetime > 0.f)
	{
		ElapsedSinceSlowCheck += DeltaSeconds;
		if (ElapsedSinceSlowCheck >= TrailSlowCheckInterval)
		{
			ElapsedSinceSlowCheck = 0.f;
			ApplySlowToEnemiesInTrail();
		}
	}

	// 激活后持续检测经过轨迹的敌人并僵直。
	// 用较高频率（0.25s）而不是逐帧，兼顾响应速度与开销。
	if (bActivated && RemainingLifetime > 0.f)
	{
		ElapsedSinceStunCheck += DeltaSeconds;
		if (ElapsedSinceStunCheck >= TrailStunCheckInterval)
		{
			ElapsedSinceStunCheck = 0.f;
			ApplyStunToEnemiesInTrail();
		}
	}

	RemainingLifetime -= DeltaSeconds;
	if (RemainingLifetime <= 0.f)
	{
		// 先断开关系再销毁点。
		// 不能直接遍历 Marks 调 Destroy()：Destroy 会同步触发 Mark::EndPlay，
		// 而 EndPlay 会回调 UnregisterMark() 去修改 Marks，
		// 等于在遍历中修改正在使用的数组，UE 会抛 Ensure（数组迭代器失效）。
		TArray<TWeakObjectPtr<ACS_TrailMark>> MarksToDestroy = Marks;

		// 先清空自己的列表，这样 EndPlay 回来注销时没有副作用
		Marks.Reset();

		for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : MarksToDestroy)
		{
			if (ACS_TrailMark* Mark = WeakMark.Get())
			{
				Mark->Destroy();
			}
		}

		Destroy();
	}
}
