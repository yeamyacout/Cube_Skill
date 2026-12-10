// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_CheckpointManager.h"

#include "AIController.h"
#include "Actor/CS_ArenaBarrier.h"
#include "Actor/CS_BossCheckpoint.h"
#include "Actor/CS_Checkpoint.h"
#include "Actor/CS_EnemyTriggerBox.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_HealthComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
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

		// 刷怪盒运行时生成的敌人不进关卡快照，否则复活时会凭空刷回一只。
		if (Enemy->IsSpawnedByTriggerBox())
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

	// 落点优先用读档点上策划摆的复活锚点（脚底），
	// 找不到锚点才退回存档时记录的坐标——见 ResolveRespawnTransform。
	const FTransform RespawnTM = ResolveRespawnTransform(Data);

	Pawn->SetActorLocationAndRotation(RespawnTM.GetLocation(), RespawnTM.GetRotation().Rotator(),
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
		*RespawnTM.GetLocation().ToCompactString());
}


void ACS_CheckpointManager::DestroyEnemiesSelectedByTriggerBoxes()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// ---------- 1. 收集所有刷怪盒配置的敌人类 ----------
	TArray<AActor*> FoundBoxes;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyTriggerBox::StaticClass(), FoundBoxes);

	TArray<ACS_EnemyTriggerBox*> Boxes;
	TSet<UClass*> BoxClasses;
	for (AActor* Actor : FoundBoxes)
	{
		ACS_EnemyTriggerBox* Box = Cast<ACS_EnemyTriggerBox>(Actor);
		if (!IsValid(Box))
		{
			continue;
		}

		if (UClass* BoxClass = Box->GetEnemyClass())
		{
			BoxClasses.Add(BoxClass);
			Boxes.Add(Box);
		}
	}

	if (BoxClasses.Num() == 0)
	{
		// 关卡里没有刷怪盒（或都没配敌人）：没什么可清，直接走原来的复活流程
		return;
	}

	// ---------- 2. 按类销毁场景里的敌人 ----------
	// 用"类相等"而不是 IsA：盒子里选的是哪个类，就只清哪个类，
	// 不会误伤它的子类（比如某个精英怪恰好继承了这个 BOSS 类）。
	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);

	int32 DestroyedCount = 0;
	for (AActor* Actor : FoundEnemies)
	{
		ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Actor);
		if (!IsValid(Enemy))
		{
			continue;
		}

		if (!BoxClasses.Contains(Enemy->GetClass()))
		{
			continue;
		}

		// 先让对应的盒子忘掉它，避免盒子里留下已销毁的引用和失效的死亡委托
		for (ACS_EnemyTriggerBox* Box : Boxes)
		{
			if (Box->GetSpawnedEnemy() == Enemy)
			{
				Box->ForgetSpawnedEnemy();
			}
		}

		UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家死亡，销毁刷怪盒敌人 %s（类 %s）"),
			*Enemy->GetName(), *Enemy->GetClass()->GetName());

		Enemy->Destroy();
		DestroyedCount++;
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 刷怪盒类清场完成：配置 %d 个类，销毁 %d 个敌人"),
		BoxClasses.Num(), DestroyedCount);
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

	// 诊断：进关卡时玩家站在哪、脚下有没有地面。
	// "从上一关切进来会掉出地图、直接开始这一关却正常"这种差异，
	// 光看死亡日志判断不了，必须知道进关那一刻的位置。
	{
		const FVector SpawnLoc = Pawn->GetActorLocation();
		FHitResult GroundHit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_RespawnSpawnCheck), false, Pawn);
		const bool bHasGround = GetWorld() && GetWorld()->LineTraceSingleByChannel(
			GroundHit, SpawnLoc, SpawnLoc - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, Params);

		UE_LOG(LogTemp, Warning,
			TEXT("[复活管理] 进关位置诊断：位置=%s | 脚下 %.0f 内有地面=%d（%s）| 虚空阈值=%.0f"),
			*SpawnLoc.ToCompactString(), 5000.f, bHasGround ? 1 : 0,
			bHasGround ? *GetNameSafe(GroundHit.GetActor()) : TEXT("无"),
			VoidKillHeight);
	}
}


