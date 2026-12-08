// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_MusicController.h"

#include "Actor/CS_BossCheckpoint.h"
#include "Actor/CS_EnemyTriggerBox.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Player/CS_GameInstance.h"

ACS_MusicController::ACS_MusicController()
{
	PrimaryActorTick.bCanEverTick = true;
	// 每秒查 5 次足够：踩存档点是个"进入区域"事件，不需要逐帧判定
	PrimaryActorTick.TickInterval = 0.2f;
}


void ACS_MusicController::BeginPlay()
{
	Super::BeginPlay();

	RefreshWatchedCheckpoints();

	if (bAutoPlayOnBeginPlay)
	{
		PlayBackgroundMusic();
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐控制] %s 就绪：背景=%s，战斗=%s，监听存档点 %d 个"),
		*GetName(),
		BackgroundMusic ? *BackgroundMusic->GetName() : TEXT("<未配置>"),
		BattleMusic ? *BattleMusic->GetName() : TEXT("<未配置>"),
		WatchedCheckpoints.Num());
}


void ACS_MusicController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	CheckCheckpointTriggers();
}


void ACS_MusicController::RefreshWatchedCheckpoints()
{
	// 手动配了就用配的；没配就自动扫场景里的所有 Boss 存档点。
	// 自动扫描的意义：关卡里摆了几个 Boss 存档点，控制器不用一个个拖。
	if (WatchedCheckpoints.Num() > 0)
	{
		return;
	}

	if (!GetWorld())
	{
		return;
	}

	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), ACS_BossCheckpoint::StaticClass(), Found);
	for (AActor* Actor : Found)
	{
		if (ACS_BossCheckpoint* Checkpoint = Cast<ACS_BossCheckpoint>(Actor))
		{
			WatchedCheckpoints.Add(Checkpoint);
		}
	}
}


void ACS_MusicController::PlayBackgroundMusic()
{
	if (!BackgroundMusic)
	{
		return;
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		GI->SetExplorationMusic(BackgroundMusic, 0.f, BackgroundMusicVolume);
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐控制] 播放背景音乐：%s"), *BackgroundMusic->GetName());
}


void ACS_MusicController::PlayBattleMusic()
{
	if (bInBattle)
	{
		return;
	}

	bInBattle = true;

	if (!BattleMusic)
	{
		UE_LOG(LogTemp, Warning, TEXT("[音乐控制] 没有配置 Battle Music，战斗时不会有战斗音乐"));
		return;
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		GI->PlayBossBattleMusic(BattleMusic, 0.f, 0.f, BattleMusicVolume);
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐控制] 切到战斗音乐：%s"), *BattleMusic->GetName());
}


void ACS_MusicController::EndBattleMusic()
{
	if (!bInBattle)
	{
		return;
	}

	bInBattle = false;

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		GI->StopBossBattleMusic(0.f, 0.f);
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐控制] 战斗音乐结束，恢复背景音乐"));
}


void ACS_MusicController::CheckCheckpointTriggers()
{
	if (!GetWorld())
	{
		return;
	}

	// 已经是战斗状态时，只结算"当前这场"
	if (bInBattle)
	{
		// ---- 1. 配了刷怪盒：只看盒子 ----
		// Boss 由刷怪盒动态生成时，存档点那边拖不进 Boss，
		// 只能靠盒子自己报"我的敌人死了没"。
		//
		// 注意只检查 CurrentBattleBoxes，不是全部 WatchedSpawnBoxes：
		// 一关多个 Boss 房时，打完 A 就该让音乐回到背景，
		// 而不是等 B、C 也打完（那样 A 房里会一直响着战斗音乐）。
		if (CurrentBattleBoxes.Num() > 0)
		{
			bool bAllBoxesCleared = true;
			for (const TObjectPtr<ACS_EnemyTriggerBox>& Box : CurrentBattleBoxes)
			{
				if (!IsValid(Box))
				{
					bAllBoxesCleared = false;
					continue;
				}

				// 没触发过（Boss 还没刷出来）不算打完
				if (!Box->HasTriggered() || !Box->IsEnemyDefeated())
				{
					bAllBoxesCleared = false;
					break;
				}
			}

			if (bAllBoxesCleared)
			{
				UE_LOG(LogTemp, Log, TEXT("[音乐控制] 本场战斗的 Boss 已被击败，结束战斗音乐"));
				EndBattleMusic();
			}
			return;
		}

		// ---- 2. 没配刷怪盒：按当前存档点的 Boss 列表判断 ----
		if (IsValid(ActiveCheckpoint) && !AreBossesOfCheckpointAllDead(ActiveCheckpoint))
		{
			return;   // 本场还没打完
		}

		EndBattleMusic();
		return;
	}

	// 非战斗状态：看有没有玩家踩进存档点
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}

	for (const TObjectPtr<ACS_BossCheckpoint>& Checkpoint : WatchedCheckpoints)
	{
		if (!IsValid(Checkpoint))
		{
			continue;
		}

		// 已经在里面的存档点不重复触发（离开后再进来才会重新开始）
		if (ActiveCheckpoint == Checkpoint)
		{
			continue;
		}

		// 玩家在这个存档点的触发范围内。
		// 存档点默认触发盒是 150x150x100，加上玩家的胶囊高度，
		// 这里用 400cm 的水平距离做判定，容错足够且不会误触太远。
		const FVector ToPlayer = Player->GetActorLocation() - Checkpoint->GetActorLocation();
		const float HorizontalDistSq = FVector(ToPlayer.X, ToPlayer.Y, 0.f).SizeSquared();

		if (HorizontalDistSq <= FMath::Square(400.f))
		{
			ActiveCheckpoint = Checkpoint;

			// 决定这一场要盯哪些刷怪盒：
			//   优先用存档点自己配的 Boss 列表反查刷怪盒；
			//   没配就退回到控制器上的整个列表（兼容单房间场景）。
			CurrentBattleBoxes.Reset();
			ResolveBattleBoxesForCheckpoint(Checkpoint);

			UE_LOG(LogTemp, Log, TEXT("[音乐控制] 玩家进入 Boss 存档点 %s，开始战斗音乐（盯 %d 个刷怪盒）"),
				*Checkpoint->GetName(), CurrentBattleBoxes.Num());

			PlayBattleMusic();
			break;
		}
	}
}


