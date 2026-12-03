// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailGroup.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_ElementComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Projectile/CS_CubeProjectile.h"
#include "Projectile/CS_TrailMark.h"
#include "Status/CS_StatusTypes.h"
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

	// 组必须比最后一个点活得久：每登记一个新点就把组寿命刷回 GroupLifetime。
	// 否则先创建的组会先到期，把飞行后段生成的点一起销毁，
	// 与“点按各自出生时间到期”冲突。
	RemainingLifetime = FMath::Max(RemainingLifetime, GroupLifetime);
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
	TriggeringCube = Cube;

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

	// 触发只换色：不再重置组寿命，轨迹按原本的出生时间到期。
	// （需要"激活后统一延长"时再在这里改。）

	// 整条轨迹对范围内敌人统一结算一次效果
	ApplyTrailEffectToEnemies(CubeTag);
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

	// 只有"雷电"能力触发时才产生效果：轨迹是自然属性，
	// 雷碰到它 = 雷 + 自然 → 导电（整条轨迹上的敌人僵直）。
	if (!CubeTag.MatchesTag(CSElementTags::Lightning()))
	{
		return;
	}

	ACS_CubeProjectile* SourceCube = TriggeringCube.Get();
	AActor* SourceActor = SourceCube ? static_cast<AActor*>(SourceCube) : this;

	APawn* InstigatorPawn = SourceCube
		? SourceCube->GetInstigator()
		: Cast<APawn>(IgnoredActor.Get());
	AController* InstigatorController = SourceCube
		? SourceCube->GetInstigatorController()
		: (InstigatorPawn ? InstigatorPawn->GetController() : nullptr);

	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy)
		{
			continue;
		}

		// 先挂一份"仅用于反应"的自然：轨迹本身就是自然属性来源，
		// 不附带毒 / 减速载荷。
		if (UCS_ElementComponent* Comp = Enemy->FindComponentByClass<UCS_ElementComponent>())
		{
			Comp->ApplyStatus(CSElementTags::Nature(), SourceActor, InstigatorController, false);
		}

		FCSElementHitContext Context;
		Context.Target = Enemy;
		Context.Damage = TrailLightningDamage;
		Context.ElementTag = CSElementTags::Lightning();
		Context.DamageSource = SourceActor;
		Context.InstigatorPawn = InstigatorPawn;
		Context.InstigatorController = InstigatorController;
		Context.bApplyPayload = false;

		// 走统一管线：雷 + 自然 → 导电
		if (SourceCube)
		{
			SourceCube->ApplyElementalDamage(Context);
		}
		else
		{
			UCS_ElementComponent::ApplyElementalHit(Context);
		}
	}
}


void ACS_TrailGroup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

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