void ACS_CheckpointManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 布娃娃期间完全不碰黑屏状态机。
	// bRespawning 在这段时间也是 true（用来挡住重复死亡），
	// 如果让下面的状态机跑起来，它会读上次残留的 Phase/RespawnTimer，
	// 立刻判定"淡入结束"把 bRespawning 清成 false，
	// 于是坠落检测又触发一次布娃娃 → 死循环刷屏。
	if (bInDeathRagdoll)
	{
		return;
	}

	if (bRespawning)
	{
		RespawnTimer -= DeltaSeconds;

		if (Phase == ERespawnPhase::FadeOut)
		{
			if (RespawnTimer <= 0.f)
			{
				// 屏幕已经全黑，这时候搬家玩家不会被看到
				ExecuteRespawn();

				// 不做黑屏/淡入过渡：传送完直接结束流程。
				// 玩家的死亡演出已经在布娃娃阶段完成了。
				bRespawning = false;
				UE_LOG(LogTemp, Log, TEXT("[复活管理] 复活完成"));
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
	//
	// 布娃娃期间必须排除：那段时间玩家血量确实是 0，
	// 不排除的话布娃娃刚倒下就立刻被传走，看不到倒地效果。
	if (!bRespawning && !bInDeathRagdoll)
	{
		if (UCS_HealthComponent* Health = PlayerHealthComp.Get())
		{
			if (Health->IsDead())
			{
				UE_LOG(LogTemp, Warning, TEXT("[复活管理] 检测到玩家已死亡但未触发复活，补触发"));
				DestroyEnemiesSelectedByTriggerBoxes();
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

	// 死亡音效：放在布娃娃之前，玩家立刻听到反馈。
	// 这里已经过了 bRespawning 守卫，不会因为重复广播而连响。
	PlayDeathSound();

	// 死亡瞬间先按刷怪盒配置的类清场。
	// 必须放在复活流程（含兜底名单采集）之前：
	// 采集名单时这些怪已经不在场上，就不会被原样重建，
	// 也不会出现"复活后刷怪盒的 BOSS 还站在原位"的情况。
	DestroyEnemiesSelectedByTriggerBoxes();

	// 先倒 2 秒布娃娃再复活。
	// bRespawning 在这里就置位，挡住后续重复的 OnDeath 广播。
	if (bEnableDeathRagdoll)
	{
		APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0);
		if (Pawn)
		{
			bRespawning = true;
			bInDeathRagdoll = true;
			EnterRagdoll(Pawn);

			if (UWorld* World = GetWorld())
			{
				FTimerHandle RagdollTimer;
				World->GetTimerManager().SetTimer(RagdollTimer, this,
					&ACS_CheckpointManager::FinishRagdollAndRespawn, RagdollDuration, false);
			}

			UE_LOG(LogTemp, Log, TEXT("[复活管理] 进入布娃娃状态，%.1fs 后复活"), RagdollDuration);
			return;
		}
	}

	StartRespawnSequence();
}


void ACS_CheckpointManager::EnterRagdoll(APawn* Pawn)
{
	if (!Pawn)
	{
		return;
	}

	// 相机：用独立的死亡相机，不碰玩家自己的 SpringArm。
	// 之前直接改 TargetArmLength 的做法会让玩家视角永久跑偏，
	// 而且相机臂每帧被角色逻辑覆写，改了也保不住。
	if (bSwitchToThirdPersonOnDeath)
	{
		SpawnDeathCamera(Pawn);
	}

	if (ACharacter* Char = Cast<ACharacter>(Pawn))
	{
		// 停掉移动输入，不然布娃娃期间还在尝试走路
		if (AController* Ctrl = Char->GetController())
		{
			Ctrl->SetIgnoreMoveInput(true);
			if (ACS_PlayerController* PlayerController = Cast<ACS_PlayerController>(Ctrl))
			{
				PlayerController->SuppressLookForDeath();
			}
		}

		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
			Move->DisableMovement();
		}

		if (USkeletalMeshComponent* Mesh = Char->GetMesh())
		{
			// 先记下网格相对胶囊的原始变换，布娃娃结束后要还原成这个值。
			// 不能写死成 ZeroVector：网格通常挂在 Z=-88 左右让脚踩在胶囊底部，
			// 归零会让身体穿到胶囊中心，看起来就是"人矮了一截/视角错位"。
			if (!bMeshTransformSaved)
			{
				SavedMeshRelativeTransform = Mesh->GetRelativeTransform();
				bMeshTransformSaved = true;

				UE_LOG(LogTemp, Log, TEXT("[复活管理] 记录骨骼网格原始相对变换: 位置=%s"),
					*SavedMeshRelativeTransform.GetLocation().ToCompactString());
			}

			// 顺序非常关键：
			//   先确保碰撞是 PhysicsOnly（只做物理，不参与查询）
			//   再开模拟，否则引擎会报
			//   "Body is set to simulate physics but Collision Enabled is incompatible"
			//   并且物理完全不生效。
			Mesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
			Mesh->SetCollisionResponseToAllChannels(ECR_Block);
			Mesh->SetAllBodiesSimulatePhysics(true);
			Mesh->SetSimulatePhysics(true);
			Mesh->WakeAllRigidBodies();

			// 诊断：布娃娃不生效最常见的原因是骨骼网格没配物理资产，
			// 这时 SetSimulatePhysics 会静默失败（返回 true 但没有任何刚体）。
			UPhysicsAsset* PhysAsset = Mesh->GetPhysicsAsset();
			const int32 BodyCount = PhysAsset ? PhysAsset->SkeletalBodySetups.Num() : 0;
			UE_LOG(LogTemp, Log,
				TEXT("[布娃娃诊断] 物理资产=%s（刚体数=%d），模拟中=%s，可见=%s，碰撞=%d"),
				PhysAsset ? *PhysAsset->GetName() : TEXT("<空>"),
				BodyCount,
				Mesh->IsSimulatingPhysics() ? TEXT("是") : TEXT("否"),
				Mesh->IsVisible() ? TEXT("是") : TEXT("否"),
				static_cast<int32>(Mesh->GetCollisionEnabled()));

			if (BodyCount == 0)
			{
				UE_LOG(LogTemp, Error,
					TEXT("[布娃娃诊断] 骨骼网格 %s 没有物理资产，布娃娃不可能生效。"
						 "请在骨骼网格资源里创建 Physics Asset 并 Assign。"),
					*Mesh->GetName());
			}
		}

		// 胶囊最后关：先关的话骨骼网格失去父级碰撞体，
		// 有时会直接被物理系统判成"无效设置"。
		if (UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
		{
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}


void ACS_CheckpointManager::FinishRagdollAndRespawn()
{
	// 防止重复触发：计时器和其它路径都可能调到这里，
	// 重复执行会把复活流程打断成死循环。
	if (!bInDeathRagdoll)
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] FinishRagdollAndRespawn 重复调用，已忽略"));
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 布娃娃结束，开始复活"));

	// 退出布娃娃：把物理和碰撞还原，否则复活后的角色还是软趴趴的
	if (APawn* Pawn = PlayerPawn.IsValid() ? PlayerPawn.Get() : UGameplayStatics::GetPlayerPawn(this, 0))
	{
		if (ACharacter* Char = Cast<ACharacter>(Pawn))
		{
			if (USkeletalMeshComponent* Mesh = Char->GetMesh())
			{
				// 顺序：先停模拟，再清相对变换，最后改碰撞。
				// 布娃娃跑到虚空里时，网格的相对位置可能被物理拉得很远，
				// 不重置的话复活后身体会离开胶囊几十米，看起来就是"人消失了"。
				Mesh->SetSimulatePhysics(false);
				Mesh->SetAllBodiesSimulatePhysics(false);

				// 还原成布娃娃之前的相对变换（通常是 Z=-88 之类），
				// 不能写死成 ZeroVector —— 那样身体会陷到胶囊中心，视角立刻错位。
				if (bMeshTransformSaved)
				{
					Mesh->SetRelativeTransform(SavedMeshRelativeTransform);
				}
				else
				{
					Mesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
				}

				Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
				Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);

				// 布娃娃期间动画被物理顶掉了，重新开一次让动画驱动复位
				Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			}

			if (UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
			{
				Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			}

			if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
			{
				Move->SetMovementMode(MOVE_Walking);
				// 布娃娃时被物理带着跌落，速度里可能残留很大的负 Z，
				// 不清掉复活瞬间又会往下坠。
				Move->StopMovementImmediately();
			}

			if (AController* Ctrl = Char->GetController())
			{
				Ctrl->SetIgnoreMoveInput(false);
			}
		}

		// 相机：先切回玩家自己，再销毁死亡相机
		DestroyDeathCamera();
	}

	bInDeathRagdoll = false;
	bRespawning = false;
	StartRespawnSequence();
}
void ACS_CheckpointManager::SpawnDeathCamera(APawn* Pawn)
{
	if (!Pawn || !GetWorld())
	{
		return;
	}

	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC)
	{
		return;
	}

	// 相机放在角色斜上方的身后，朝下看着倒地的身体。
	// 这个相机完全独立于玩家角色，不受角色/控制器每帧覆写影响，
	// 复活时直接销毁即可，玩家原来的视角分毫不动。
	const FVector BaseLoc = Pawn->GetActorLocation();
	const FRotator LookRot(DeathCameraPitch, Pawn->GetActorRotation().Yaw, 0.f);
	const FVector Offset = LookRot.Vector() * -DeathCameraDistance;   // 沿视线反方向后退

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	DeathCamera = GetWorld()->SpawnActor<ACameraActor>(
		ACameraActor::StaticClass(),
		BaseLoc + Offset,
		LookRot,
		Params);

	if (!DeathCamera)
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活管理] 死亡相机生成失败"));
		return;
	}

	// 切视角。过渡时间让镜头平滑推过去，不要瞬间跳。
	PC->SetViewTargetWithBlend(DeathCamera, DeathCameraBlendTime, EViewTargetBlendFunction::VTBlend_EaseInOut, 2.f);

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已切到死亡相机（距离 %.0f，俯角 %.0f°）"),
		DeathCameraDistance, DeathCameraPitch);
}


void ACS_CheckpointManager::DestroyDeathCamera()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC)
	{
		if (DeathCamera)
		{
			DeathCamera->Destroy();
			DeathCamera = nullptr;
		}
		return;
	}

	// 切回玩家自己。
	//
	// 几个要点（都是踩过的坑）：
	//   1. 必须传 Pawn 本身而不是 Pawn 里的某个相机组件 ——
	//      SetViewTarget 传 Actor 时，PlayerCameraManager 会自动去它身上
	//      找 ViewTarget 的相机组件，传组件反而会破坏这套逻辑。
	//   2. BlendTime 必须为 0，否则复活瞬间还会有 0.5 秒的镜头漂移。
	//   3. 必须在 Destroy 死亡相机之前切，否则会短暂"没有 view target"，
	//      PlayerCameraManager 会自己造一个默认相机，那才是视角跑偏的根源。
	const bool bHasPawn = PC->GetPawn() != nullptr;
	if (bHasPawn)
	{
		PC->SetViewTargetWithBlend(PC->GetPawn(), 0.f, EViewTargetBlendFunction::VTBlend_Linear, 0.f,
			/*bLockOutgoing=*/false);

		// 关键：SetViewTargetWithBlend 会把相机的 bUsePawnControlRotation 重置成 false，
		// 表现为"复活后鼠标不能转视角 / 视角固定在某个奇怪角度"。
		// 这是社区已知行为（Epic 论坛多次提到），切回来必须手动恢复。
		if (UCameraComponent* Cam = PC->GetPawn()->FindComponentByClass<UCameraComponent>())
		{
			Cam->bUsePawnControlRotation = true;
			Cam->SetActive(true);
		}

		// 只留水平朝向。死亡时鼠标摆出来的俯仰和滚转不能带回来。
		const float Yaw = PC->GetPawn()->GetActorRotation().Yaw;
		if (ACS_PlayerController* PlayerController = Cast<ACS_PlayerController>(PC))
		{
			PlayerController->RestoreViewAfterRespawn(Yaw);
		}
		else
		{
			PC->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		}
	}

	if (DeathCamera)
	{
		DeathCamera->Destroy();
		DeathCamera = nullptr;
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 已销毁死亡相机，视角切回玩家"));

	// 诊断：打印复活后相机到底是什么状态，方便定位"视角跑偏"。
	if (APawn* Pawn = PC->GetPawn())
	{
		if (UCameraComponent* Cam = Pawn->FindComponentByClass<UCameraComponent>())
		{
			UE_LOG(LogTemp, Log,
				TEXT("[相机诊断] 相机=%s，世界位置=%s，激活中=%s，相对位置=%s，Pawn位置=%s"),
				*Cam->GetName(),
				*Cam->GetComponentLocation().ToCompactString(),
				Cam->IsActive() ? TEXT("是") : TEXT("否"),
				*Cam->GetRelativeLocation().ToCompactString(),
				*Pawn->GetActorLocation().ToCompactString());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[相机诊断] Pawn 上找不到任何 CameraComponent"));
		}

		if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			UE_LOG(LogTemp, Log, TEXT("[相机诊断] 当前 ViewTarget=%s"),
				CamMgr->GetViewTarget() ? *CamMgr->GetViewTarget()->GetName() : TEXT("None"));
		}
	}
}


