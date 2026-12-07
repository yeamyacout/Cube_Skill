// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_ArenaBarrier.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Actor/CS_EnemyTriggerBox.h"
#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Player/CS_GameInstance.h"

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
	// 敌人胶囊的 Object Type 是自定义的 Enemy 通道（不是 Pawn），
	// 只 Block Pawn 会把敌人漏掉——表现为 Boss 能被推出房间。
	BarrierWall->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	BarrierWall->SetGenerateOverlapEvents(false);
	BarrierWall->SetHiddenInGame(true);

	// 两条音乐轨常驻：不设 Sound，具体资源在细节面板填。
	// 魂类的做法是"音乐一直在播、只改音量"，交叉淡入不会有接缝，
	// 所以这里用两个组件同时挂在 Actor 上，Play / Stop 只切音量。
	BossMusicComp = CreateDefaultSubobject<UAudioComponent>(TEXT("BossMusicComp"));
	BossMusicComp->SetupAttachment(TriggerBox);
	BossMusicComp->bAutoActivate = false;
	BossMusicComp->bIsUISound = true;   // 2D 音乐，不受空间衰减影响

	ExplorationMusicComp = CreateDefaultSubobject<UAudioComponent>(TEXT("ExplorationMusicComp"));
	ExplorationMusicComp->SetupAttachment(TriggerBox);
	ExplorationMusicComp->bAutoActivate = false;
	ExplorationMusicComp->bIsUISound = true;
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

	// 地图边界墙：关卡一开始就挡住，之后不再升降。
	// 这类墙不响应触发区，也不等 Boss 死亡——
	// 它唯一的作用就是防止玩家走出地图。
	if (bAlwaysBlock)
	{
		// 触发区对边界墙没有意义，关掉避免误触发升降逻辑
		if (TriggerBox)
		{
			TriggerBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			TriggerBox->SetGenerateOverlapEvents(false);
		}

		bBarrierUp = true;
		RefreshBarrier();

		UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 为地图边界墙，已常驻阻挡"), *GetName());
		return;
	}

	// Boss 一开始在房间里站着不动，等玩家进 Boss 存档点后才行动。
	// 一关多个 Boss 房时，每个房间的墙填自己的 Boss，互不干扰。
	if (BossesToManage.Num() > 0)
	{
		for (const TObjectPtr<ACS_EnemyCharacter>& Boss : BossesToManage)
		{
			if (IsValid(Boss))
			{
				Boss->EnterDormantState();
			}
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[空气墙] %s 没有配置 BossesToManage，这道墙不会自动解除"), *GetName());
	}

	// 音乐：环境音乐在关卡开始就播。
	//
	// 关键设计：音乐由 GameInstance 统一管理，不用本 Actor 的组件。
	// 原因：一张关卡可能摆多个空气墙（两个入口），
	// 如果每个都用自己的音频组件播同一首环境音乐，
	// 就会出现"N 份音乐叠在一起响"，进出 BOSS 房时也很难统一静音。
	// 交给 GameInstance 后全关只有一份，状态统一。
	//
	// 由 CS_MusicController 统一管理音乐时（bManageMusic = false），
	// 这里什么都不做，避免两套系统各播一份背景音乐。
	if (bManageMusic)
	{
		if (ExplorationMusic)
		{
			if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
			{
				GI->SetExplorationMusic(ExplorationMusic, MusicFadeInTime, ExplorationMusicVolume);
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[空气墙] %s 没有配置 Exploration Music，不会播放环境音乐"), *GetName());
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 就绪，触发区 %s，墙面尺寸 %s，负责 Boss %d 个"),
		*GetName(), *TriggerExtent.ToCompactString(), *BarrierExtent.ToCompactString(),
		BossesToManage.Num());
}


void ACS_ArenaBarrier::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}


void ACS_ArenaBarrier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 每帧检查本墙负责的 Boss 是不是都被打死了。
	// 用查击杀记录而不是 OnDeath 绑定：敌人会在玩家死亡时整体销毁重建，
	// 旧绑定跟着消失，重建后的新 Boss 死亡时墙收不到通知。
	if (!bBossDefeated && (BossesToManage.Num() > 0 || BossSpawnBoxes.Num() > 0))
	{
		bool bAllKilled = true;

		// ---- 1. 静态摆放的 Boss：查击杀记录 ----
		if (BossesToManage.Num() > 0)
		{
			if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
			{
				for (const TObjectPtr<ACS_EnemyCharacter>& Boss : BossesToManage)
				{
					if (!IsValid(Boss))
					{
						// 指针暂时失效（可能正在重建），当作还没打完，下一帧再看
						bAllKilled = false;
						continue;
					}

					// 查这个 Boss 的类有没有留下击杀记录。
					// 用类而不是实例：玩家死亡后 Boss 会被销毁重建，
					// 实例换了但类不变，记录仍然有效。
					if (!GI->IsEnemyKilled(Boss->GetClass()))
					{
						bAllKilled = false;
						break;
					}
				}
			}
		}

		// ---- 2. 刷怪盒生成的 Boss：直接问盒子 ----
		// 盒子内部已处理"还没刷出来"和"刷出来被打死"两种情况。
		if (bAllKilled && BossSpawnBoxes.Num() > 0)
		{
			for (const TObjectPtr<ACS_EnemyTriggerBox>& Box : BossSpawnBoxes)
			{
				if (!IsValid(Box))
				{
					bAllKilled = false;
					continue;
				}

				// 没触发过（Boss 还没刷出来）不算打完，
				// 否则玩家一进房间墙就没了。
				if (!Box->HasTriggered() || !Box->IsEnemyDefeated())
				{
					bAllKilled = false;
					break;
				}
			}
		}

		if (bAllKilled)
		{
			bBossDefeated = true;
			LowerBarrier();
			UE_LOG(LogTemp, Log,
				TEXT("[空气墙] %s 本房间 Boss 全部被击败（静态 %d，刷怪盒 %d），解除阻挡"),
				*GetName(), BossesToManage.Num(), BossSpawnBoxes.Num());
		}
	}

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
	// 边界墙已经在 BeginPlay 里一直挡着，不走这套升降流程
	if (bAlwaysBlock)
	{
		return;
	}

	if (bBarrierUp || bBossDefeated)
	{
		// 加日志方便排查"为什么不响"：
		// bBossDefeated 为真说明 Boss 已被判定打死，墙不会再升起、音乐也不会再播。
		UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 拒绝升起：已升起=%s，Boss已击败=%s"),
			*GetName(),
			bBarrierUp ? TEXT("是") : TEXT("否"),
			bBossDefeated ? TEXT("是") : TEXT("否"));
		return;
	}

	bBarrierUp = true;
	RefreshBarrier();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 已升起，玩家被限制在房间内"), *GetName());

	// 进房即开 BOSS 战音乐（交叉淡入）
	PlayBossMusic();

	// 多入口联动：玩家从 A 口进来时，B 口的墙也要一起升起，
	// 否则他能从没堵住的那个口直接跑出房间。
	if (bLinkWithOtherBarriers)
	{
		ApplyToAllBarriers(true);
	}
}


