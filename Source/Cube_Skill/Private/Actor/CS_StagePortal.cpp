// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_StagePortal.h"

#include "Actor/CS_EnemyTriggerBox.h"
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
	// 必须一开始就 Tick：光圈要靠每帧查询"BOSS 是否已被击杀"来决定显示，
	// 只在激活后才开 Tick 的话，未激活时永远查不到记录，也就永远不会亮。
	PrimaryActorTick.bStartWithTickEnabled = true;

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

	// 编辑器里选了 BOSS 类：直接用它，不需要场景里存在实例。
	// 这是"敌人运行时生成"场景下的唯一可用配置方式。
	if (BossClass)
	{
		BossClassCache = BossClass;
		RegisterBossClassWithGameInstance();
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 按类锁定 BOSS: %s（不需要场景实例）"),
			*BossClass->GetName());
	}
	else if (!BossActor)
	{
		// 没选类也没拖实例：退回自动查找（兼容老的摆放式关卡）
		AutoFindBoss();
	}

	// 绑定 BOSS 的死亡事件（仅"场景里摆了 BOSS"时才有实例可绑）
	if (BossActor)
	{
		// 记住 BOSS 的类：敌人会在玩家死亡时被销毁重建，
		// 保存类才能在之后按类找回新的那只。
		// 显式配了 BossClass 时以它为准，不被实例反推的类覆盖。
		if (!BossClass)
		{
			BossClassCache = BossActor->GetClass();
		}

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
	else if (!BossClass)
	{
		// BossClass 也没配，说明这个光圈确实没指定任何 BOSS。
		// （配了 BossClass 时不需要场景实例，这是正常状态，不该报警）
		UE_LOG(LogTemp, Warning, TEXT("[关卡出口] %s 既没有 BossClass 也没有 BossActor，光圈将保持隐藏"), *GetName());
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

	// 优先按已知的 BOSS 类查找，避免误绑到小怪身上。
	// 场景里可能有十几个 BP_EnemyCharacter 小怪，随便取第一个会绑错。
	if (BossClassCache)
	{
		TArray<AActor*> SameClassEnemies;
		UGameplayStatics::GetAllActorsOfClass(World, BossClassCache, SameClassEnemies);

		if (SameClassEnemies.Num() > 0)
		{
			BossActor = Cast<ACS_EnemyCharacter>(SameClassEnemies[0]);
			UE_LOG(LogTemp, Log, TEXT("[关卡出口] 按类找到 BOSS: %s（同类共 %d 个）"),
				BossActor ? *BossActor->GetName() : TEXT("None"), SameClassEnemies.Num());
			return;
		}
	}

	// 完全没有类信息时才退回"随便找一个"
	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);

	if (FoundEnemies.Num() > 0)
	{
		BossActor = Cast<ACS_EnemyCharacter>(FoundEnemies[0]);
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 自动找到 BOSS: %s（场景共 %d 个敌人）"),
			BossActor ? *BossActor->GetName() : TEXT("None"), FoundEnemies.Num());

		// 关键：把自动找到的 BOSS 类登记给 GameInstance。
		// 不登记的话，它死亡时的击杀记录会被"独一份"规则拦掉
		// （场景里同类的普通怪可能不止一个），
		// 表现为"光圈亮了一下又被掐灭"。
		if (BossActor)
		{
			BossClassCache = BossActor->GetClass();
			RegisterBossClassWithGameInstance();
		}
	}
}


