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


void UCS_GameInstance::SaveCheckpoint(const FCSCheckpointData& InData)
{
	CheckpointData = InData;

	UE_LOG(LogTemp, Log, TEXT("[读档点] 已保存：位置 %s，血量 %.1f，方块 %d 个"),
		*CheckpointData.PlayerLocation.ToCompactString(),
		CheckpointData.PlayerHealth,
		CheckpointData.UnlockedCubeClasses.Num());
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
