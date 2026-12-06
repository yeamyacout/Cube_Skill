// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/CS_GameInstance.h"

#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"

UCS_GameInstance::UCS_GameInstance()
{
}


void UCS_GameInstance::Init()
{
	Super::Init();
}


void UCS_GameInstance::SavePlayerState(const FCSSavedPlayerState& InState)
{
	SavedPlayerState = InState;

	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 已保存玩家状态：血量 %.1f / %.1f，方块 %d 个"),
		SavedPlayerState.Health, SavedPlayerState.MaxHealth, SavedPlayerState.UnlockedCubeClasses.Num());
}


void UCS_GameInstance::ClearPlayerState()
{
	SavedPlayerState = FCSSavedPlayerState();
	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 已清空玩家状态"));
}


void UCS_GameInstance::MarkEnemyKilled(TSubclassOf<AActor> EnemyClass)
{
	if (!EnemyClass)
	{
		return;
	}

	// 只有"独一份"的类才算 BOSS：小怪死了要重刷，不能记成永久击杀。
	// 关卡初始信息还没采集到的时候不判断（放过），等采集后自然能区分。
	if (LevelEnemyClassCounts.Num() > 0)
	{
		const int32* Count = LevelEnemyClassCounts.Find(EnemyClass);
		if (!Count || *Count > 1)
		{
			return;   // 多个同类 = 小怪，不记录
		}
	}

	// 已经记过就不重复记：死亡路径可能被走到多次，
	// 反复打印日志既没用也会刷屏。
	if (KilledEnemyClasses.Contains(EnemyClass))
	{
		return;
	}

	KilledEnemyClasses.Add(EnemyClass);
	UE_LOG(LogTemp, Log, TEXT("[击杀记录] %s 已被永久击杀，之后不再复活"), *EnemyClass->GetName());
}


bool UCS_GameInstance::IsEnemyKilled(TSubclassOf<AActor> EnemyClass) const
{
	return EnemyClass && KilledEnemyClasses.Contains(EnemyClass);
}


void UCS_GameInstance::ClearKilledEnemies()
{
	KilledEnemyClasses.Reset();
	UE_LOG(LogTemp, Log, TEXT("[击杀记录] 已清空"));
}


void UCS_GameInstance::CaptureLevelEnemyInitStates(const TArray<FCSLevelEnemyInitState>& InStates){
	LevelEnemyInitStates = InStates;

	// 顺便统计每个类有几个：只出现一次的就是 BOSS，
	// 后面 MarkEnemyKilled 用这个判断要不要记成"永久击杀"。
	LevelEnemyClassCounts.Reset();
	for (const FCSLevelEnemyInitState& Init : LevelEnemyInitStates)
	{
		if (Init.EnemyClass)
		{
			int32& Count = LevelEnemyClassCounts.FindOrAdd(Init.EnemyClass);
			Count++;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[关卡初始] 已记录 %d 个敌人的初始状态，共 %d 种类"),
		LevelEnemyInitStates.Num(), LevelEnemyClassCounts.Num());
}


void UCS_GameInstance::ClearLevelEnemyInitStates()
{
	LevelEnemyInitStates.Reset();
	UE_LOG(LogTemp, Log, TEXT("[关卡初始] 已清空敌人初始状态"));
}


void UCS_GameInstance::SaveCheckpoint(const FCSCheckpointData& InData)
{
	CheckpointData = InData;

	UE_LOG(LogTemp, Log, TEXT("[读档点] 已保存：位置 %s，血量 %.1f，方块 %d 个"),
		*CheckpointData.PlayerLocation.ToCompactString(),
		CheckpointData.PlayerHealth,
		CheckpointData.UnlockedCubeClasses.Num());
}


void UCS_GameInstance::ReloadCurrentLevelForRespawn(float FadeOutTime)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 记录当前关卡名，重载后还是这一关
	const FString CurrentLevelName = UGameplayStatics::GetCurrentLevelName(this, /*bRemovePrefixString=*/true);
	if (CurrentLevelName.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[复活] 取不到当前关卡名，无法重载"));
		return;
	}

	// 标记：新关卡起来后要把玩家放到读档点
	bPendingRespawn = true;

	UE_LOG(LogTemp, Log, TEXT("[复活] 重载关卡 %s（重载后复位玩家与全部敌人）"), *CurrentLevelName);

	// 黑屏 -> 重载
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->ClientSetCameraFade(true, FColor::Black,
			FVector2D(0.f, FadeOutTime), false, /*bHoldWhenFinished=*/true);
	}

	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([this, CurrentLevelName]()
	{
		UGameplayStatics::OpenLevel(this, FName(*CurrentLevelName));
	}), FMath::Max(FadeOutTime, 0.1f), false);
}