void ACS_StagePortal::HandleBossDeath(AActor* DamageCauser)
{
	UE_LOG(LogTemp, Log, TEXT("[关卡出口] BOSS 已死亡（击杀者: %s），激活光圈"),
		DamageCauser ? *DamageCauser->GetName() : TEXT("未知"));

	// 立刻把 BOSS 标记为"已永久击杀"，这样之后玩家无论怎么死，
	// 光圈都不会再被重置，BOSS 也不会再刷回来。
	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (IsValid(BossActor))
		{
			BossClassCache = BossActor->GetClass();
		}

		if (BossClassCache)
		{
			GI->MarkEnemyKilled(BossClassCache);
		}
	}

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

	UE_LOG(LogTemp, Log, TEXT("[关卡出口] 光圈已激活，位置 %s，目标关卡：%s"),
		*GetActorLocation().ToCompactString(),
		NextLevelName.IsEmpty() ? TEXT("（未设置，作为最后一关）") : *NextLevelName);
}


void ACS_StagePortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	EnsureBossBinding();
	MaintainPortalFX(DeltaSeconds);
}


void ACS_StagePortal::EnsureBossBinding()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// ---------- 优先：配了刷怪盒就只看盒子 ----------
	// 刷怪盒生成的 Boss 在编辑器里没有实例，也没法靠类名查击杀记录
	// （同类的普通怪可能混在一起），直接问盒子最可靠。
	if (IsValid(BossSpawnBox))
	{
		// 盒子还没触发（Boss 没刷出来）或 Boss 还活着 → 光圈保持关闭
		const bool bBoxBossDead = BossSpawnBox->HasTriggered() && BossSpawnBox->IsEnemyDefeated();

		if (bBoxBossDead)
		{
			if (!bPortalActive)
			{
				UE_LOG(LogTemp, Log, TEXT("[关卡出口] 刷怪盒 %s 的 Boss 已被击败，激活光圈"),
					*BossSpawnBox->GetName());
				ActivatePortal();
			}
		}
		else if (bPortalActive)
		{
			DeactivatePortal();
		}

		return;
	}

	// 第一次运行时确定本关的 BOSS 类（按实例上拖的 BossActor，或自动找）
	if (!BossClassCache)
	{
		RefreshBossClassFromScene();
		if (!BossClassCache)
		{
			return;   // 场景里还没有敌人（加载中），下一帧再试
		}
	}

	// ---------- 核心：每帧只查"击杀记录"，不依赖事件绑定 ----------
	// 之前靠 HealthComponent->OnDeath 绑定，但敌人会在玩家死亡时被销毁重建，
	// 旧绑定跟着对象一起消失，新 BOSS 死亡时光圈收不到通知。
	// 改成查记录后就没有这个脆弱的依赖了：
	// 不管哪只 BOSS 死、死了几次、重建过几次，只看"这个类被击杀过没有"。
	const bool bBossKilled = GI->IsEnemyKilled(BossClassCache);

	if (bBossKilled)
	{
		if (!bPortalActive)
		{
			UE_LOG(LogTemp, Log, TEXT("[关卡出口] 查到 BOSS 已被击败，激活光圈"));
			ActivatePortal();
		}
		return;
	}

	// BOSS 还没被打死：光圈保持隐藏（玩家死在 BOSS 手上时要重新打一遍）
	if (bPortalActive)
	{
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] BOSS 尚未被击败，光圈复位为隐藏"));
		DeactivatePortal();
	}
}


void ACS_StagePortal::RefreshBossClassFromScene()
{
	// ---------- 1. 编辑器里显式选的类：优先级最高 ----------
	// 这条路径不要求场景里存在实例，所以运行时生成的 BOSS 也适用。
	if (BossClass)
	{
		BossClassCache = BossClass;
		RegisterBossClassWithGameInstance();
		return;
	}

	// ---------- 2. 实例上拖入的 BossActor ----------
	if (IsValid(BossActor))
	{
		BossClassCache = BossActor->GetClass();
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 没指定就按"独一份"来猜：初始快照里只出现一次的类当作 BOSS
	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->HasLevelEnemyInitStates())
		{
			TMap<UClass*, int32> ClassCounts;
			for (const FCSLevelEnemyInitState& Init : GI->GetLevelEnemyInitStates())
			{
				UClass* InitClass = Init.EnemyClass ? Init.EnemyClass.Get() : nullptr;
				if (InitClass)
				{
					ClassCounts.FindOrAdd(InitClass)++;
				}
			}

			for (const TPair<UClass*, int32>& Pair : ClassCounts)
			{
				if (Pair.Value == 1)
				{
					BossClassCache = Pair.Key;
					UE_LOG(LogTemp, Log, TEXT("[关卡出口] 按独一份规则确定 BOSS 类: %s"),
						*Pair.Key->GetName());
					return;
				}
			}
		}
	}

	// 最后兜底：随便找场景里第一个敌人
	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);
	if (FoundEnemies.Num() > 0)
	{
		BossClassCache = FoundEnemies[0]->GetClass();
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 兜底取第一个敌人的类作为 BOSS: %s"),
			*BossClassCache->GetName());
	}
}


