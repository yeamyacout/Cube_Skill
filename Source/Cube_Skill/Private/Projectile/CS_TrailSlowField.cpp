// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailSlowField.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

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

	// 已减速敌人的恢复计时（每帧推进，保证离开雾后按 SlowDuration 准时恢复）
	UpdateSlowedEnemies(DeltaSeconds);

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
	// 否则会对它重复施加多次减速（速度被反复乘算，几乎原地不动）。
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

	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		UCharacterMovementComponent* MoveComp = Enemy ? Enemy->GetCharacterMovement() : nullptr;
		if (!MoveComp || SlowDuration <= 0.f)
		{
			continue;
		}

		// 关键：用字段记录"这个敌人是否已被本减速场减速过"，
		// 而不是靠比较速度值反推。
		// 原因：MarWalkSpeed 可能被玩家/其它系统同时修改，靠比值猜测会误判，
		// 导致把已经减速的值当成原始值，恢复时永远回不到正常速度。
		FEnemySlowState* Existing = SlowedEnemies.Find(Enemy);
		if (Existing)
		{
			// 已经被本场减速：不再重复乘算，只把恢复时间往后推
			Existing->RemainingTime = SlowDuration;
			continue;
		}

		FEnemySlowState& State = SlowedEnemies.Add(Enemy);
		State.OriginalSpeed = MoveComp->MaxWalkSpeed;
		State.SlowedSpeed = State.OriginalSpeed * (1.f - SlowRatio);
		State.MoveComp = MoveComp;
		State.RemainingTime = SlowDuration;

		MoveComp->MaxWalkSpeed = State.SlowedSpeed;
	}
}


void ACS_TrailSlowField::UpdateSlowedEnemies(float DeltaSeconds)
{
	UWorld* World = GetWorld();

	for (auto It = SlowedEnemies.CreateIterator(); It; ++It)
	{
		ACS_EnemyCharacter* Enemy = It.Key().Get();
		FEnemySlowState& State = It.Value();

		if (!Enemy)
		{
			// 敌人已销毁，直接丢弃记录（不需要恢复速度）
			It.RemoveCurrent();
			continue;
		}

		State.RemainingTime -= DeltaSeconds;
		if (State.RemainingTime > 0.f)
		{
			continue;
		}

		// 到期恢复：只有当前值仍是本次设置的减速值才还原，
		// 避免覆盖掉期间其它系统施加的加速/减速效果。
		if (UCharacterMovementComponent* MC = State.MoveComp.Get())
		{
			if (FMath::IsNearlyEqual(MC->MaxWalkSpeed, State.SlowedSpeed, 1.f))
			{
				MC->MaxWalkSpeed = State.OriginalSpeed;
			}
		}

		It.RemoveCurrent();
	}
}