void ACS_CheckpointManager::CheckVoidFall()
{
	// 布娃娃期间玩家还在往下掉，Z 依然是虚空值，
	// 不挡住的话会反复触发布娃娃。
	if (bRespawning || bInDeathRagdoll)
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

		// 坠落死亡也要有死亡音效：之前只有被打死才播，
		// 摔死时玩家听不到任何"我死了"的反馈。
		PlayDeathSound();

		// 坠落死亡同样是"玩家死亡"，刷怪盒的敌人一视同仁地清掉
		DestroyEnemiesSelectedByTriggerBoxes();

		// 坠落死亡也走布娃娃，和被打死保持一致的观感。
		// 注意：坠落到虚空时角色往往已经离地很远，
		// 布娃娃会在半空中翻滚，这是预期表现。
		if (bEnableDeathRagdoll)
		{
			bRespawning = true;
			bInDeathRagdoll = true;
			EnterRagdoll(Pawn);

			if (UWorld* World = GetWorld())
			{
				FTimerHandle RagdollTimer;
				World->GetTimerManager().SetTimer(RagdollTimer, this,
					&ACS_CheckpointManager::FinishRagdollAndRespawn, RagdollDuration, false);
			}

			UE_LOG(LogTemp, Log, TEXT("[复活管理] 坠落进入布娃娃状态，%.1fs 后复活"), RagdollDuration);
			return;
		}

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

					/*
					 * 刷怪盒生成的敌人不能进兜底名单。
					 *
					 * 兜底名单会在复活时被原样重建，于是"打死后敌人还在"；
					 * 而刷怪盒那边也已经复位、准备重新刷一只，
					 * 等于同一个位置会出现两只（重建的那只 + 重新触发刷出来的那只）。
					 * 这类敌人只要被销毁、由盒子重新生成就够了。
					 */
					if (Enemy->IsSpawnedByTriggerBox())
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

				UE_LOG(LogTemp, Log,
					TEXT("[复活管理] 兜底复活，场景内 %d 个敌人中收集到 %d 个（已排除刷怪盒临时怪）"),
					FoundEnemies.Num(), Fallback.EnemiesToReset.Num());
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
	//
	// 这里刻意不做黑屏过渡：
	// 玩家死亡时会先倒 2 秒布娃娃，那段时间的演出已经足够，
	// 再加 0.8 秒黑屏反而让人在"视线切回角色"后看到自己在虚空中
	// 继续下坠一小段才被传走，观感非常怪。
	// 直接把定时器压到 0，让 Tick 下一帧就执行传送。
	bRespawning = true;
	Phase = ERespawnPhase::FadeOut;
	RespawnTimer = 0.f;

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 开始复活流程（无黑屏，直接传送）"));
}