void UCS_GameInstance::TravelToLevelWithFade(const FString& LevelName, float FadeOutTime, float HoldTime)
{
	if (bTravelling)
	{
		UE_LOG(LogTemp, Warning, TEXT("[关卡流程] 已在转场中，忽略重复请求"));
		return;
	}

	if (LevelName.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[关卡流程] 目标关卡名为空，放弃切换"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bTravelling = true;
	PendingLevelName = LevelName;

	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 开始转场 -> %s（淡出 %.2fs）"), *LevelName, FadeOutTime);

	// 淡出：全屏变黑。
	// 用 PlayerController 作为遮罩宿主，它会随新关卡重建，
	// 所以下一次进入新关卡时需要重新淡入（由关卡自行处理或保持黑屏过渡）。
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->ClientSetCameraFade(
			/*bFadeIn=*/true,                        // true = 淡出到黑
			FColor(0.f, 0.f, 0.f, 255.f),
			FVector2D(0.f, FadeOutTime),
			/*bShouldFadeAudio=*/false,
			/*bHoldWhenFinished=*/true);
	}

	// 淡出 + 全黑保持之后，再真正加载关卡
	const float Delay = FMath::Max(FadeOutTime + HoldTime, 0.1f);
	World->GetTimerManager().SetTimer(
		TravelTimerHandle, this, &UCS_GameInstance::HandleTravelReady, Delay, /*bLoop=*/false);
}


