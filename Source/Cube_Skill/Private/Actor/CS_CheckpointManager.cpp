// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_CheckpointManager.h"

#include "AIController.h"
#include "Actor/CS_ArenaBarrier.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Player/CS_GameInstance.h"
#include "TimerManager.h"

ACS_CheckpointManager::ACS_CheckpointManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}


void ACS_CheckpointManager::BeginPlay()
{
	Super::BeginPlay();

	// 延迟一帧再绑定：玩家/敌人通常在 BeginPlay 之后才完全就绪
	GetWorldTimerManager().SetTimerForNextTick([this]()
	{
		BindPlayer();
	});

	UE_LOG(LogTemp, Log, TEXT("[复活管理] %s 就绪（敌人名单由各读档点各自配置）"), *GetName());
}


void ACS_CheckpointManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PlayerHealthComp.IsValid())
	{
		PlayerHealthComp->OnDeath.RemoveDynamic(this, &ACS_CheckpointManager::HandlePlayerDeath);
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_CheckpointManager::BindPlayer()
{
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}

	PlayerPawn = Pawn;

	UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>();
	if (!Health)
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 玩家身上没有 HealthComponent，无法监听死亡"));
		return;
	}

	PlayerHealthComp = Health;
	Health->OnDeath.AddDynamic(this, &ACS_CheckpointManager::HandlePlayerDeath);

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已绑定玩家 %s"), *Pawn->GetName());
}


void ACS_CheckpointManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bRespawning)
	{
		RespawnTimer -= DeltaSeconds;

		if (Phase == ERespawnPhase::FadeOut)
		{
			if (RespawnTimer <= 0.f)
			{
				// 屏幕已经全黑，这时候搬家玩家不会被看到
				ExecuteRespawn();

				Phase = ERespawnPhase::Hold;
				RespawnTimer = FMath::Max(BlackScreenHold, 0.f);

				// 全黑期间直接进入淡入阶段（如果 Hold 为 0）
				if (RespawnTimer <= 0.f)
				{
					Phase = ERespawnPhase::FadeIn;
					RespawnTimer = FadeInDuration;

					if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
					{
						PC->ClientSetCameraFade(false, FColor::Black,
							FVector2D(0.f, FadeInDuration), false, false);
					}
				}
			}
		}
		else if (Phase == ERespawnPhase::Hold)
		{
			if (RespawnTimer <= 0.f)
			{
				Phase = ERespawnPhase::FadeIn;
				RespawnTimer = FadeInDuration;

				// 淡入：从全黑回到正常视野
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
				{
					PC->ClientSetCameraFade(false, FColor::Black,
						FVector2D(0.f, FadeInDuration), false, false);
				}
			}
		}
		else if (Phase == ERespawnPhase::FadeIn)
		{
			if (RespawnTimer <= 0.f)
			{
				bRespawning = false;
				UE_LOG(LogTemp, Log, TEXT("[复活管理] 复活流程结束"));
			}
		}
	}
	else if (bEnableVoidCheck)
	{
		CheckVoidFall();
	}

	// 兜底：玩家血量已经归零但没进复活流程（例如第一次死亡时
	// HealthComponent 未绑定成功、或 OnDeath 被别处消耗），
	// 这里主动补一次，避免玩家"死着但没反应"。
	if (!bRespawning)
	{
		if (UCS_HealthComponent* Health = PlayerHealthComp.Get())
		{
			if (Health->IsDead())
			{
				UE_LOG(LogTemp, Warning, TEXT("[复活管理] 检测到玩家已死亡但未触发复活，补触发"));
				StartRespawnSequence();
			}
		}
	}
}


void ACS_CheckpointManager::HandlePlayerDeath(AActor* DamageCauser)
{
	// 已经在复活流程里就忽略：玩家血量归零后，
	// HealthComponent 可能因为后续伤害再次广播 OnDeath，
	// 若此时再走一遍流程会打断已经开始的复活。
	if (bRespawning)
	{
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家死亡（来源: %s），开始复活流程"),
		DamageCauser ? *DamageCauser->GetName() : TEXT("未知"));

	StartRespawnSequence();
}