void ACS_MusicController::ResolveBattleBoxesForCheckpoint(ACS_BossCheckpoint* Checkpoint)
{
	// 把"这个存档点管的刷怪盒"挑出来。
	//
	// 优先用存档点上直接配置的 BossSpawnBoxes：
	// 刷怪盒生成的 Boss 在编辑器里没有实例，BossesToActivate 拖不进去，
	// 只能靠拖刷怪盒来指明"这个存档点管哪个房间"。
	if (!IsValid(Checkpoint))
	{
		return;
	}

	const TArray<TObjectPtr<ACS_EnemyTriggerBox>>& OwnBoxes = Checkpoint->GetBossSpawnBoxes();
	if (OwnBoxes.Num() > 0)
	{
		CurrentBattleBoxes = OwnBoxes;
		return;
	}

	// 存档点没配刷怪盒：退回到按 Boss 类匹配（静态 Boss 的场景）
	if (WatchedSpawnBoxes.Num() == 0)
	{
		return;
	}

	const TArray<TObjectPtr<ACS_EnemyCharacter>>& BossList = Checkpoint->GetBossesToActivate();

	if (BossList.Num() == 0)
	{
		// 什么都没配：退回整个列表，保证音乐至少能正常结束
		CurrentBattleBoxes = WatchedSpawnBoxes;
		return;
	}

	// 收集这个存档点关心的 Boss 类
	TSet<UClass*> BossClasses;
	for (const TObjectPtr<ACS_EnemyCharacter>& Boss : BossList)
	{
		if (IsValid(Boss))
		{
			BossClasses.Add(Boss->GetClass());
		}
	}

	for (const TObjectPtr<ACS_EnemyTriggerBox>& Box : WatchedSpawnBoxes)
	{
		if (!IsValid(Box))
		{
			continue;
		}

		// 盒子的敌人类属于这个存档点管的 Boss → 归本场战斗
		if (BossClasses.Contains(Box->GetEnemyClass()))
		{
			CurrentBattleBoxes.Add(Box);
		}
	}

	// 一个都没匹配上：退回到整个列表，避免战斗音乐永远结束不了
	if (CurrentBattleBoxes.Num() == 0)
	{
		CurrentBattleBoxes = WatchedSpawnBoxes;
	}
}


bool ACS_MusicController::AreBossesOfCheckpointAllDead(ACS_BossCheckpoint* Checkpoint) const
{
	if (!IsValid(Checkpoint))
	{
		return true;
	}

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return true;
	}

	// 先看存档点自己配的刷怪盒。
	// Boss 由刷怪盒动态生成时，BossesToActivate 是拖不进去的，
	// 只查那个列表会永远返回"还没打完"，战斗音乐就再也停不下来。
	const TArray<TObjectPtr<ACS_EnemyTriggerBox>>& Boxes = Checkpoint->GetBossSpawnBoxes();
	if (Boxes.Num() > 0)
	{
		for (const TObjectPtr<ACS_EnemyTriggerBox>& Box : Boxes)
		{
			// 盒子还没触发（Boss 没刷出来）或敌人还活着 → 没打完
			if (!IsValid(Box) || !Box->HasTriggered() || !Box->IsEnemyDefeated())
			{
				return false;
			}
		}
		return true;
	}

	// 看这个存档点配置的 Boss 是否全部留下了击杀记录。
	// 用类而不是实例：玩家死亡后 Boss 会被销毁重建，实例换了但类不变。
	const TArray<TObjectPtr<ACS_EnemyCharacter>>& BossList = Checkpoint->GetBossesToActivate();

	if (BossList.Num() == 0)
	{
		// 既没配刷怪盒也没配 Boss：真的没法判断，
		// 返回 true 让音乐正常结束，总比永远响着好。
		UE_LOG(LogTemp, Warning,
			TEXT("[音乐控制] 存档点 %s 既没有 BossSpawnBoxes 也没有 BossesToActivate，"
				 "无法判断战斗是否结束，按已结束处理"),
			*Checkpoint->GetName());
		return true;
	}

	for (const TObjectPtr<ACS_EnemyCharacter>& Boss : BossList)
	{
		if (!IsValid(Boss))
		{
			// 指针暂时失效（可能正在重建），当作还没打完
			return false;
		}

		if (!GI->IsEnemyKilled(Boss->GetClass()))
		{
			return false;
		}
	}

	return true;
}
