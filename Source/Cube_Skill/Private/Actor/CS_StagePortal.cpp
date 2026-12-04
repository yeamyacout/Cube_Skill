// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_StagePortal.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_HealthComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Player/CS_GameInstance.h"
#include "UObject/ConstructorHelpers.h"

ACS_StagePortal::ACS_StagePortal()
{
	// 需要 Tick：激活后要靠它维持特效循环播放
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 触发范围作为根：摆位置时直接拖这个球
	TriggerVolume = CreateDefaultSubobject<USphereComponent>(TEXT("TriggerVolume"));
	SetRootComponent(TriggerVolume);
	TriggerVolume->InitSphereRadius(150.f);
	TriggerVolume->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerVolume->SetCollisionResponseToAllChannels(ECR_Overlap);
	TriggerVolume->SetGenerateOverlapEvents(true);
	// 只关心 Pawn 进入
	TriggerVolume->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 视觉：一个圆盘网格
	PortalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PortalMesh"));
	PortalMesh->SetupAttachment(TriggerVolume);
	PortalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PortalMesh->SetRelativeScale3D(FVector(1.f, 1.f, 0.05f));

	// 用引擎基础圆柱当光圈底座，避免依赖外部资源
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		PortalMesh->SetStaticMesh(CylinderMesh.Object);
		PortalMesh->SetRelativeScale3D(FVector(1.2f, 1.2f, 0.05f));
	}
}


void ACS_StagePortal::BeginPlay()
{
	Super::BeginPlay();

	// 初始状态：按需求完全隐藏，等 BOSS 死亡才出现
	if (bHideWhenInactive)
	{
		SetActorHiddenInGame(true);
		TriggerVolume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	else
	{
		TriggerVolume->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}

	TriggerVolume->OnComponentBeginOverlap.AddDynamic(this, &ACS_StagePortal::HandlePlayerEnter);

	// 没指定 BOSS 就自动找场景里的敌人
	if (!BossActor)
	{
		AutoFindBoss();
	}

	// 绑定 BOSS 的死亡事件
	if (BossActor)
	{
		if (UCS_HealthComponent* Health = BossActor->FindComponentByClass<UCS_HealthComponent>())
		{
			Health->OnDeath.AddDynamic(this, &ACS_StagePortal::HandleBossDeath);
			UE_LOG(LogTemp, Log, TEXT("[关卡出口] 已绑定 BOSS: %s"), *BossActor->GetName());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[关卡出口] BOSS %s 身上没有 HealthComponent，无法监听死亡"),
				*BossActor->GetName());
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[关卡出口] %s 没有指定 BOSS，光圈将保持隐藏"), *GetName());
	}
}


void ACS_StagePortal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 解绑，避免关卡卸载时残留委托
	if (IsValid(BossActor))
	{
		if (UCS_HealthComponent* Health = BossActor->FindComponentByClass<UCS_HealthComponent>())
		{
			Health->OnDeath.RemoveDynamic(this, &ACS_StagePortal::HandleBossDeath);
		}
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_StagePortal::AutoFindBoss()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);

	if (FoundEnemies.Num() > 0)
	{
		BossActor = Cast<ACS_EnemyCharacter>(FoundEnemies[0]);
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 自动找到 BOSS: %s（场景共 %d 个敌人）"),
			BossActor ? *BossActor->GetName() : TEXT("None"), FoundEnemies.Num());
	}
}


void ACS_StagePortal::HandleBossDeath(AActor* DamageCauser)
{
	UE_LOG(LogTemp, Log, TEXT("[关卡出口] BOSS 已死亡（击杀者: %s），激活光圈"),
		DamageCauser ? *DamageCauser->GetName() : TEXT("未知"));

	ActivatePortal();
}


void ACS_StagePortal::ActivatePortal()
{
	if (bPortalActive)
	{
		return;
	}

	bPortalActive = true;

	// 激活后开启 Tick，用于维持特效循环
	SetActorTickEnabled(true);

	// 显示
	SetActorHiddenInGame(false);

	// 开启触发
	TriggerVolume->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	// 生成光圈特效
	if (PortalFX && !PortalFXComp)
	{
		PortalFXComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			PortalFX,
			PortalMesh,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/false,
			/*bAutoActivate=*/true);

		// 应用缩放：SpawnSystemAttached 的 Scale 参数在部分版本会被忽略，
		// 生成后显式设一次更可靠。
		if (PortalFXComp)
		{
			PortalFXComp->SetWorldScale3D(FVector(PortalFXScale));
		}
	}

	// 用颜色标记激活状态，方便调试时一眼看出光圈已开
	if (PortalMesh && PortalMesh->GetStaticMesh())
	{
		if (UMaterialInstanceDynamic* MID = PortalMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), ActiveColor);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[关卡出口] 光圈已激活，目标关卡：%s"),
		NextLevelName.IsEmpty() ? TEXT("（未设置，作为最后一关）") : *NextLevelName);
}


void ACS_StagePortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	MaintainPortalFX(DeltaSeconds);
}


void ACS_StagePortal::MaintainPortalFX(float DeltaSeconds)
{
	if (!bPortalActive || !bLoopPortalFX || !PortalFXComp)
	{
		return;
	}

	FXRestartElapsed += DeltaSeconds;

	// 特效还在播就不管它
	if (PortalFXComp->IsActive())
	{
		return;
	}

	// 已停止：等够间隔后重启
	if (FXRestartElapsed < PortalFXRestartDelay)
	{
		return;
	}

	FXRestartElapsed = 0.f;

	// ReinitializeSystem 让模拟从头开始，比单纯 Activate 更彻底：
	// 一次性爆发的特效只有重新初始化才会重新发射粒子。
	PortalFXComp->ReinitializeSystem();
	PortalFXComp->SetWorldScale3D(FVector(PortalFXScale));
	PortalFXComp->Activate(true);
}


void ACS_StagePortal::HandlePlayerEnter(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!bPortalActive || bTravelled)
	{
		return;
	}

	// 只认玩家控制的 Pawn
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	// 最后一关：进入后不做任何事
	if (NextLevelName.IsEmpty())
	{
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 玩家进入光圈，但未设置下一关，保持原地"));
		return;
	}

	bTravelled = true;

	// 保存玩家状态，跨关卡延续
	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		FCSSavedPlayerState State;

		// 生命值
		if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
		{
			State.Health = Health->GetHealth();
			State.MaxHealth = Health->GetMaxHealth();
		}

		GI->SavePlayerState(State);
		GI->TravelToLevelWithFade(NextLevelName);
	}
	else
	{
		// GameInstance 没配置成 CS_GameInstance 时的兜底：直接切关
		UE_LOG(LogTemp, Warning, TEXT("[关卡出口] 找不到 CS_GameInstance，直接切关（玩家状态不会保留）"));
		UGameplayStatics::OpenLevel(this, FName(*NextLevelName));
	}
}
