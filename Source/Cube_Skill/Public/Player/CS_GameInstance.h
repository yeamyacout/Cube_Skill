// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "UObject/SoftObjectPath.h"
#include "CS_GameInstance.generated.h"

class ACS_CubeProjectile;
class UCS_LoadingScreenWidget;
class UCS_CubeAbilityDataAsset;
class UAudioComponent;
class USoundBase;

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
 * 快照里的一个能力槽位
 *
 * 为什么不用单个 TObjectPtr 就完事：
 *   调试键（Ctrl+G/H/J）在没配资产时会用 UCS_CubeAbilityDataAsset::CreateDefaultAbility
 *   现场 NewObject 一个临时资产，它的 Outer 是玩家控制器。切关时控制器被销毁，
 *   这个对象随之变成垃圾、指针被 GC 置空——如果快照只存指针，
 *   玩家辛苦解锁的能力就这么"凭空消失"了（这个坑已经踩过一次）。
 *
 *   所以身份必须用"资产路径"或"能力编号"来表达，指针只当进程内的加速缓存。
 */
USTRUCT(BlueprintType)
struct FCSSavedAbilitySlot
{
	GENERATED_BODY()

	/**
	 * 稳定身份：真实能力资产的路径
	 *
	 * 编辑器里建的 DA 资产都有自己的路径，切关、GC 都不会变。
	 * 运行时临时资产没有路径，这里为空，靠 AbilityNumber 重建。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	FSoftObjectPath AssetPath;

	/**
	 * 本进程内仍然有效的引用（纯加速用）
	 *
	 * 切关后可能已被 GC 置空，恢复端必须校验 IsValid 后再用。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	TObjectPtr<UCS_CubeAbilityDataAsset> Resolved;

	/**
	 * 解锁时的能力编号（1/2/3）
	 *
	 * 兼作"这一格解锁过"的标记（0 = 未解锁）：
	 * 即使指针和路径都失效，也能靠它按内置默认能力重建出来，
	 * 保证调试流程下解锁的能力同样能跨关。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	int32 AbilityNumber = 0;

	/** 这一格是否有解锁记录（不看指针是否还有效） */
	bool IsUnlocked() const { return AbilityNumber > 0 || Resolved != nullptr || AssetPath.IsValid(); }
};

/**
 * 跨关卡保留的能力快照
 *
 * 为什么单独一个结构，而不是复用 FCSSavedPlayerState 里那个
 * TArray<TSubclassOf<ACS_CubeProjectile>>：
 *   那个字段是"方块类"时代的产物，而能力的真实状态是
 *   UCS_AbilityCollectionComponent 里的三个 UCS_CubeAbilityDataAsset 槽位
 *   （能力身份、颜色、图标、方块类全在资产里）。
 *   两套类型对不上，硬塞过去只会存进去一堆空值。
 */
USTRUCT(BlueprintType)
struct FCSSavedAbilityState
{
	GENERATED_BODY()

	/**
	 * 三个槽位，下标 = 槽位号
	 *
	 * 长度固定为 3，和 UCS_AbilityCollectionComponent 一致；
	 * 长度不一致时恢复端按 SlotCount 逐格取值，越界当空处理。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	TArray<FCSSavedAbilitySlot> Slots;

	/** 当前选中的槽位；-1 = 基础白方块 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Save")
	int32 SelectedSlotIndex = -1;

	/** 是否至少解锁过一个能力（全空说明这份快照没有恢复价值） */
	bool HasAnyAbility() const
	{
		for (const FCSSavedAbilitySlot& Slot : Slots)
		{
			if (Slot.IsUnlocked())
			{
				return true;
			}
		}
		return false;
	}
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

	/** 玩家在读档点的位置（读档点没有复活锚点时的兜底） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FVector PlayerLocation = FVector::ZeroVector;

	/** 玩家在读档点的朝向（同上，兜底用） */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FRotator PlayerRotation = FRotator::ZeroRotator;

