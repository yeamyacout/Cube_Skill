// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/CS_GameInstance.h"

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


void UCS_GameInstance::CaptureLevelEnemyInitStates(const TArray<FCSLevelEnemyInitState>& InStates)
{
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
