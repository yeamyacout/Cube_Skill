// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_Checkpoint.h"

#include "Components/BoxComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
#include "UI/CS_InteractPromptWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/InputComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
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


void ACS_Checkpoint::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_Checkpoint::HandleBeginOverlap);
		TriggerBox->OnComponentEndOverlap.AddDynamic(this, &ACS_Checkpoint::HandleEndOverlap);
	}

	// 未激活配色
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

	// 玩家进入：播特效 + 显示提示 + 允许按 F 回血
	OverlappingPawn = Pawn;

	if (CheckpointFXComp)
	{
		CheckpointFXComp->ReinitializeSystem();
		CheckpointFXComp->Activate(true);
	}

	ShowPrompt(true);

	// 已经存过且不需要重复存，直接返回（但仍然允许回血）
	if (bActivated && !bResaveEveryEntry)
	{
		return;
	}

	ActivateFromPlayer(Pawn);
}


void ACS_Checkpoint::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	// 玩家离开：停特效、收起提示
	OverlappingPawn = nullptr;

	if (CheckpointFXComp)
	{
		CheckpointFXComp->Deactivate();
	}

	ShowPrompt(false);
}


void ACS_Checkpoint::ShowPrompt(bool bShow)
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

	// 显示提示控件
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
				KeyBinding.KeyDelegate.BindDelegate(this, &ACS_Checkpoint::HandleHealInput);

				HealInputHandle = IC->KeyBindings.Num();
				IC->KeyBindings.Add(MoveTemp(KeyBinding));
			}
		}
	}
}


void ACS_Checkpoint::HandleHealInput()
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

	UE_LOG(LogTemp, Log, TEXT("[读档点] 玩家在此处回血：%.0f -> %.0f"), Before, Health->GetHealth());
}


FTransform ACS_Checkpoint::GetRespawnTransform() const
{
	// 有锚点就用锚点（策划在关卡里拖的那个），没有则退回 Actor 自身，
	// 避免异常情况下把玩家送到世界原点。
	if (RespawnAnchor)
	{
		return RespawnAnchor->GetComponentTransform();
	}

	return GetActorTransform();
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

	// 记录是哪个读档点存的档：复活时按名字找回它，读复活锚点的实时位置。
	// 这样策划在编辑器里挪了锚点立即生效，不用让玩家重新踩一次触发盒。
	Data.CheckpointActorName = GetFName();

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

	// 记录要复活的敌人：魂类做法是"存档点范围内/整张图的小怪全刷回来"，
	// 所以这里自动收集场景里所有 ACS_EnemyCharacter，不需要手动一个个拖。
	// EnemiesToReset 列表则作为额外补充（例如动态生成、不在关卡里的敌人）。
	{
		TArray<AActor*> FoundEnemies;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_EnemyCharacter::StaticClass(), FoundEnemies);

		for (AActor* Actor : FoundEnemies)
		{
			ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Actor);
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

			EnemiesToReset.AddUnique(Enemy);
		}

		UE_LOG(LogTemp, Log, TEXT("[读档点] 自动收集到 %d 个敌人（已排除刷怪盒临时怪）"), EnemiesToReset.Num());
	}

	for (const TObjectPtr<ACS_EnemyCharacter>& Enemy : EnemiesToReset)
	{
		if (!IsValid(Enemy))
		{
			continue;
		}

		FCSCheckpointEnemySnapshot Snapshot;
		Snapshot.EnemyPath = FSoftObjectPath(Enemy.Get());
		Snapshot.EnemyClass = Enemy->GetClass();

		// 出生点优先取敌人第一次生成时的位置；没有记录过就用当前位置
		// （敌人被打飞后当前位置会偏移，所以出生点应该在生成时记录）
		Snapshot.SpawnLocation = Enemy->GetSpawnLocationCached();
		Snapshot.SpawnRotation = Enemy->GetSpawnRotationCached();

		// 记录存档瞬间是否还活着：已经打死的敌人不该在下次死亡时刷回来。
		// 默认按"活着"处理——只有明确拿到血量组件且确认死亡时才算已死，
		// 避免血量组件尚未初始化就把敌人误判成尸体、导致复活时被跳过。
		Snapshot.bWasAlive = true;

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
