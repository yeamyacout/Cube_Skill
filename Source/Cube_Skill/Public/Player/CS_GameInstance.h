// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "CS_GameInstance.generated.h"

class ACS_CubeProjectile;

/**
 * 跨关卡保存的玩家状态
 *
 * OpenLevel 会销毁整个世界，玩家 Actor、方块、轨迹全部重建。
 * 只有 GameInstance 贯穿整个游戏会话，所以需要跨场景延续的数据放这里。
 */
USTRUCT(BlueprintType)
struct FCSSavedPlayerState
{
	GENERATED_BODY()

	/** 当前生命值（<=0 表示未记录，按满血处理） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	float Health = -1.f;

	/** 最大生命值 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	float MaxHealth = -1.f;

	/** 已获得的能力方块类（按获取顺序） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	TArray<TSubclassOf<ACS_CubeProjectile>> UnlockedCubeClasses;

	/** 当前选中的方块索引 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	int32 SelectedCubeIndex = 0;

	/** 是否有存档可恢复 */
	bool IsValid() const { return Health > 0.f; }
};

/**
 * 敌人复活位记录
 *
 * 魂类做法：敌人死亡后回到关卡里摆放时的初始位置、回满血。
 * 所以这里存的是"出生点"，在敌人第一次生成时记录一次。
 */
USTRUCT(BlueprintType)
struct FCSCheckpointEnemySnapshot
{
	GENERATED_BODY()

	/** 敌人对象的软引用路径（关卡里 Actor 路径稳定，不依赖指针） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FSoftObjectPath EnemyPath;

	/** 出生点位置（魂类：复活回这里，而不是存档时所在位置） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FVector SpawnLocation = FVector::ZeroVector;

	/** 出生点朝向 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FRotator SpawnRotation = FRotator::ZeroRotator;

	/**
	 * 存档瞬间这个敌人是否还活着
	 *
	 * 魂类规则：Boss 只要被清掉就不再回来。
	 * 存档时如果它已经死了，复活流程就要跳过它，
	 * 否则会出现"打完 Boss 去别处送死，回来发现 Boss 又刷新了"。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	bool bWasAlive = true;
};

/**
 * 读档点数据（本次游戏内有效，不落盘）
 *
 * 为什么用位置快照而不是存 Actor 指针：
 *   敌人、机关可能被销毁重建，指针会失效；
 *   位置和血量是可重建的纯数据，复活时照着摆回去即可。
 */
USTRUCT(BlueprintType)
struct FCSCheckpointData
{
	GENERATED_BODY()

	/** 玩家在读档点的位置 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FVector PlayerLocation = FVector::ZeroVector;

	/** 玩家在读档点的朝向 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FRotator PlayerRotation = FRotator::ZeroRotator;

	/** 读档时玩家血量 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	float PlayerHealth = -1.f;

	/** 读档时已解锁的能力方块 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	TArray<TSubclassOf<ACS_CubeProjectile>> UnlockedCubeClasses;

	/**
	 * 这个读档点要复活的敌人（含存档时的位置与血量）
	 *
	 * 每个读档点可以配不同的敌人名单：玩家最后进哪个点，
	 * 复活时就按哪个点的名单和状态还原。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	TArray<FCSCheckpointEnemySnapshot> EnemiesToReset;

	/** 是否已经存过读档点 */
	bool IsValid() const { return PlayerHealth > 0.f; }
};

/**
 * 游戏实例
 *
 * 职责：
 *   · 跨关卡保存 / 恢复玩家状态
 *   · 提供带淡入淡出的关卡切换入口
 */
UCLASS()
class CUBE_SKILL_API UCS_GameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	UCS_GameInstance();

	// ---------- 玩家状态 ----------

	/** 保存玩家状态（切场景前调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void SavePlayerState(const FCSSavedPlayerState& InState);

	/** 读取玩家状态 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	const FCSSavedPlayerState& GetPlayerState() const { return SavedPlayerState; }

	/** 是否有可恢复的玩家状态 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool HasPlayerState() const { return SavedPlayerState.IsValid(); }

	/** 清空玩家状态（新游戏时调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearPlayerState();

	/** 已请求过转场（防止玩家连续踩光圈重复触发） */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool IsTravelling() const { return bTravelling; }

	// ---------- 读档点 ----------

	/** 保存读档点（玩家走进读档点时调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void SaveCheckpoint(const FCSCheckpointData& InData);

	/** 读取读档点数据 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	const FCSCheckpointData& GetCheckpoint() const { return CheckpointData; }

	/** 是否已经存过读档点（没存过就无法复活） */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool HasCheckpoint() const { return CheckpointData.IsValid(); }

	// ---------- 关卡切换 ----------

	/**
	 * 淡出 -> 切关卡 -> 淡入
	 *
	 * 由关卡出口光圈调用。淡出是全屏黑色遮罩，
	 * 避免切换瞬间直接看到世界重建。
	 *
	 * @param LevelName   目标关卡，如 "Dark_Castle/Maps/level"
	 * @param FadeOutTime 淡出耗时（秒）
	 * @param HoldTime    全黑保持时长（秒）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void TravelToLevelWithFade(const FString& LevelName, float FadeOutTime = 0.6f, float HoldTime = 0.2f);

protected:
	virtual void Init() override;

	/** 淡出结束后真正执行切关卡 */
	void HandleTravelReady();

	/** 玩家状态 */
	UPROPERTY()
	FCSSavedPlayerState SavedPlayerState;

	/** 读档点数据 */
	UPROPERTY()
	FCSCheckpointData CheckpointData;

	/** 待切换的目标关卡 */
	FString PendingLevelName;

	/** 淡出完成的定时器 */
	FTimerHandle TravelTimerHandle;

	/** 是否正在转场 */
	bool bTravelling = false;
};
