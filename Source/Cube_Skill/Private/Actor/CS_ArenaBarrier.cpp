// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_ArenaBarrier.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

ACS_ArenaBarrier::ACS_ArenaBarrier()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	// 触发区
	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);
	TriggerBox->SetBoxExtent(FVector(200.f, 200.f, 150.f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerBox->SetGenerateOverlapEvents(true);

	// 空气墙：初始关闭，完全不可见
	BarrierWall = CreateDefaultSubobject<UBoxComponent>(TEXT("BarrierWall"));
	BarrierWall->SetupAttachment(TriggerBox);
	BarrierWall->SetBoxExtent(FVector(20.f, 300.f, 250.f));
	BarrierWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BarrierWall->SetCollisionResponseToAllChannels(ECR_Ignore);
	BarrierWall->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	BarrierWall->SetGenerateOverlapEvents(false);
	BarrierWall->SetHiddenInGame(true);
}


void ACS_ArenaBarrier::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_ArenaBarrier::HandleBeginOverlap);
		TriggerBox->OnComponentEndOverlap.AddDynamic(this, &ACS_ArenaBarrier::HandleEndOverlap);
	}

	if (BarrierWall)
	{
		BarrierWall->SetBoxExtent(BarrierExtent, false);
		BarrierWall->SetRelativeLocation(BarrierOffset);
	}

	RefreshBarrier();

	// 绑定 Boss 死亡
	if (!BossActor)
	{
		TArray<AActor*> FoundEnemies;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_EnemyCharacter::StaticClass(), FoundEnemies);
		if (FoundEnemies.Num() > 0)
		{
			BossActor = Cast<ACS_EnemyCharacter>(FoundEnemies[0]);
		}
	}

	if (BossActor)
	{
		if (UCS_HealthComponent* Health = BossActor->FindComponentByClass<UCS_HealthComponent>())
		{
			Health->OnDeath.AddDynamic(this, &ACS_ArenaBarrier::HandleBossDeath);
		}
		UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 已绑定 Boss: %s"), *GetName(), *BossActor->GetName());
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[空气墙] %s 没有指定 Boss，墙不会自动解除"), *GetName());
	}

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 就绪，触发区 %s，墙面尺寸 %s"),
		*GetName(), *TriggerExtent.ToCompactString(), *BarrierExtent.ToCompactString());
}


void ACS_ArenaBarrier::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(BossActor))
	{
		if (UCS_HealthComponent* Health = BossActor->FindComponentByClass<UCS_HealthComponent>())
		{
			Health->OnDeath.RemoveDynamic(this, &ACS_ArenaBarrier::HandleBossDeath);
		}
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_ArenaBarrier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if ENABLE_DRAW_DEBUG
	if (bShowDebugShapes)
	{
		// 橙色 = 触发区（玩家走进来就锁场）
		if (TriggerBox)
		{
			DrawDebugBox(GetWorld(), TriggerBox->GetComponentLocation(),
				TriggerBox->GetUnscaledBoxExtent(),
				TriggerBox->GetComponentQuat(), FColor::Orange, false, -1.f, 0, 2.f);
		}

		// 红色 = 空气墙（实际挡人的位置）
		if (BarrierWall)
		{
			DrawDebugBox(GetWorld(), BarrierWall->GetComponentLocation(),
				BarrierWall->GetUnscaledBoxExtent(),
				BarrierWall->GetComponentQuat(),
				bBarrierUp ? FColor::Red : FColor(80, 40, 40), false, -1.f, 0, 3.f);
		}
	}
#endif
}


void ACS_ArenaBarrier::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	// 进入时不做事：此时还分不清玩家是往房间走还是只在门口探头。
	// 真正的升墙判断放在 HandleEndOverlap。
}


void ACS_ArenaBarrier::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	// Boss 死了不用再封
	if (bBossDefeated || bBarrierUp)
	{
		return;
	}

	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	// 关键判断：只有玩家已经进到墙的"房间内侧"才封门。
	// 如果他是往门外退，说明还没打算进去，这时封门会把他关在外面进不来。
	if (!IsInsideRoom(Pawn->GetActorLocation()))
	{
		UE_LOG(LogTemp, Verbose, TEXT("[空气墙] %s 玩家离开触发区但在门外侧，不封"), *GetName());
		return;
	}

	RaiseBarrier();
}


bool ACS_ArenaBarrier::IsInsideRoom(const FVector& WorldLocation) const
{
	if (!BarrierWall)
	{
		return true;
	}

	// 用墙面自身的前向（+X）作为"朝向房间内"的方向。
	// 玩家位置投影到这条轴上：正值 = 房间内，负值 = 门外。
	const FVector WallForward = BarrierWall->GetForwardVector();
	const FVector ToPlayer = WorldLocation - BarrierWall->GetComponentLocation();

	return FVector::DotProduct(ToPlayer, WallForward) > 0.f;
}


void ACS_ArenaBarrier::RaiseBarrier()
{
	if (bBarrierUp || bBossDefeated)
	{
		return;
	}

	bBarrierUp = true;
	RefreshBarrier();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 已升起，玩家被限制在房间内"), *GetName());

	// 多入口联动：玩家从 A 口进来时，B 口的墙也要一起升起，
	// 否则他能从没堵住的那个口直接跑出房间。
	if (bLinkWithOtherBarriers)
	{
		ApplyToAllBarriers(true);
	}
}


void ACS_ArenaBarrier::LowerBarrier()
{
	if (!bBarrierUp)
	{
		return;
	}

	bBarrierUp = false;
	RefreshBarrier();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 已落下"), *GetName());

	if (bLinkWithOtherBarriers)
	{
		ApplyToAllBarriers(false);
	}
}


void ACS_ArenaBarrier::ApplyToAllBarriers(bool bRaise)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_ArenaBarrier::StaticClass(), Found);

	for (AActor* Actor : Found)
	{
		ACS_ArenaBarrier* Other = Cast<ACS_ArenaBarrier>(Actor);
		// 跳过自己，避免递归（自己已经处理过了）
		if (!Other || Other == this || !Other->bLinkWithOtherBarriers)
		{
			continue;
		}

		// 直接改状态，不再走 RaiseBarrier/LowerBarrier 以免再次广播
		Other->bBarrierUp = bRaise;
		Other->RefreshBarrier();

		UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 联动%s"),
			*Other->GetName(), bRaise ? TEXT("升起") : TEXT("落下"));
	}
}


void ACS_ArenaBarrier::RefreshBarrier()
{
	if (!BarrierWall)
	{
		return;
	}

	// 升起时对 Pawn 通道阻挡；落下时彻底关闭
	BarrierWall->SetCollisionEnabled(
		bBarrierUp ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}


void ACS_ArenaBarrier::HandleBossDeath(AActor* DamageCauser)
{
	bBossDefeated = true;
	LowerBarrier();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] Boss 已被击败，阻挡解除"));
}
