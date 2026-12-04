// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_Checkpoint.h"

#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
#include "UObject/ConstructorHelpers.h"

ACS_Checkpoint::ACS_Checkpoint()
{
	PrimaryActorTick.bCanEverTick = false;

	// 触发盒作为根：摆位置直接拖它
	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);
	TriggerBox->SetBoxExtent(FVector(150.f, 150.f, 100.f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerBox->SetGenerateOverlapEvents(true);

	// 视觉：一个扁圆环，贴地
	IndicatorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("IndicatorMesh"));
	IndicatorMesh->SetupAttachment(TriggerBox);
	IndicatorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	IndicatorMesh->SetRelativeScale3D(FVector(1.5f, 1.5f, 0.05f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> RingMesh(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (RingMesh.Succeeded())
	{
		IndicatorMesh->SetStaticMesh(RingMesh.Object);
	}
}


void ACS_Checkpoint::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_Checkpoint::HandleBeginOverlap);
	}

	// 未激活配色
	if (IndicatorMesh)
	{
		if (UMaterialInstanceDynamic* MID = IndicatorMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), InactiveColor);
		}
	}

	// 特效
	if (CheckpointFX)
	{
		CheckpointFXComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			CheckpointFX, IndicatorMesh, NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/false, /*bAutoActivate=*/false);
	}

	UE_LOG(LogTemp, Log, TEXT("[读档点] %s 就绪，位置 %s，触发范围 %s"),
		*GetName(), *GetActorLocation().ToCompactString(), *TriggerExtent.ToCompactString());
}


void ACS_Checkpoint::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	// 已经存过且不需要重复存，直接返回
	if (bActivated && !bResaveEveryEntry)
	{
		return;
	}

	ActivateFromPlayer(Pawn);
}


void ACS_Checkpoint::ActivateFromPlayer(AActor* PlayerActor)
{
	APawn* Pawn = Cast<APawn>(PlayerActor);
	if (!Pawn)
	{
		return;
	}

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[读档点] 找不到 CS_GameInstance，无法存档"));
		return;
	}

	FCSCheckpointData Data;
	Data.PlayerLocation = Pawn->GetActorLocation();
	Data.PlayerRotation = Pawn->GetActorRotation();

	if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
	{
		Data.PlayerHealth = Health->GetHealth();
	}
	else
	{
		// 没血量组件时给个非零值，让 IsValid() 成立
		Data.PlayerHealth = 1.f;
	}

	// 记录已解锁的方块，复活后玩家不用重新收集
	if (ACS_PlayerController* PC = Cast<ACS_PlayerController>(Pawn->GetController()))
	{
		Data.UnlockedCubeClasses = PC->GetSwitchableProjectiles();
	}

	// 记录这个读档点负责复活的敌人：存它们的出生点
	// 魂类做法——玩家死亡后敌人回到关卡原始摆放位置并回满血，
	// 而不是"回到玩家存档时它们追到哪儿"
	for (const TObjectPtr<ACS_EnemyCharacter>& Enemy : EnemiesToReset)
	{
		if (!IsValid(Enemy))
		{
			continue;
		}

		FCSCheckpointEnemySnapshot Snapshot;
		Snapshot.EnemyPath = FSoftObjectPath(Enemy.Get());

		// 出生点优先取敌人第一次生成时的位置；没有记录过就用当前位置
		// （敌人被打飞后当前位置会偏移，所以出生点应该在生成时记录）
		Snapshot.SpawnLocation = Enemy->GetSpawnLocationCached();
		Snapshot.SpawnRotation = Enemy->GetSpawnRotationCached();

		// 记录存档瞬间是否还活着：已经打死的敌人不该在下次死亡时刷回来
		if (UCS_HealthComponent* EnemyHealth = Enemy->FindComponentByClass<UCS_HealthComponent>())
		{
			Snapshot.bWasAlive = !EnemyHealth->IsDead();
		}

		Data.EnemiesToReset.Add(Snapshot);
	}

	GI->SaveCheckpoint(Data);

	bActivated = true;
	ApplyActivatedVisuals();

	UE_LOG(LogTemp, Log, TEXT("[读档点] %s 记录敌人出生点 %d 个"),
		*GetName(), Data.EnemiesToReset.Num());
}


void ACS_Checkpoint::ApplyActivatedVisuals()
{
	if (IndicatorMesh)
	{
		if (UMaterialInstanceDynamic* MID = IndicatorMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), ActiveColor);
		}
	}

	if (CheckpointFXComp)
	{
		CheckpointFXComp->Activate(true);
	}

	UE_LOG(LogTemp, Log, TEXT("[读档点] %s 已激活"), *GetName());
}