	/**
	 * 存档时踩中的读档点 Actor 名
	 *
	 * 只存名字不存指针：复活可能发生在关卡重载之后，旧指针会失效。
	 * 复活时按名字找回读档点，读它复活锚点的实时变换——
	 * 这样策划在编辑器里挪动锚点后立刻生效，不需要重新踩一次读档点。
	 */
	UPROPERTY(BlueprintReadWrite, Category = "CS|Checkpoint")
	FName CheckpointActorName = NAME_None;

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

	/**
	 * 清空读档点
	 *
	 * 「回到主界面」按放弃存档处理，读档点必须一起清掉；
	 * 否则下次从主菜单开新游戏时，读档点还指着上一局的位置。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearCheckpoint();

	// ---------- 跨关卡保留的能力 ----------

	/**
	 * 保存能力快照（能力解锁 / 切换选中时写穿，不需要手工调用）
	 *
	 * 为什么是"随时写穿"而不是"切关前才存"：
	 *   玩家获得能力的路径有很多（击杀掉落、调试键、蓝图），
	 *   而离开关卡的路径也不只一个（出口光圈、死亡复活重载、蓝图切关）。
	 *   在能力真正变化的那一刻记下来，就不用为每条离开路径各补一次保存。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void SaveAbilityState(const FCSSavedAbilityState& InState);

	/** 读取能力快照 */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	const FCSSavedAbilityState& GetAbilityState() const { return SavedAbilityState; }

	/** 是否有可恢复的能力（全空则不需要恢复，新关卡保持三格全锁） */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool HasAbilityState() const { return SavedAbilityState.HasAnyAbility(); }

	/**
	 * 清空能力快照
	 *
	 * 只在"放弃进度"时调用（回到主界面 / 开新游戏）。
	 * 切关卡时**不能清**——那正是要保留的东西。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearAbilityState();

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

	// ---------- 显式声明的 BOSS 类 ----------

	/**
	 * 把一个敌人类显式声明为 BOSS
	 *
	 * 为什么需要它（而不是只靠"独一份"规则）：
	 *   原来 MarkEnemyKilled 只认"关卡初始快照里只出现一次"的类。
	 *   但初始快照是关卡刚加载时扫场景得到的，**运行时生成的敌人不在里面**，
	 *   于是这类敌人打死也不会被记录 —— 传送阵永远不亮、空气墙永远不解除。
	 *
	 *   这里给一个显式登记口：只要登记过，击杀就无条件记录，
	 *   不再受"独一份"规则约束，同时小怪的重刷规则完全不受影响。
	 *
	 * 调用方：ACS_StagePortal / ACS_ArenaBarrier 在 BeginPlay 里按配置登记。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void RegisterBossClass(TSubclassOf<AActor> EnemyClass);

	/** 这个类是否被显式声明为 BOSS */
	UFUNCTION(BlueprintPure, Category = "CS|GameInstance")
	bool IsDeclaredBossClass(TSubclassOf<AActor> EnemyClass) const;

	/** 清空显式声明的 BOSS 类（换关卡时清，避免上一关的配置污染下一关） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance")
	void ClearDeclaredBossClasses();

	// ---------- 加载界面 / 关卡切换 ----------

	/**
	 * 统一的关卡切换入口（所有切关都应该走这里）
	 *
	 * 流程：
	 *   1) 显示黑屏 + 进度条
	 *   2) 用 AssetRegistry 取出目标地图的全部依赖包
	 *   3) 逐个异步加载这些包，进度 = 已加载包数 / 总包数（真实进度）
	 *   4) 进度满了再 OpenLevel；此时绝大部分资源已在内存，主线程只卡很短一下
	 *
	 * 为什么不直接 OpenLevel：
	 *   OpenLevel 是同步加载，会把主线程整段冻住，UMG 的 Tick 停摆，
	 *   进度条一动不动——这正是"加载界面"最常见的失败原因。
	 *
	 * @param LevelName 关卡名，短名（L_xxx）或完整包名（/Game/Map/L_xxx）都支持
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void TravelToLevel(const FString& LevelName);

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
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void ReloadCurrentLevelForRespawn(float FadeOutTime = 0.5f);

	/** 是否是因死亡复活而重载的（新关卡里用来决定要不要把玩家放到读档点） */
	UFUNCTION(BlueprintPure, Category = "CS|Loading")
	bool ConsumePendingRespawn() { const bool bWas = bPendingRespawn; bPendingRespawn = false; return bWas; }