void ACS_ArenaBarrier::LowerBarrier()
{
	// 地图边界墙永远不解除：它挡的是地图外，不是某个房间
	if (bAlwaysBlock)
	{
		return;
	}

	if (!bBarrierUp)
	{
		return;
	}

	bBarrierUp = false;
	RefreshBarrier();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 已落下"), *GetName());

	// BOSS 结束：战斗音乐淡出，环境音乐回来
	StopBossMusic();

	if (bLinkWithOtherBarriers)
	{
		ApplyToAllBarriers(false);
	}
}


void ACS_ArenaBarrier::ResetBarrierForRespawn()
{
	// 地图边界墙不受复活影响，一直挡着
	if (bAlwaysBlock)
	{
		return;
	}

	// 玩家死亡复活：战斗从头开始，音乐也从头开始。
	//   1) 墙落下，让玩家能重新走进来触发
	//   2) BOSS 音乐停掉（走 Stop 真正停止，不是设音量 0 —— 那会留下实例叠音）
	//   3) 玩家重新走进房间时 RaiseBarrier 会再次 PlayBossMusic
	bBarrierUp = false;
	RefreshBarrier();

	StopBossMusic();

	UE_LOG(LogTemp, Log, TEXT("[空气墙] %s 因玩家复活复位（音乐已停，进房重播）"), *GetName());

	if (bLinkWithOtherBarriers)
	{
		UWorld* World = GetWorld();
		if (World)
		{
			TArray<AActor*> Found;
			UGameplayStatics::GetAllActorsOfClass(World, ACS_ArenaBarrier::StaticClass(), Found);
			for (AActor* Actor : Found)
			{
				ACS_ArenaBarrier* Other = Cast<ACS_ArenaBarrier>(Actor);
				// 边界墙不跟着房间复位
				if (Other && Other != this && Other->bLinkWithOtherBarriers && !Other->bAlwaysBlock)
				{
					Other->bBarrierUp = false;
					Other->RefreshBarrier();
				}
			}
		}
	}
}


void ACS_ArenaBarrier::PlayBossMusic()
{
	// 音乐默认交给 CS_MusicController 统一管理。
	// 这里再切一次会和它打架：实测表现为
	// "战斗音乐刚响起，一秒后被空气墙配的背景音乐顶掉"。
	if (!bManageMusic)
	{
		return;
	}

	// 全关只有一份音乐，交给 GameInstance。
	// 这样多个空气墙不会各播一份，进出 BOSS 房也能统一切换。
	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// 这里不再调 SetExplorationMusic。
	// 环境音乐在关卡开始时由 BeginPlay 登记过一次就够了；
	// 每次进房都重新登记会把音量状态搅乱（表现为死过之后音量变小）。
	// StopBossBattleMusic 里已经有 CurrentExplorationMusic 可以恢复。

	if (BossMusic)
	{
		GI->PlayBossBattleMusic(BossMusic, 0.f, 0.f, BossMusicVolume);
		UE_LOG(LogTemp, Log, TEXT("[空气墙] BOSS 战音乐开始：%s（音量 %.2f）"),
			*BossMusic->GetName(), BossMusicVolume);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[空气墙] %s 没有配置 Boss Music"), *GetName());
	}
}


void ACS_ArenaBarrier::StopBossMusic()
{
	if (!bManageMusic)
	{
		return;
	}

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	// 幂等：多个空气墙会各调一次，重复执行会把环境音乐反复恢复，音量互相踩。
	// 由 GameInstance 自己判断"当前有没有在放 BOSS 音乐"，没有就什么都不做。
	GI->StopBossBattleMusic(0.f, 0.f);
	UE_LOG(LogTemp, Log, TEXT("[空气墙] BOSS 战音乐停止"));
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
		// 也跳过地图边界墙：它们常驻阻挡，不应该被房间的升降带着走
		if (!Other || Other == this || !Other->bLinkWithOtherBarriers || Other->bAlwaysBlock)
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