void UCS_GameInstance::HandleTravelReady()
{
	if (PendingLevelName.IsEmpty())
	{
		bTravelling = false;
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 加载关卡：%s"), *PendingLevelName);

	// 用 OpenLevel 切换主关卡。
	// GameInstance 不受影响，玩家状态会跨关卡保留。
	UGameplayStatics::OpenLevel(this, FName(*PendingLevelName));

	// 重置标记：新关卡加载后会重新开始，避免卡在"转场中"状态
	bTravelling = false;
	PendingLevelName.Reset();
}

// ==================== 全局音乐管理 ====================

UAudioComponent* UCS_GameInstance::EnsureMusicComponent(
	TObjectPtr<UAudioComponent>& InOutComp, const TCHAR* CompName, USoundBase* Sound)
{
	// 已经有效就直接用
	if (IsValid(InOutComp) && InOutComp->IsValidLowLevel())
	{
		return InOutComp;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	// SpawnSound2D 必须传真实 Sound：传 nullptr 会直接返回空指针
	// （日志里表现为"创建音乐组件失败"）。
	if (!Sound)
	{
		return nullptr;
	}

	// 关键：创建时音量传 0。
	//
	// SpawnSound2D 会立即以传入的音量开始播放。如果这里传 1.0，
	// 组件就先用满音量响一下，之后我们才 SetVolumeMultiplier(0.4) 拉下来，
	// 听感就是"第一次进关特别大声，之后重启流程音量反而正常"。
	// 传 0 让它静默创建，再由调用方设成目标音量后 Play。
	InOutComp = UGameplayStatics::SpawnSound2D(World, Sound, 0.f, /*VolumeMultiplier=*/0.f, 0.f, nullptr,
		/*bPersistAcrossLevelTransition=*/true, /*bAutoDestroy=*/false);

	// 创建后可能已经在放，先停掉，等调用方设好音量再 Play，
	// 保证任何音量变化都发生在"已停止"状态，不会出现中途音量跳变。
	if (IsValid(InOutComp))
	{
		InOutComp->Stop();
	}

	return InOutComp;
}


void UCS_GameInstance::SetExplorationMusic(USoundBase* Music, float FadeInTime, float Volume)
{
	if (!Music)
	{
		return;
	}

	// 记住资源与音量：BOSS 战结束后要按这个恢复
	CurrentExplorationMusic = Music;
	ExplorationMusicVolume = Volume;

	// 已经为这首曲子建过组件、而且它正在播 —— 说明这次只是重复登记，
	// 把音量对齐到期望值就返回，不要重新 Play。
	// （多个空气墙会在 BeginPlay 里各调一次本函数）
	if (IsValid(ExplorationMusicComp)
		&& ExplorationMusicComp->IsPlaying()
		&& ExplorationMusicComp->Sound == Music)
	{
		// 只有在"当前不在 BOSS 战"时才把音量拉回环境音量，
		// 否则会把 BOSS 战期间的静音状态覆盖掉。
		if (!IsValid(BossBattleMusicComp) || !BossBattleMusicComp->IsPlaying())
		{
			ExplorationMusicComp->SetVolumeMultiplier(Volume);
		}
		return;
	}

	if (UAudioComponent* Comp = EnsureMusicComponent(ExplorationMusicComp, TEXT("ExplorationMusicComp"), Music))
	{
		if (Comp->Sound != Music)
		{
			Comp->SetSound(Music);
		}

		// 直接设目标音量后 Play，不用 FadeIn。
		// 实测 FadeIn 在 SpawnSound2D 出来的组件上会把音量锁死在 0。
		Comp->SetVolumeMultiplier(Volume);
		if (!Comp->IsPlaying())
		{
			Comp->Play();
		}

		UE_LOG(LogTemp, Log, TEXT("[音乐] 环境音乐开始：%s（音量 %.2f，正在播放=%s）"),
			*Music->GetName(), Volume, Comp->IsPlaying() ? TEXT("是") : TEXT("否"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[音乐] 创建环境音乐组件失败"));
	}
}


void UCS_GameInstance::PlayBossBattleMusic(USoundBase* Music, float FadeInTime,
	float FadeOutTime, float Volume)
{
	if (!Music)
	{
		return;
	}

	// 环境音乐退场：真正 Stop 掉，不是设音量 0。
	// 音量设 0 只是让它静音，实例还在跑；之后恢复时再 Play 又会多一个实例，
	// 多个实例同相播放互相干涉，听感就是"音量变小/发虚"。
	if (IsValid(ExplorationMusicComp) && ExplorationMusicComp->IsPlaying())
	{
		ExplorationMusicComp->Stop();
		UE_LOG(LogTemp, Log, TEXT("[音乐] 环境音乐已停止"));
	}

	// 幂等：已经在放同一首 BOSS 音乐就什么都不做。
	// 玩家复活后重新进房、或多个入口联动都会再调一次本函数，
	// 每次都 Play 会叠出多个实例，听感就是音量变小/发虚。
	if (IsValid(BossBattleMusicComp)
		&& BossBattleMusicComp->IsPlaying()
		&& BossBattleMusicComp->Sound == Music)
	{
		return;
	}

	if (UAudioComponent* Comp = EnsureMusicComponent(BossBattleMusicComp, TEXT("BossBattleMusicComp"), Music))
	{
		if (Comp->Sound != Music)
		{
			Comp->SetSound(Music);
		}

		// 关键：先真正 Stop 再设音量，避免多个播放实例叠在一起。
		// Play() 每调一次就多一个实例，只把旧实例音量设 0 并没有停止它，
		// 两个实例同相播放会互相干涉，听感就是"音量变小/发虚"。
		Comp->Stop();
		Comp->SetVolumeMultiplier(Volume);
		Comp->Play();

		UE_LOG(LogTemp, Log, TEXT("[音乐] BOSS 战音乐开始：%s（音量 %.2f，正在播放=%s）"),
			*Music->GetName(), Volume, Comp->IsPlaying() ? TEXT("是") : TEXT("否"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[音乐] 创建 BOSS 音乐组件失败"));
	}
}


void UCS_GameInstance::StopBossBattleMusic(float FadeOutTime, float FadeInTime)
{
	// 幂等保护：当前没有 BOSS 音乐在放，说明已经停过了，直接返回。
	// 多个空气墙会各调一次本函数，重复执行会把环境音乐反复恢复、音量互相踩。
	const bool bBossWasPlaying = IsValid(BossBattleMusicComp) && BossBattleMusicComp->IsPlaying();
	if (!bBossWasPlaying)
	{
		return;
	}

	BossBattleMusicComp->Stop();

	// 环境音乐回来
	if (CurrentExplorationMusic)
	{
		if (UAudioComponent* Comp = EnsureMusicComponent(ExplorationMusicComp, TEXT("ExplorationMusicComp"), CurrentExplorationMusic))
		{
			// 同样先 Stop 再 Play，避免残留实例叠加
			Comp->Stop();
			Comp->SetSound(CurrentExplorationMusic);
			Comp->SetVolumeMultiplier(ExplorationMusicVolume);
			Comp->Play();
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐] BOSS 战结束，环境音乐恢复（音量 %.2f）"), ExplorationMusicVolume);
}