	/** 标记"正在为复活而重载" */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void SetPendingRespawn(bool bPending) { bPendingRespawn = bPending; }

	/**
	 * 进关卡后是否要自动弹出帮助界面（读一次就清掉）
	 *
	 * 为什么放在 GameInstance 而不是主菜单直接弹：
	 *   主菜单点完「开始游戏」马上切关，PlayerController 会被销毁重建，
	 *   只有 GameInstance 的标记能跨过这次切关活下来。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Help")
	bool ConsumePendingHelpPopup() { const bool bWas = bPendingHelpPopup; bPendingHelpPopup = false; return bWas; }
	/** 标记"进关后自动弹一次帮助"（主菜单点开始游戏时设置） */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void SetPendingHelpPopup(bool bPending) { bPendingHelpPopup = bPending; }

	/**
	 * 进关卡后是否需要从黑屏淡入（读一次就清掉）
	 *
	 * 加载开始时把相机淡到纯黑，新关卡的 PlayerController 起来后消费这个标记做淡入。
	 * 为什么不用界面背景压黑：UMG 只保证"界面上有黑色"，不保证场景一定被盖住；
	 * 相机淡出是渲染管线里的，必然全屏生效。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Loading")
	bool ConsumePendingLevelFadeIn() { const bool bWas = bPendingLevelFadeIn; bPendingLevelFadeIn = false; return bWas; }

	/** 标记"下一个关卡需要淡入"（BeginLoadingScreen 调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void SetPendingLevelFadeIn(bool bPending) { bPendingLevelFadeIn = bPending; }

	/**
	 * 是否已经通关过（用于解锁主菜单的「最终试炼」）
	 *
	 * 放在 GameInstance 上：切关、重开主菜单都能读到同一份状态；
	 * 落盘位置是 GameUserSettings.ini，重启游戏后依然记得。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Progress")
	bool IsGameCleared() const;

	/** 打完最终 BOSS、弹出胜利界面时置位（写穿到配置） */
	UFUNCTION(BlueprintCallable, Category = "CS|Progress")
	void SetGameCleared(bool bCleared);

	/**
	 * 是否已经通过地图3的出口光圈进过最终试炼
	 *
	 * 只有走过一次光圈，主菜单的「最终试炼」按钮才会出现；
	 * 同样落盘，重启后仍然显示。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Progress")
	bool IsTrialUnlocked() const;

	/** 光圈把玩家送进试炼关时置位 */
	UFUNCTION(BlueprintCallable, Category = "CS|Progress")
	void SetTrialUnlocked(bool bUnlocked);

	/**
	 * 淡出 -> 切关卡 -> 淡入
	 *
	 * 保留这个旧接口供已有蓝图调用，内部已经改成走 TravelToLevel（带加载界面）。
	 * FadeOutTime / HoldTime 两个参数现在只用于兼容，不再影响黑屏时长。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void TravelToLevelWithFade(const FString& LevelName, float FadeOutTime = 0.6f, float HoldTime = 0.2f);

	// ---------- 全局音乐管理 ----------

	/*
	 * 为什么音乐要放在 GameInstance：
	 *   跨关卡常驻，切场景时音乐能延续，不会被新关卡的 Actor 销毁打断。
	 *   如果每张地图各建一个音乐组件，就会出现"N 份音乐叠在一起响"，
	 *   进出 BOSS 房时也很难统一静音。
	 */