void ACS_CheckpointManager::CheckVoidFall()
{
	if (bRespawning)
	{
		return;
	}

	APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}

	if (Pawn->GetActorLocation().Z < VoidKillHeight)
	{
		UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家掉出地图（Z=%.0f），开始复活流程"),
			Pawn->GetActorLocation().Z);

		StartRespawnSequence();
	}
}


void ACS_CheckpointManager::StartRespawnSequence()
{
	if (bRespawning)
	{
		return;
	}

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// 没有读档点时退回到玩家出生点：保证即使没走到读档点，
	// 死亡后也能回到关卡起点，而不是卡在死亡状态没法继续玩。
	if (!GI->HasCheckpoint())
	{
		APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
		if (Pawn)
		{
			FCSCheckpointData Fallback;

			// 兜底复活点必须是一个"能站住的地方"。
			// 用玩家当前的死亡位置是不可靠的——他可能正在往下掉，
			// 复活到这里会立刻再掉一次，形成"复活->掉落->复活"的死循环。
			// 所以优先用关卡里 PlayerStart 的位置。
			bool bUsedPlayerStart = false;

			if (AActor* PlayerStart = UGameplayStatics::GetActorOfClass(
				GetWorld(), APlayerStart::StaticClass()))
			{
				Fallback.PlayerLocation = PlayerStart->GetActorLocation();
				Fallback.PlayerRotation = PlayerStart->GetActorRotation();
				bUsedPlayerStart = true;
			}
			else
			{
				// 关卡里没有 PlayerStart 时才退回当前位置
				Fallback.PlayerLocation = Pawn->GetActorLocation();
				Fallback.PlayerRotation = Pawn->GetActorRotation();
			}

			Fallback.PlayerHealth = 1.f;
			GI->SaveCheckpoint(Fallback);

			UE_LOG(LogTemp, Warning,
				TEXT("[复活管理] 玩家从未进过读档点，改用%s %s 作为复活点"),
				bUsedPlayerStart ? TEXT("PlayerStart") : TEXT("当前死亡位置"),
				*Fallback.PlayerLocation.ToCompactString());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[复活管理] 没有玩家也没有读档点，无法复活"));
			return;
		}
	}

	bRespawning = true;
	Phase = ERespawnPhase::FadeOut;
	RespawnTimer = FMath::Max(FadeOutDuration, 0.1f);

	// 黑屏
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->ClientSetCameraFade(true, FColor::Black,
			FVector2D(0.f, FadeOutDuration), false, /*bHoldWhenFinished=*/true);
	}
}