bool ACS_CheckpointManager::TryGetCheckpointAnchorTransform(FName CheckpointName, FTransform& OutAnchorTM) const
{
	// 旧存档没有这个字段，直接判失败走兜底
	if (CheckpointName.IsNone())
	{
		return false;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// 只按名字匹配：死亡重载关卡后指针会失效，名字不会。
	// 只在复活那一刻调用一次，不放进 Tick，遍历成本可以接受。
	//
	// 两类存档点没有共同基类（ACS_Checkpoint / ACS_BossCheckpoint），
	// 所以各遍历一次；先找普通读档点，找不到再找 Boss 存档点。
	for (TActorIterator<ACS_Checkpoint> It(World); It; ++It)
	{
		const ACS_Checkpoint* Checkpoint = *It;
		if (!IsValid(Checkpoint) || Checkpoint->GetFName() != CheckpointName)
		{
			continue;
		}

		OutAnchorTM = Checkpoint->GetRespawnTransform();
		return true;
	}

	for (TActorIterator<ACS_BossCheckpoint> It(World); It; ++It)
	{
		const ACS_BossCheckpoint* BossCheckpoint = *It;
		if (!IsValid(BossCheckpoint) || BossCheckpoint->GetFName() != CheckpointName)
		{
			continue;
		}

		OutAnchorTM = BossCheckpoint->GetRespawnTransform();
		return true;
	}

	return false;
}


FTransform ACS_CheckpointManager::ResolveRespawnTransform(const FCSCheckpointData& Data) const
{
	FTransform AnchorTM;
	if (TryGetCheckpointAnchorTransform(Data.CheckpointActorName, AnchorTM))
	{
		// 锚点标的是脚底，SetActorLocation 要的是胶囊中心，所以抬一个半高。
		// 半高优先问当前角色（可能在死亡过程中），没有就问默认角色的，
		// 两者都拿不到才用人类角色常见值 88。
		float HalfHeight = 88.f;

		const APawn* Pawn = PlayerPawn.IsValid()
			? PlayerPawn.Get()
			: UGameplayStatics::GetPlayerPawn(this, 0);

		if (Pawn)
		{
			HalfHeight = Pawn->GetSimpleCollisionHalfHeight();
		}
		else if (UWorld* World = GetWorld())
		{
			if (const AGameModeBase* GameMode = World->GetAuthGameMode())
			{
				if (const APawn* PawnCDO = GameMode->DefaultPawnClass
					? GameMode->DefaultPawnClass->GetDefaultObject<APawn>()
					: nullptr)
				{
					HalfHeight = PawnCDO->GetSimpleCollisionHalfHeight();
				}
			}
		}

		FTransform Result = AnchorTM;
		Result.SetLocation(AnchorTM.GetLocation() + FVector(0.f, 0.f, HalfHeight));
		return Result;
	}

	// 兜底：没有锚点（旧存档 / 换了关卡）就用踩进读档点那一刻记录的坐标
	return FTransform(Data.PlayerRotation, Data.PlayerLocation);
}


void ACS_CheckpointManager::ExecuteRespawn()
{
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI || !GI->HasCheckpoint())
	{
		return;
	}

	const FCSCheckpointData& Data = GI->GetCheckpoint();

	// 落点优先用读档点上的复活锚点（策划摆的），没有才退回存档坐标。
	// 这里在生成角色之前就算好：万一玩家已经不在场，SpawnActor 也要用它。
	const FTransform RespawnTM = ResolveRespawnTransform(Data);
	const FVector RespawnLoc = RespawnTM.GetLocation();
	const FRotator RespawnRot = RespawnTM.GetRotation().Rotator();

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
							RespawnLoc, RespawnRot,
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

	// 2. 瞬移到读档点的复活锚点
	Pawn->SetActorLocationAndRotation(RespawnLoc, RespawnRot, /*bSweep=*/false, nullptr,
		ETeleportType::TeleportPhysics);

	// 清掉残留速度，否则复活瞬间会带着死亡时的冲量飞出去
	if (ACharacter* Char = Cast<ACharacter>(Pawn))
	{
		if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}

		// 保险：网格若还残留物理或偏移，强制归位。
		// 布娃娃跌进虚空后网格相对位置可能被拉得很远，
		// 不归位会表现为"复活了但看不到人"。
		if (USkeletalMeshComponent* Mesh = Char->GetMesh())
		{
			if (Mesh->IsSimulatingPhysics())
			{
				Mesh->SetSimulatePhysics(false);
			}
			Mesh->SetAllBodiesSimulatePhysics(false);

			// 用布娃娃之前的原始变换，不是 ZeroVector。
			// 归零会把身体塞进胶囊中心，导致第三人称视角看起来"矮了/歪了"。
			if (bMeshTransformSaved)
			{
				Mesh->SetRelativeTransform(SavedMeshRelativeTransform);
			}

			Mesh->SetHiddenInGame(false);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 玩家已移动到 %s"), *RespawnLoc.ToCompactString());

	// 传送之后再摆一次视角：销毁死亡相机时角色还躺在原地，
	// 那次对齐用的是尸体朝向。落点朝向要以读档点为准，滚转必须是 0。
	if (ACS_PlayerController* PlayerController = Cast<ACS_PlayerController>(Pawn->GetController()))
	{
		PlayerController->RestoreViewAfterRespawn(RespawnRot.Yaw);
	}
	else if (AController* Ctrl = Pawn->GetController())
	{
		Ctrl->SetControlRotation(FRotator(0.f, RespawnRot.Yaw, 0.f));
	}

	// 诊断：传送后确认相机确实跟着 Pawn 过来了。
	// 如果相机世界位置还停在死亡点附近，说明相机没有重新附着到 Pawn，
	// 这才是"视角固定在大腿旁边、不跟随角色"的根源。
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		if (UCameraComponent* Cam = Pawn->FindComponentByClass<UCameraComponent>())
		{
			const float DistToPawn = FVector::Dist(Cam->GetComponentLocation(), Pawn->GetActorLocation());
			UE_LOG(LogTemp, Log,
				TEXT("[相机诊断] 传送后 相机世界位置=%s，Pawn=%s，距离=%.0f，激活=%s，父组件=%s"),
				*Cam->GetComponentLocation().ToCompactString(),
				*Pawn->GetActorLocation().ToCompactString(),
				DistToPawn,
				Cam->IsActive() ? TEXT("是") : TEXT("否"),
				Cam->GetAttachParent() ? *Cam->GetAttachParent()->GetName() : TEXT("无"));
		}
	}

	// 3. 复位敌人
	ResetEnemies();

	// 3.5 复位刷怪盒：已击败的永久失效，没击败的重新武装
	//    必须排在 ResetEnemies 之后 —— 那些敌人已经被上面销毁，
	//    盒子会发现自己的引用失效，从而只做状态复位，不会二次销毁。
	ResetTriggerBoxes();

	// 4. 通知场景里的空气墙落下：玩家回到门外后要重新走进来才会再次升起
	//
	// 注意这里必须调 ResetBarrierForRespawn 而不是 LowerBarrier：
	// LowerBarrier 会顺带 StopBossMusic()，而玩家复活后马上要重新进房再打一次，
	// 中途把 BOSS 音乐掐掉再重开非常突兀（表现为"我死了就没声音了"）。
	// 复活只需要墙落下，音乐应当延续。
	{
		TArray<AActor*> Barriers;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_ArenaBarrier::StaticClass(), Barriers);
		for (AActor* Barrier : Barriers)
		{
			if (ACS_ArenaBarrier* ArenaBarrier = Cast<ACS_ArenaBarrier>(Barrier))
			{
				ArenaBarrier->ResetBarrierForRespawn();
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

		// 刷怪盒临时怪的死亡不能记成"这个 BOSS 类已击杀"：
		// 那会把关卡里真正摆好的同类 BOSS 也一起判成不复活。
		// 盒子自己的 bEnemyDefeated 才是它的击杀记录。
		if (Enemy->IsSpawnedByTriggerBox())
		{
			continue;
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

	// ---------- 3.5 销毁现有全部敌人 ----------
	// 这一步必须放在"没有名单就返回"之前。
	// 之前它排在提前 return 之后，导致没有重建名单的关卡
	// （纯刷怪盒关、初始快照里只剩已死 BOSS 的关）一只敌人都不会被销毁：
	// 刷怪盒生成的敌人连同尸体一起留在场上，玩家复活后照样被追着打。
	// 清场是无条件的，重建才取决于有没有名单。
	// 旧对象连同一切残留状态一起消失，
	// 后面生成出来的就是干净的，不需要再逐项清理击退/GAS/碰撞。
	for (AActor* EnemyActor : ExistingEnemies)
	{
		if (IsValid(EnemyActor))
		{
			EnemyActor->Destroy();
		}
	}

	if (Plans.Num() == 0)
	{
		// 完全没有名单：清完场就结束，不做重建。
		// 刷怪盒的怪已经在这轮销毁里没了，后面的 ResetTriggerBoxes 只负责重新武装。
		UE_LOG(LogTemp, Warning,
			TEXT("[复活管理] 没有可用的敌人名单，已销毁 %d 个旧敌人但不重建"),
			ExistingEnemies.Num());
		return;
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
			// 运行时 Spawn 的 Pawn 不会自动获得 AIController，
			// 没有控制器就没有行为树，表现是"重建出来的小怪站着不动"。
			// 关卡里手摆的敌人能被自动接管，因为那是关卡序列化的初始 Actor。
			if (!NewEnemy->GetController())
			{
				NewEnemy->SpawnDefaultController();
			}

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

void ACS_CheckpointManager::PlayDeathSound()
{
	if (!DeathSound)
	{
		return;
	}

	// 2D 播放：这是给玩家自己的反馈音，
	// 用 AtLocation 会受距离衰减，死后尸体位置一变音量就变了。
	UGameplayStatics::PlaySound2D(this, DeathSound, DeathSoundVolume);

	UE_LOG(LogTemp, Log, TEXT("[复活管理] 播放死亡音效：%s"), *DeathSound->GetName());
}