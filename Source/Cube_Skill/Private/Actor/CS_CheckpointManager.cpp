// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_CheckpointManager.h"

#include "AIController.h"
#include "Actor/CS_ArenaBarrier.h"
#include "Actor/CS_EnemyTriggerBox.h"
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
		CaptureLevelEnemyStates();
		BindEnemyDeathEvents();
		RestorePlayerIfRespawning();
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


void ACS_CheckpointManager::CaptureLevelEnemyStates()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// 已经有记录了就不覆盖：这份数据代表"刚进关卡"的状态，
	// 只有在换关卡时才会被清空重采。
	if (GI->HasLevelEnemyInitStates())
	{
		UE_LOG(LogTemp, Log, TEXT("[复活管理] 已有 %d 个敌人的初始状态，沿用"),
			GI->GetLevelEnemyInitStates().Num());
		return;
	}

	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_EnemyCharacter::StaticClass(), FoundEnemies);

	TArray<FCSLevelEnemyInitState> States;
	States.Reserve(FoundEnemies.Num());

	for (AActor* Actor : FoundEnemies)
	{
		ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Actor);
		if (!IsValid(Enemy))
		{
			continue;
		}

		FCSLevelEnemyInitState State;
		State.EnemyClass = Enemy->GetClass();
		State.Location = Enemy->GetActorLocation();
		State.Rotation = Enemy->GetActorRotation();
		State.EnemyPath = FSoftObjectPath(Enemy);
		States.Add(State);
	}

	GI->CaptureLevelEnemyInitStates(States);
}


void ACS_CheckpointManager::BindEnemyDeathEvents()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);

	// OnDeath 是动态委托，不支持带上下文的 lambda。
	// 这里的做法：把"当前需要记录击杀"的敌人列表存起来，
	// 由一个不带上下文的回调根据"谁的血量归零"来判定——
	// 具体见 ResetEnemies 里"扫描整个场景"的实现。
	//
	// 因此不需要逐个绑定，死亡状态直接查血量为 0 即可。
	UE_LOG(LogTemp, Log, TEXT("[复活管理] 场景内 %d 个敌人将参与复活重建"), FoundEnemies.Num());
}


