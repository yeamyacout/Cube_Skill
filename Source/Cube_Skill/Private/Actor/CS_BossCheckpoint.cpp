// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_BossCheckpoint.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
#include "UI/CS_InteractPromptWidget.h"
#include "Components/InputComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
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

	// 复活锚点：标"玩家脚底站哪、朝哪"，复活管理器按它的世界变换放玩家。
	// 默认压在触发盒底面（盒半高 100），所以摆在平地上时箭头正好落地——
	// 这样策划不用自己算"胶囊半高"，拖到地面就是对的落点。
	RespawnAnchor = CreateDefaultSubobject<UArrowComponent>(TEXT("RespawnAnchor"));
	RespawnAnchor->SetupAttachment(TriggerBox);
	RespawnAnchor->SetRelativeLocation(FVector(0.f, 0.f, -100.f));
	RespawnAnchor->ArrowColor = FColor(80, 200, 255);
	RespawnAnchor->ArrowSize = 1.2f;
	RespawnAnchor->SetHiddenInGame(true);
}


void ACS_BossCheckpoint::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_BossCheckpoint::HandleBeginOverlap);
		TriggerBox->OnComponentEndOverlap.AddDynamic(this, &ACS_BossCheckpoint::HandleEndOverlap);
	}

	if (IndicatorMesh)
	{
		if (UMaterialInstanceDynamic* MID = IndicatorMesh->CreateDynamicMaterialInstance(0))
		{
			MID->SetVectorParameterValue(TEXT("Color"), InactiveColor);
		}
	}

	// 特效：先建好但不激活，玩家走进范围内才循环播放
	if (CheckpointFX && IsValid(IndicatorMesh))
	{
		CheckpointFXComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			CheckpointFX, IndicatorMesh, NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/false, /*bAutoActivate=*/false);

		if (CheckpointFXComp)
		{
			CheckpointFXComp->SetWorldScale3D(FVector(CheckpointFXScale));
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

	// 玩家进入：播特效 + 显示提示 + 允许按 F 回血
	OverlappingPawn = Pawn;

	if (CheckpointFXComp)
	{
		CheckpointFXComp->ReinitializeSystem();
		CheckpointFXComp->Activate(true);
	}

	ShowPrompt(true);

	if (bActivated && !bResaveEveryEntry)
	{
		return;
	}

	SaveCheckpoint(Pawn);
}


void ACS_BossCheckpoint::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	OverlappingPawn = nullptr;

	if (CheckpointFXComp)
	{
		CheckpointFXComp->Deactivate();
	}

	ShowPrompt(false);
}


void ACS_BossCheckpoint::ShowPrompt(bool bShow)
{
	if (!bShow)
	{
		if (PromptWidget)
		{
			PromptWidget->RemoveFromParent();
			PromptWidget = nullptr;
		}

		if (HealInputHandle != INDEX_NONE)
		{
			if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
			{
				if (UInputComponent* IC = PC->InputComponent)
				{
					if (IC->KeyBindings.IsValidIndex(HealInputHandle))
					{
						IC->KeyBindings.RemoveAt(HealInputHandle);
					}
				}
			}
			HealInputHandle = INDEX_NONE;
		}
		return;
	}

	if (!bEnableHealOnInteract)
	{
		return;
	}

	if (!PromptWidget && IsValid(OverlappingPawn.Get()))
	{
		if (APlayerController* PC = Cast<APlayerController>(OverlappingPawn->GetController()))
		{
			// 优先用检查点上指定的控件类（在 UMG Designer 里做的 WBP），
			// 没指定才退回内置的纯 C++ 样式。
			UClass* WidgetClass = PromptWidgetClass
				? PromptWidgetClass.Get()
				: UCS_InteractPromptWidget::StaticClass();

			PromptWidget = CreateWidget<UUserWidget>(PC, WidgetClass);

			// 是我们自己的提示控件就顺便把文案填进去；
			// 用户自定义的 WBP 一般不继承本类，文案由它自己写死。
			if (UCS_InteractPromptWidget* CSWidget = Cast<UCS_InteractPromptWidget>(PromptWidget))
			{
				CSWidget->SetPromptText(PromptText);
			}

			if (PromptWidget)
			{
				PromptWidget->AddToViewport(10);
			}

			if (UInputComponent* IC = PC->InputComponent)
			{
				FInputKeyBinding KeyBinding(FInputChord(EKeys::F), IE_Pressed);
				KeyBinding.KeyDelegate.BindDelegate(this, &ACS_BossCheckpoint::HandleHealInput);

				HealInputHandle = IC->KeyBindings.Num();
				IC->KeyBindings.Add(MoveTemp(KeyBinding));
			}
		}
	}
}


