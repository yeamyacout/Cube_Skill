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
 * 关卡初始敌人快照
 *
 * 在关卡刚加载完时记录一次，代表"敌人刚进关卡"的原始状态。
 * 玩家死亡复活时照着这份数据还原，就不需要销毁重建，
 * 也不会因为某个状态没清干净而出现"打不死 / 不动"之类的残留问题。
 */
USTRUCT(BlueprintType)
struct FCSLevelEnemyInitState
{
	GENERATED_BODY()

	/** 敌人的类（用于找回原对象或重建） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	TSubclassOf<AActor> EnemyClass;

	/** 敌人在关卡里摆放的位置 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FVector Location = FVector::ZeroVector;

	/** 敌人在关卡里摆放的朝向 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FRotator Rotation = FRotator::ZeroRotator;

	/** 对应的关卡 Actor 路径（用来定位原对象） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FSoftObjectPath EnemyPath;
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

	/**
	 * 敌人的类（用于"销毁后重生"）
	 *
	 * 光复位位置和血量解决不了所有残留状态（击退、GAS、减速等）。
	 * 最彻底的做法是把旧 Actor 销毁、按这个类重新生成一个，
	 * 得到的就是关卡刚加载时的干净对象。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	TSubclassOf<AActor> EnemyClass;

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

	// ---------- 关卡初始敌人状态 ----------

	/**
	 * 记录关卡刚加载时所有敌人的初始位置与朝向
	 *
	 * 只在关卡初始化时调用一次。玩家死亡复活时用这份数据还原，
	 * 比"存档点现采"更稳定——存档点可能在敌人已经被打散之后才被踩到。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void CaptureLevelEnemyInitStates(const TArray<FCSLevelEnemyInitState>& InStates);

	/** 读取关卡初始敌人状态 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	const TArray<FCSLevelEnemyInitState>& GetLevelEnemyInitStates() const
	{
		return LevelEnemyInitStates;
	}

	/** 是否已经记录过（新关卡加载后需要重新记录） */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool HasLevelEnemyInitStates() const { return LevelEnemyInitStates.Num() > 0; }

	/** 清空关卡初始状态（换关卡时调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearLevelEnemyInitStates();

	// ---------- 已击杀的 BOSS ----------

	/**
	 * 记录一个已被永久击杀的 BOSS（死亡后不再复活）
	 *
	 * 魂类规则：BOSS 死了就是死了，玩家自己送命也不会让它刷回来。
	 * 小怪不算——它们每次死亡都应该重刷。
	 *
	 * 这里会自己判断：只有"关卡初始快照里只出现一次"的类才算 BOSS，
	 * 连续出现多个的同类型敌人（小怪）不记录。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void MarkEnemyKilled(TSubclassOf<AActor> EnemyClass);

	/** 这个类是否已经被永久击杀过 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool IsEnemyKilled(TSubclassOf<AActor> EnemyClass) const;

	/** 清空击杀记录（换关卡时调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearKilledEnemies();

	// ---------- 关卡切换 ----------

	/**
	 * 重载当前关卡（死亡复活用）
	 *
	 * 为什么不逐项修补敌人状态而是重载整关：
	 *   敌人身上会残留击退、GAS、减速、碰撞等一堆状态，逐个清极容易漏。
	 *   重载关卡等同于"重新进关"，所有 Actor 都是全新的，
	 *   彻底不会出现"复活后打不死 / 不动"这类问题。
	 *
	 * GameInstance 不会因 OpenLevel 销毁，所以读档点数据能保留下来，
	 * 新关卡起来后由 CheckpointManager 把玩家放到读档点。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ReloadCurrentLevelForRespawn(float FadeOutTime = 0.5f);

	/** 是否是因死亡复活而重载的（新关卡里用来决定要不要把玩家放到读档点） */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool ConsumePendingRespawn() { const bool bWas = bPendingRespawn; bPendingRespawn = false; return bWas; }

	/** 标记"正在为复活而重载" */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void SetPendingRespawn(bool bPending) { bPendingRespawn = bPending; }

	/** 淡出 -> 切关卡 -> 淡入 */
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

	/** 关卡初始敌人状态（关卡加载后记录一次） */
	UPROPERTY()
	TArray<FCSLevelEnemyInitState> LevelEnemyInitStates;

	/** 是否正在为死亡复活而重载关卡 */
	bool bPendingRespawn = false;

	/** 已被永久击杀的敌人类（死亡复活时不再刷新） */
	UPROPERTY()
	TArray<TSubclassOf<AActor>> KilledEnemyClasses;

	/**
	 * 关卡初始时每个类出现了几次
	 *
	 * 只出现一次 = BOSS，多个 = 小怪。
	 * 用来判断某个类被击杀后要不要永久记住。
	 */
	UPROPERTY()
	TMap<TSubclassOf<AActor>, int32> LevelEnemyClassCounts;

	/** 待切换的目标关卡 */
	FString PendingLevelName;

	/** 淡出完成的定时器 */
	FTimerHandle TravelTimerHandle;

	/** 是否正在转场 */
	bool bTravelling = false;

	// ---------- 全局音乐管理 ----------

public:
	/**
	 * 设置关卡的环境音乐（关卡开始时播）
	 *
	 * 由 BP_ArenaBarrier 或关卡自身的触发器调用；
	 * 放在 GameInstance 是因为它跨关卡常驻，切场景时音乐能延续，
	 * 不会被新关卡的 Actor 销毁打断。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void SetExplorationMusic(class USoundBase* Music, float FadeInTime = 1.5f, float Volume = 1.0f);

	/** 切到 BOSS 战音乐（环境音乐淡出、战斗音乐淡入） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void PlayBossBattleMusic(class USoundBase* Music, float FadeInTime = 1.5f,
		float FadeOutTime = 2.0f, float Volume = 1.0f);

	/** BOSS 结束：战斗音乐淡出、环境音乐回来 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void StopBossBattleMusic(float FadeOutTime = 2.0f, float FadeInTime = 1.5f);

protected:
	/** 环境音乐（跨关卡保留，切关时重新挂到新世界） */
	UPROPERTY()
	TObjectPtr<class UAudioComponent> ExplorationMusicComp;

	/** BOSS 战音乐 */
	UPROPERTY()
	TObjectPtr<class UAudioComponent> BossBattleMusicComp;

	/** 当前环境音乐资源（BOSS 结束后要恢复它） */
	UPROPERTY()
	TObjectPtr<class USoundBase> CurrentExplorationMusic;

	/** 环境音乐音量 */
	float ExplorationMusicVolume = 1.0f;

	/** 创建/取得音乐组件（组件归属这个世界，切关后会重建） */
	class UAudioComponent* EnsureMusicComponent(TObjectPtr<class UAudioComponent>& InOutComp,
		const TCHAR* CompName, class USoundBase* Sound);
};
