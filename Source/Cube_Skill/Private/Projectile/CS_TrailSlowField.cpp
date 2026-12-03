// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailSlowField.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_ElementComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

ACS_TrailSlowField::ACS_TrailSlowField()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	// 纯逻辑 Actor，不需要任何表现组件
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 不参与碰撞/渲染，避免影响其它系统的查询结果
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
}


void ACS_TrailSlowField::InitField(const TArray<FVector>& InPoints, float InRadius, float InSlowRatio,
	float InSlowDuration, float InCheckInterval, float InLifetime, AActor* InIgnoreActor)
{
	Points = InPoints;
	SlowRadius = FMath::Max(InRadius, 1.f);
	SlowRatio = FMath::Clamp(InSlowRatio, 0.f, 1.f);
	SlowDuration = FMath::Max(InSlowDuration, 0.f);
	CheckInterval = FMath::Max(InCheckInterval, 0.05f);
	RemainingLifetime = FMath::Max(InLifetime, 0.f);
	IgnoredActor = InIgnoreActor;

	// 没有任何雾点就直接自我了断，不留空 Actor 在场景里
	if (Points.Num() == 0 || RemainingLifetime <= 0.f)
	{
		Destroy();
	}
}


void ACS_TrailSlowField::BeginPlay()
{
	Super::BeginPlay();

	// 立刻结算一次：接管时敌人可能已经站在雾里，等一个检测间隔才生效会漏掉
	ApplySlowToEnemiesInField();
}


void ACS_TrailSlowField::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_TrailSlowField::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	RemainingLifetime -= DeltaSeconds;
	if (RemainingLifetime <= 0.f)
	{
		Destroy();
		return;
	}

	ElapsedSinceCheck += DeltaSeconds;
	if (ElapsedSinceCheck >= CheckInterval)
	{
		ElapsedSinceCheck = 0.f;
		ApplySlowToEnemiesInField();
	}
}


void ACS_TrailSlowField::ApplySlowToEnemiesInField()
{
	UWorld* World = GetWorld();
	if (!World || Points.Num() == 0)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailSlowField), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	const FCollisionShape Shape = FCollisionShape::MakeSphere(SlowRadius);
	TArray<FOverlapResult> Overlaps;

	// 同一敌人可能同时落在多团雾的重叠区，必须先去重，
	// 否则会对它重复施加多次减速。
	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const FVector& Point : Points)
	{
		Overlaps.Reset();

		if (!World->OverlapMultiByObjectType(
			Overlaps, Point, FQuat::Identity,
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

	AActor* SourceActor = IgnoredActor.Get();
	APawn* SourcePawn = Cast<APawn>(SourceActor);
	AController* SourceController = SourcePawn ? SourcePawn->GetController() : nullptr;

	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy || SlowDuration <= 0.f)
		{
			continue;
		}

		// 减速由属性组件统一维护：重复命中只刷新时长，
		// 多来源不会再互相覆盖 MaxWalkSpeed。
		if (UCS_ElementComponent* Comp = Enemy->FindComponentByClass<UCS_ElementComponent>())
		{
			Comp->ApplyStatus(CSElementTags::Slow(), SourceActor, SourceController, true);
		}
	}
}