void ACS_BossCheckpoint::HandleHealInput()
{
	APawn* Pawn = OverlappingPawn.Get();
	if (!Pawn)
	{
		return;
	}

	UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>();
	if (!Health)
	{
		return;
	}

	const float Before = Health->GetHealth();
	Health->SetHealth(Health->GetMaxHealth());

	UE_LOG(LogTemp, Log, TEXT("[Boss存档点] 玩家在此处回血：%.0f -> %.0f"), Before, Health->GetHealth());
}


FTransform ACS_BossCheckpoint::GetRespawnTransform() const
{
	// 有锚点就用锚点（策划在关卡里拖的那个），没有则退回 Actor 自身，
	// 避免异常情况下把玩家送到世界原点。
	if (RespawnAnchor)
	{
		return RespawnAnchor->GetComponentTransform();
	}

	return GetActorTransform();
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

	// 兜底坐标：旧存档 / 找不到本存档点时用（锚点才是真正的落点，见 GetRespawnTransform）
	Data.PlayerLocation = GetActorLocation();
	Data.PlayerRotation = Pawn->GetActorRotation();

	// 记录是哪个存档点存的档：复活时按名字找回它，读复活锚点的实时位置。
	// 这样策划在编辑器里挪了锚点立即生效，不用让玩家重新踩一次触发盒。
	Data.CheckpointActorName = GetFName();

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

			// 刷怪盒临时生成的敌人不进读档名单：进了就会在复活时被原样刷回来，
			// 而刷怪盒也已复位准备重刷，同一位置会出现两只。
			if (Enemy->IsSpawnedByTriggerBox())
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

	// 玩家进过这个存档点之后，BOSS 才开始行动。
	// 之前 BOSS 一直是待命状态（行为树停着，站在房间里不动），
	// 这里统一把它们放出来。
	ActivateAllDormantBosses();

	UE_LOG(LogTemp, Log, TEXT("[Boss存档点] %s 已存档：位置 %s，Boss %d 个"),
		*GetName(), *Data.PlayerLocation.ToCompactString(), Data.EnemiesToReset.Num());
}


void ACS_BossCheckpoint::ActivateAllDormantBosses()
{
	// 只激活本存档点配置的 Boss，不再扫描全场景。
	// 一关有多个 Boss 房时，玩家进哪个房间的存档点就只放开那个房间的 Boss，
	// 其他房间的 Boss 保持待命，不会被隔墙激活。
	int32 ActivatedCount = 0;

	for (const TObjectPtr<ACS_EnemyCharacter>& Boss : BossesToActivate)
	{
		if (!IsValid(Boss))
		{
			continue;
		}

		if (Boss->IsDormant())
		{
			Boss->ActivateCombat();
			ActivatedCount++;
		}
	}

	if (BossesToActivate.Num() == 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[Boss存档点] %s 没有配置 BossesToActivate，不会激活任何 Boss"), *GetName());
	}
	else
	{
		UE_LOG(LogTemp, Log, TEXT("[Boss存档点] 激活了 %d / %d 个配置的 Boss"),
			ActivatedCount, BossesToActivate.Num());
	}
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