	/** 设置关卡的环境音乐（关卡开始时播） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void SetExplorationMusic(USoundBase* Music, float FadeInTime = 1.5f, float Volume = 1.0f);

	/** 切到 BOSS 战音乐（环境音乐淡出、战斗音乐淡入） */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void PlayBossBattleMusic(USoundBase* Music, float FadeInTime = 1.5f,
		float FadeOutTime = 2.0f, float Volume = 1.0f);

	/** BOSS 结束：战斗音乐淡出、环境音乐回来 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void StopBossBattleMusic(float FadeOutTime = 2.0f, float FadeInTime = 1.5f);

	/**
	 * 停掉所有音乐（背景 + 战斗）
	 *
	 * 回主菜单时用：音频组件挂在 GameInstance 上，跨关卡存活，
	 * 切关不会自动停止——不清的话主菜单会继续响着上一关的背景音乐。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|GameInstance|Music")
	void StopAllMusic();

protected:
	virtual void Init() override;

	/** 解绑全局委托，避免 GameInstance 销毁后仍被回调 */
	virtual void Shutdown() override;

	// ---------- 加载界面内部实现 ----------

	/** 新地图加载完成后收掉 MoviePlayer 黑屏 */
	void HandlePostLoadMap(UWorld* LoadedWorld);

	/** 创建并显示加载控件 */
	void BeginLoadingScreen();

	/** 定时器轮询：刷新进度、判断何时可以真正切关 */
	void PollLoadingProgress();

	/** 进度满了：关掉加载界面 -> 可选 MoviePlayer 黑屏兜底 -> OpenLevel */
	void CompleteLoadingAndTravel();

	/**
	 * 用 MoviePlayer 盖一层纯黑
	 *
	 * OpenLevel 之后引擎同步初始化世界（PSO 编译、Actor BeginPlay），
	 * 这段时间 UMG 已经停摆。MoviePlayer 走独立线程，能盖住这段黑屏，
	 * 避免玩家看到"卡住的加载界面"。
	 *
	 * PIE 下 MoviePlayer 未初始化，直接跳过——这是预期行为，不是错误。
	 */
	void SetupMoviePlayerBlackScreen();

	/** 收集目标地图的依赖包（排除 Script/Engine 与地图自身） */
	void CollectLevelDependencyPackages(const FString& MapPackageName, TArray<FName>& OutPackages) const;

	/** 关卡短名 / 完整包名 -> 完整包名 */
	static bool ResolveMapPackageName(const FString& LevelName, FString& OutPackageName);

	/** 玩家状态 */
	UPROPERTY()
	FCSSavedPlayerState SavedPlayerState;

	/** 读档点数据 */
	UPROPERTY()
	FCSCheckpointData CheckpointData;

	/**
	 * 跨关卡保留的能力快照
	 *
	 * 生命周期：能力变化时写入 → 切关/死亡重载后由玩家角色读走恢复 →
	 * 只有"回到主界面 / 开新游戏"才清空。
	 */
	UPROPERTY()
	FCSSavedAbilityState SavedAbilityState;

	/** 关卡初始敌人状态（关卡加载后记录一次） */
	UPROPERTY()
	TArray<FCSLevelEnemyInitState> LevelEnemyInitStates;

	/** 是否正在为死亡复活而重载关卡 */
	bool bPendingRespawn = false;

	/** 进关卡后是否自动弹出一次帮助界面（主菜单点「开始游戏」时置位） */
	bool bPendingHelpPopup = false;

	/** 新关卡起来后是否需要从黑屏淡入（加载开始时置位） */
	bool bPendingLevelFadeIn = false;

	/** 是否通关过（解锁最终试炼）；查询时懒加载，所以是可变的 */
	mutable bool bGameCleared = false;

	/** 是否已经从配置里读过通关标记（懒加载，避免每次查询都读 ini） */
	mutable bool bGameClearedLoaded = false;