void ACS_CheckpointManager::RestorePlayerIfRespawning()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// 只有"因死亡而重载"的情况才需要搬玩家
	if (!GI->ConsumePendingRespawn())
	{
		return;
	}

	if (!GI->HasCheckpoint())
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 重载后没有读档点数据，玩家留在出生点"));
		return;
	}

	APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}

	const FCSCheckpointData& Data = GI->GetCheckpoint();

	Pawn->SetActorLocationAndRotation(Data.PlayerLocation, Data.PlayerRotation,
		/*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);

	// 清掉出生时带的速度
	if (ACharacter* Char = Cast<ACharacter>(Pawn))
	{
		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}
	}

	// 血量按读档点恢复（重载后是满血，这里再做一次保证一致）
	if (UCS_HealthComponent* Health = Pawn->FindComponentByClass<UCS_HealthComponent>())
	{
		Health->ResetHealth();
		if (Data.PlayerHealth > 0.f && Data.PlayerHealth < Health->GetMaxHealth())
		{
			Health->SetHealth(Data.PlayerHealth);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 重载完成，玩家已放回读档点 %s"),
		*Data.PlayerLocation.ToCompactString());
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

			// 兜底也要复位敌人：魂类规则是死亡后所有小怪都刷回来，
			// 跟玩家是否摸过存档点无关。
			// 不收集的话这里敌人列表为空，复活后地图上会一片死寂。
			{
				TArray<AActor*> FoundEnemies;
				UGameplayStatics::GetAllActorsOfClass(
					GetWorld(), ACS_EnemyCharacter::StaticClass(), FoundEnemies);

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

					// 兜底场景下不区分敌人生死，一律按"要复活"处理：
					// 玩家没存档就死了，本来也没有可信的击杀记录。
					Snapshot.bWasAlive = true;

					Fallback.EnemiesToReset.Add(Snapshot);
				}

				UE_LOG(LogTemp, Log, TEXT("[复活管理] 兜底复活，收集到 %d 个敌人"), FoundEnemies.Num());
			}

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

	// 不重载世界：只把敌人整体重建（见 ResetEnemies），
	// 地形、机关、空气墙都保持原样，没有加载黑屏。
	bRespawning = true;
	Phase = ERespawnPhase::FadeOut;
	RespawnTimer = FMath::Max(FadeOutDuration, 0.1f);

	// 黑屏
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->ClientSetCameraFade(true, FColor::Black,
			FVector2D(0.f, FadeOutDuration), false, /*bHoldWhenFinished=*/true);
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 开始复活流程（黑屏 %.2fs）"), FadeOutDuration);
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

	// 3.5 复位刷怪盒：已击败的永久失效，没击败的重新武装
	//    必须排在 ResetEnemies 之后 —— 那些敌人已经被上面销毁，
	//    盒子会发现自己的引用失效，从而只做状态复位，不会二次销毁。
	ResetTriggerBoxes();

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
	if (!GI)
	{
		return;
	}

	// ---------- 1. 先记下场景里现有的所有敌人 ----------
	TArray<AActor*> ExistingEnemies;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_EnemyCharacter::StaticClass(), ExistingEnemies);

	// 判断某个类是不是 BOSS：初始快照里只出现一次的就是。
	// 魂类规则——BOSS 死了不再回来，小怪才会随玩家死亡重刷。
	// 用出现次数判断而不是手动给 BOSS 打标签，不同关卡不用额外配置。
	auto IsBOSSClass = [&GI](UClass* InClass) -> bool
	{
		if (!GI->HasLevelEnemyInitStates() || !InClass)
		{
			return false;
		}

		int32 Count = 0;
		for (const FCSLevelEnemyInitState& Init : GI->GetLevelEnemyInitStates())
		{
			if (Init.EnemyClass && Init.EnemyClass.Get() == InClass)
			{
				Count++;
			}
		}
		return Count == 1;
	};

	// ---------- 2. 先记录"哪些 BOSS 已经死了" ----------
	// 必须在建立重建清单之前做：这份记录决定后面要不要重建该 BOSS。
	// 顺序搞反的话，Plans 里会包含已死的 BOSS，重建时又把它刷回来。
	for (AActor* EnemyActor : ExistingEnemies)
	{
		ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(EnemyActor);
		if (!IsValid(Enemy))
		{
			continue;
		}

		UClass* EnemyClass = Enemy->GetClass();
		if (!IsBOSSClass(EnemyClass))
		{
			continue;   // 小怪死了照常重刷
		}

		if (UCS_HealthComponent* Health = Enemy->FindComponentByClass<UCS_HealthComponent>())
		{
			if (Health->IsDead())
			{
				GI->MarkEnemyKilled(EnemyClass);
				UE_LOG(LogTemp, Log, TEXT("[复活管理] BOSS %s 已死亡，标记为不复活"), *Enemy->GetName());
			}
		}
	}

	// ---------- 3. 建立重建清单 ----------
	// 优先用【关卡刚加载时】记录的初始快照，它才代表"真正刚进关卡"的状态。
	// 没有快照时退回存档点采集的名单。
	struct FSpawnPlan
	{
		UClass* Class = nullptr;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
	};

	TArray<FSpawnPlan> Plans;

	if (GI->HasLevelEnemyInitStates())
	{
		// 存档点里记录的"当时是否存活"是判断 BOSS 要不要复活的依据：
		// 玩家在存档点存档时 BOSS 还活着 -> 死亡复活时 BOSS 也要满血回来；
		// 存档时 BOSS 已经被打死 -> 不再复活。
		const FCSCheckpointData& CheckpointData = GI->GetCheckpoint();

		for (const FCSLevelEnemyInitState& Init : GI->GetLevelEnemyInitStates())
		{
			UClass* InitClass = Init.EnemyClass ? Init.EnemyClass.Get() : nullptr;
			if (!InitClass)
			{
				continue;
			}

			// 已被击杀过的 BOSS 不再重建
			if (GI->IsEnemyKilled(InitClass))
			{
				UE_LOG(LogTemp, Log, TEXT("[复活管理] 跳过已击杀的 BOSS: %s"), *InitClass->GetName());
				continue;
			}

			// 存档点明确记录了"该 BOSS 已死" -> 跳过。
			// 注意只对 BOSS（独一份的类）生效：
			// 小怪是多个同类，只要其中一只死了就会让整个类被误判成"已死亡"，
			// 结果是玩家复活后整片小怪都不见了。
			if (IsBOSSClass(InitClass))
			{
				bool bBossDeadInCheckpoint = false;
				for (const FCSCheckpointEnemySnapshot& Snapshot : CheckpointData.EnemiesToReset)
				{
					if (Snapshot.EnemyClass &&
						Snapshot.EnemyClass.Get() == InitClass &&
						!Snapshot.bWasAlive)
					{
						bBossDeadInCheckpoint = true;
						break;
					}
				}

				if (bBossDeadInCheckpoint)
				{
					UE_LOG(LogTemp, Log, TEXT("[复活管理] 存档时 BOSS 已死亡，不重建: %s"), *InitClass->GetName());
					continue;
				}
			}

			FSpawnPlan Plan;
			Plan.Class = InitClass;
			Plan.Location = Init.Location;
			Plan.Rotation = Init.Rotation;
			Plans.Add(Plan);
		}
	}

	if (Plans.Num() == 0 && GI->HasCheckpoint())
	{
		// 没有关卡快照时用存档点名单兜底
		const FCSCheckpointData& Data = GI->GetCheckpoint();
		for (const FCSCheckpointEnemySnapshot& Snapshot : Data.EnemiesToReset)
		{
			if (!Snapshot.bWasAlive)
			{
				continue;   // 存档时已击杀的（Boss）不复活
			}

			FSpawnPlan Plan;
			Plan.Class = Snapshot.EnemyClass ? Snapshot.EnemyClass.Get() : nullptr;
			Plan.Location = Snapshot.SpawnLocation;
			Plan.Rotation = Snapshot.SpawnRotation;
			if (Plan.Class)
			{
				Plans.Add(Plan);
			}
		}
	}

	if (Plans.Num() == 0)
	{
		// 完全没有名单：只把现有的复位到出生点，不做重建
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 没有可用的敌人名单，跳过敌人重载"));
		return;
	}

	// ---------- 3.5 销毁现有全部敌人 ----------
	// 旧对象连同一切残留状态一起消失，
	// 后面生成出来的就是干净的，不需要再逐项清理击退/GAS/碰撞。
	for (AActor* EnemyActor : ExistingEnemies)
	{
		if (IsValid(EnemyActor))
		{
			EnemyActor->Destroy();
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已销毁 %d 个旧敌人，按初始快照重建 %d 个"),
		ExistingEnemies.Num(), Plans.Num());

	// ---------- 4. 按初始快照重建 ----------
	int32 SpawnedCount = 0;
	for (const FSpawnPlan& Plan : Plans)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		ACS_EnemyCharacter* NewEnemy = GetWorld()->SpawnActor<ACS_EnemyCharacter>(
			Plan.Class, Plan.Location, Plan.Rotation, SpawnParams);

		if (IsValid(NewEnemy))
		{
			SpawnedCount++;
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[复活管理] 重建敌人失败: %s"), *Plan.Class->GetName());
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已重建敌人 %d / %d 个"), SpawnedCount, Plans.Num());
}


void ACS_CheckpointManager::ResetTriggerBoxes()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	/*
	 * 用 GetAllActorsOfClass 而不是自己维护一张表：
	 * 盒子是关卡里摆好的，数量少，而且关卡流式加载/切换后列表会自动是对的。
	 * 反过来把盒子指针存进 GameInstance 反而会在换关卡后留下野指针。
	 */
	TArray<AActor*> FoundBoxes;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyTriggerBox::StaticClass(), FoundBoxes);

	int32 ReArmedCount = 0;
	for (AActor* Actor : FoundBoxes)
	{
		if (ACS_EnemyTriggerBox* TriggerBox = Cast<ACS_EnemyTriggerBox>(Actor))
		{
			if (!TriggerBox->IsEnemyDefeated() && TriggerBox->HasTriggered())
			{
				ReArmedCount++;
			}

			// 具体规则在盒子内部：已击败就什么都不做，没击败就清场并重新武装
			TriggerBox->ResetForRespawn();
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已处理 %d 个刷怪盒，其中 %d 个重新武装"),
		FoundBoxes.Num(), ReArmedCount);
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
