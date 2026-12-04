// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_BossCheckpoint.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
#include "UObject/ConstructorHelpers.h"

ACS_BossCheckpoint::ACS_BossCheckpoint()
{
	PrimaryActorTick.bCanEverTick = false;

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);
	TriggerBox->SetBoxExtent(FVector(150.f, 150.f, 100.f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerBox->SetGenerateOverlapEvents(true);

	// 地面圆环做视觉提示（不影响碰撞）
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


void ACS_BossCheckpoint::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_BossCheckpoint::HandleBeginOverlap);
	}

	if (IndicatorMesh)
	{
		if (UMaterialInstanceDynamic* MID = IndicatorMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), InactiveColor);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[Boss存档点] %s 就绪，位置 %s"),
		*GetName(), *GetActorLocation().ToCompactString());
}


void ACS_BossCheckpoint::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	if (bActivated && !bResaveEveryEntry)
	{
		return;
	}

	SaveCheckpoint(Pawn);
}


void ACS_BossCheckpoint::SaveCheckpoint(AActor* PlayerActor)
{
	APawn* Pawn = Cast<APawn>(PlayerActor);
	if (!Pawn)
	{
		return;
	}

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Boss存档点] 找不到 CS_GameInstance"));
		return;
	}

	FCSCheckpointData Data;

	// 复活位置就是本 Actor 的位置 —— 摆在哪就在哪复活
	Data.PlayerLocation = GetActorLocation();
	Data.PlayerRotation = Pawn->GetActorRotation();

	if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
	{
		Data.PlayerHealth = Health->GetHealth();
	}
	else
	{
		Data.PlayerHealth = 1.f;
	}

	// 已解锁方块
	if (ACS_PlayerController* PC = Cast<ACS_PlayerController>(Pawn->GetController()))
	{
		Data.UnlockedCubeClasses = PC->GetSwitchableProjectiles();
	}

	// 魂类做法：存档点会把整张图的小怪都刷回来，不只刷 Boss。
	// 所以先收进场景里所有敌人，BossActor 若已在其中自然包含。
	{
		TArray<AActor*> FoundEnemies;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_EnemyCharacter::StaticClass(), FoundEnemies);

		for (AActor* EnemyActor : FoundEnemies)
		{
			ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(EnemyActor);
			if (!IsValid(Enemy))
			{
				continue;
			}

			FCSCheckpointEnemySnapshot Snapshot;
			Snapshot.EnemyPath = FSoftObjectPath(Enemy);
			Snapshot.EnemyClass = Enemy->GetClass();
			Snapshot.SpawnLocation = Enemy->GetSpawnLocationCached();
			Snapshot.SpawnRotation = Enemy->GetSpawnRotationCached();

			// 默认按存活处理；血量组件尚未初始化时不能误判成尸体
			Snapshot.bWasAlive = true;
			if (UCS_HealthComponent* H = Enemy->FindComponentByClass<UCS_HealthComponent>())
			{
				Snapshot.bWasAlive = !H->IsDead();
			}

			Data.EnemiesToReset.Add(Snapshot);
		}

		UE_LOG(LogTemp, Log, TEXT("[Boss存档点] 收集到 %d 个敌人（含 Boss）"), FoundEnemies.Num());
	}

	GI->SaveCheckpoint(Data);

	bActivated = true;
	ApplyActivatedVisuals();

	UE_LOG(LogTemp, Log, TEXT("[Boss存档点] %s 已存档：位置 %s，Boss %d 个"),
		*GetName(), *Data.PlayerLocation.ToCompactString(), Data.EnemiesToReset.Num());
}


void ACS_BossCheckpoint::ApplyActivatedVisuals()
{
	if (IndicatorMesh)
	{
		if (UMaterialInstanceDynamic* MID = IndicatorMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), ActiveColor);
		}
	}
}