	/** 是否通过光圈进过最终试炼（决定主菜单按钮显隐） */
	mutable bool bTrialUnlocked = false;

	/** 试炼解锁标记是否已经从配置读过 */
	mutable bool bTrialUnlockedLoaded = false;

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

	/**
	 * 显式声明为 BOSS 的敌人类
	 *
	 * 和 KilledEnemyClasses 的区别：
	 *   KilledEnemyClasses  = 已经死了的类（运行时结果）
	 *   DeclaredBossClasses = 被配置指定为 BOSS 的类（设计意图）
	 *
	 * 判定顺序是"先看设计意图"：声明过的类击杀即记录，
	 * 没声明过的才回落到"独一份"规则。
	 */
	UPROPERTY()
	TArray<TSubclassOf<AActor>> DeclaredBossClasses;

	/** 待切换的目标关卡（完整包名） */
	FString PendingLevelName;

	/** 轮询加载进度的定时器 */
	FTimerHandle LoadingPollTimer;

	/** 是否正在转场 */
	bool bTravelling = false;

	// ============================================================
	//  加载界面配置与运行时状态
	// ============================================================

	/** 加载界面控件类（填 WBP_LoadingScreen 生成的类） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	TSubclassOf<UCS_LoadingScreenWidget> LoadingScreenWidgetClass;

	/**
	 * 加载界面最短显示时间（秒）
	 *
	 * 热缓存下地图往往 1 秒内就加载完，没有下限的话进度条会闪一下就没，
	 * 观感很差。这个值同时用作"时间兜底进度"的爬升时长。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading", meta = (ClampMin = "0.0"))
	float MinLoadingScreenTime = 1.5f;

	/** 是否在 OpenLevel 时用 MoviePlayer 盖一层纯黑（PIE 下自动跳过） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	bool bUseMoviePlayerFallback = true;

	/**
	 * 是否预加载地图依赖包
	 *
	 * 关掉时退化成"只按时间爬进度条"，用于排查预加载引起的异常。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	bool bPreloadLevelDependencies = true;

	/** 关卡短名 -> 中文显示名（例如 L_DwarvenThrone1 -> 矮人王座） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	TMap<FString, FText> LevelDisplayNames;

	/** 当前的加载界面控件（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UCS_LoadingScreenWidget> LoadingWidget;

	/** 本次加载发起的依赖包总数 */
	int32 LoadingTotalPackages = 0;

	/** 已加载完成的依赖包数（LoadPackageAsync 回调都跑在游戏线程，不需要原子） */
	int32 LoadingLoadedPackages = 0;

	/** 本次加载开始的世界时间（秒） */
	double LoadingStartSeconds = 0.0;

	/** 上一帧显示的进度，用来保证进度条只增不减 */
	float LoadingDisplayedProgress = 0.f;

	/** 是否已经有加载失败的信号（失败也要放行，不能把玩家卡在加载界面） */
	bool bLoadingHadFailure = false;

	// ============================================================
	//  全局音乐（跨关卡常驻）
	// ============================================================

	/** 环境音乐（跨关卡保留，切关时重新挂到新世界） */
	UPROPERTY()
	TObjectPtr<UAudioComponent> ExplorationMusicComp;

	/** BOSS 战音乐 */
	UPROPERTY()
	TObjectPtr<UAudioComponent> BossBattleMusicComp;

	/** 当前环境音乐资源（BOSS 结束后要恢复它） */
	UPROPERTY()
	TObjectPtr<USoundBase> CurrentExplorationMusic;

	/** 环境音乐音量（BOSS 结束后按这个恢复） */
	float ExplorationMusicVolume = 1.0f;

	/**
	 * 创建 / 取得音乐组件
	 *
	 * 组件归属当前世界，切关后会重建，所以每次用之前都要先确认还有效。
	 */
	UAudioComponent* EnsureMusicComponent(TObjectPtr<UAudioComponent>& InOutComp,
		const TCHAR* CompName, USoundBase* Sound);
};