void ACS_StagePortal::RegisterBossClassWithGameInstance()
{
	if (!BossClass)
	{
		return;
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		// 幂等，可以每帧调；真正需要的只有 BeginPlay 那一次
		GI->RegisterBossClass(BossClass);
	}
}


void ACS_StagePortal::DeactivatePortal()
{
	if (!bPortalActive)
	{
		return;
	}

	bPortalActive = false;

	// 回到隐藏状态：BOSS 还活着时玩家不该看到出口
	if (bHideWhenInactive)
	{
		SetActorHiddenInGame(true);
		if (TriggerVolume)
		{
			TriggerVolume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	if (PortalFXComp)
	{
		PortalFXComp->Deactivate();
	}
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

	// 地图3（L_CursedPlateau3）出口光圈 = 「最终试炼」入口：
	// 只有通关过（胜利界面弹过并落盘）才放行，未通关时原地不动，
	// 避免玩家在没打完流程前提前摸到试炼关。
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	const FString MapName = GetWorld() ? GetWorld()->GetMapName() : FString();
	const bool bFinalTrialPortal = MapName.Contains(TEXT("CursedPlateau3"));

	if (bFinalTrialPortal && (!GI || !GI->IsGameCleared()))
	{
		UE_LOG(LogTemp, Log,
			TEXT("[最终试炼] 光圈未生效：尚未通关（地图 %s）"), *MapName);
		return;
	}

	// 地图3 的光圈没配下一关时，默认就指向最终试炼关
	FString TravelTarget = NextLevelName;
	if (bFinalTrialPortal && TravelTarget.IsEmpty())
	{
		TravelTarget = TEXT("TestMap");
	}

	// 其余关卡的光圈没配目标 = 已经是最后一关，保持原地
	if (TravelTarget.IsEmpty())
	{
		UE_LOG(LogTemp, Log, TEXT("[关卡出口] 玩家进入光圈，但未设置下一关，保持原地"));
		return;
	}

	bTravelled = true;

	// 保存玩家状态，跨关卡延续
	if (GI)
	{
		FCSSavedPlayerState State;

		// 生命值
		if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
		{
			State.Health = Health->GetHealth();
			State.MaxHealth = Health->GetMaxHealth();
		}

		GI->SavePlayerState(State);

		// 清掉上一关的读档点：换关卡后应该从新关的出生点开始。
		// 不清的话，玩家在新关还没踩过存档点就死，会复活到上一关那个
		// Boss 检查点的坐标上——而那坐标在新关里往往悬在半空或地图外。
		GI->ClearCheckpoint();

		// 只有"从光圈进过试炼"才解锁主菜单的入口按钮
		if (bFinalTrialPortal)
		{
			GI->SetTrialUnlocked(true);
		}

		GI->TravelToLevelWithFade(TravelTarget);
	}
	else
	{
		// GameInstance 没配置成 CS_GameInstance 时的兜底：直接切关
		UE_LOG(LogTemp, Warning, TEXT("[关卡出口] 找不到 CS_GameInstance，直接切关（玩家状态不会保留）"));
		UGameplayStatics::OpenLevel(this, FName(*TravelTarget));
	}
}