void ACS_CheckpointManager::ExecuteRespawn()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI || !GI->HasCheckpoint())
	{
		return;
	}

	const FCSCheckpointData& Data = GI->GetCheckpoint();

	APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		// 玩家已经不在场上了（例如黑屏期间继续掉落被引擎清掉）。
		// 直接复活失败会卡在"全黑 + 不能动"的状态，所以要重建角色。
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 找不到玩家，尝试重新生成角色"));

		if (AController* PC = UGameplayStatics::GetPlayerController(this, 0))
		{
			if (APlayerController* PlayerController = Cast<APlayerController>(PC))
			{
				PlayerController->UnPossess();

				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride =
					ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

				// 用 GameMode 的默认 Pawn 类重新生成
				APawn* NewPawn = nullptr;
				if (AGameModeBase* GameMode = GetWorld()->GetAuthGameMode())
				{
					if (GameMode->DefaultPawnClass)
					{
						NewPawn = GetWorld()->SpawnActor<APawn>(
							GameMode->DefaultPawnClass,
							Data.PlayerLocation, Data.PlayerRotation,
							SpawnParams);
					}
				}

				if (NewPawn)
				{
					PlayerController->Possess(NewPawn);
					PlayerPawn = NewPawn;
					Pawn = NewPawn;

					// 重新绑定血量（新角色是新的组件）
					if (UCS_HealthComponent* NewHealth =
						NewPawn->FindComponentByClass<UCS_HealthComponent>())
					{
						PlayerHealthComp = NewHealth;
						NewHealth->OnDeath.AddDynamic(
							this, &ACS_CheckpointManager::HandlePlayerDeath);
					}

					UE_LOG(LogTemp, Log, TEXT("[复活管理] 已重新生成角色 %s"), *NewPawn->GetName());
				}
			}
		}

		if (!Pawn)
		{
			UE_LOG(LogTemp, Error, TEXT("[复活管理] 重新生成角色失败，无法复活"));
			return;
		}
	}

	// 1. 先回血（此时是死亡状态，ResetHealth 会清掉死亡标记）
	if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
	{
		Health->ResetHealth();
		UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家血量已重置"));
	}

	// 2. 瞬移到读档点
	const FVector TargetLoc = Data.PlayerLocation;
	const FRotator TargetRot = Data.PlayerRotation;

	Pawn->SetActorLocationAndRotation(TargetLoc, TargetRot, /*bSweep=*/false, nullptr,
		ETeleportType::TeleportPhysics);

	// 清掉残留速度，否则复活瞬间会带着死亡时的冲量飞出去
	if (ACharacter* Char = Cast<ACharacter>(Pawn))
	{
		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家已移动到 %s"), *TargetLoc.ToCompactString());

	// 3. 复位敌人
	ResetEnemies();

	// 4. 通知场景里的空气墙落下：玩家回到门外后要重新走进来才会再次升起
	{
		TArray<AActor*> Barriers;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_ArenaBarrier::StaticClass(), Barriers);
		for (AActor* Barrier : Barriers)
		{
			if (ACS_ArenaBarrier* ArenaBarrier = Cast<ACS_ArenaBarrier>(Barrier))
			{
				ArenaBarrier->LowerBarrier();
			}
		}
	}

	// 4. 恢复方块（如果玩家控制器支持）
	if (bRestoreCubes && Data.UnlockedCubeClasses.Num() > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[复活管理] 读档点记录方块 %d 个（具体恢复由玩家控制器决定）"),
			Data.UnlockedCubeClasses.Num());
	}
}


void ACS_CheckpointManager::ResetEnemies()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI || !GI->HasCheckpoint())
	{
		return;
	}

	const FCSCheckpointData& Data = GI->GetCheckpoint();

	int32 ResetCount = 0;

	for (const FCSCheckpointEnemySnapshot& Snapshot : Data.EnemiesToReset)
	{
		if (Snapshot.EnemyPath.IsNull())
		{
			continue;
		}

		// 存档时已经死掉的敌人不再复活。
		// 否则会出现"打完 Boss 跑去别处送死，回来 Boss 又刷回来了"。
		if (!Snapshot.bWasAlive)
		{
			UE_LOG(LogTemp, Log, TEXT("[复活管理] 跳过已击杀的敌人: %s"),
				*Snapshot.EnemyPath.GetAssetName());
			continue;
		}

		// 软引用定位敌人：关卡里的 Actor 路径稳定，不依赖指针
		UObject* Resolved = Snapshot.EnemyPath.ResolveObject();
		ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Resolved);
		if (!IsValid(Enemy))
		{
			continue;
		}

		// 交付给敌人自己处理：复位位置 + 回血 + 恢复 AI
		// 只在这里 SetActorLocation + ResetHealth 是不够的，
		// 击退时停掉的行为树不会自己恢复，敌人会站着不动。
		Enemy->ReviveEnemy(Snapshot.SpawnLocation, Snapshot.SpawnRotation);

		ResetCount++;
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已复位敌人 %d / %d 个"),
		ResetCount, Data.EnemiesToReset.Num());
}


void ACS_CheckpointManager::RespawnPlayerNow()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI || !GI->HasCheckpoint())
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 还没有读档点"));
		return;
	}

	StartRespawnSequence();
}
