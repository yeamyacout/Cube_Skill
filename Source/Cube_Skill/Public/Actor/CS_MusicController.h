// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_MusicController.generated.h"

class USoundBase;
class ACS_BossCheckpoint;
class ACS_EnemyCharacter;

/**
 * 音乐控制器
 *
 * 关卡里放一个就行，负责整关的背景音乐与 Boss 战斗音乐切换。
 *
 * 为什么单独做成 Actor，而不是挂在空气墙上：
 * 空气墙是"战斗区域"的组件，随时可能被替换或删除，
 * 音乐却应该贯穿整关。两者绑在一起，改关卡就会把音乐弄丢。
 *
 * 触发规则：
 *   1. 关卡开始 → 播背景音乐
 *   2. 玩家踩进 Boss 存档点 → 切战斗音乐
 *   3. 该存档点关联的 Boss 全部死亡 → 战斗音乐停，背景音乐回来
 */
UCLASS()
class CUBE_SKILL_API ACS_MusicController : public AActor
{
	GENERATED_BODY()

public:
	ACS_MusicController();

	/** 立即开始播放背景音乐（外部也可手动调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|Music")
	void PlayBackgroundMusic();

	/** 切到 Boss 战斗音乐 */
	UFUNCTION(BlueprintCallable, Category = "CS|Music")
	void PlayBattleMusic();

	/** 结束战斗音乐，回到背景音乐 */
	UFUNCTION(BlueprintCallable, Category = "CS|Music")
	void EndBattleMusic();

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ---------- 音乐资源 ----------

	/** 背景音乐（关卡一开始就播） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music")
	TObjectPtr<USoundBase> BackgroundMusic;

	/** Boss 战斗音乐（踩存档点时切换） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music")
	TObjectPtr<USoundBase> BattleMusic;

	/** 背景音乐音量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float BackgroundMusicVolume = 1.f;

	/** 战斗音乐音量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float BattleMusicVolume = 1.f;

	// ---------- 战斗触发 ----------

	/**
	 * 要监听哪些 Boss 存档点
	 *
	 * 留空则自动扫描关卡里所有 ACS_BossCheckpoint。
	 * 一关有多个 Boss 房时，踩到任意一个都会开始战斗音乐，
	 * 该房间的 Boss 全部死亡后才恢复背景音乐。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music|Battle")
	TArray<TObjectPtr<ACS_BossCheckpoint>> WatchedCheckpoints;

	/**
	 * 要监听哪些刷怪盒
	 *
	 * Boss 由刷怪盒动态生成时用这个：存档点的 BossesToActivate 拖不进去，
	 * 但刷怪盒是关卡里摆好的实体，可以直接拖。
	 * 这些盒子里的敌人都被打死后，战斗音乐结束。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music|Battle")
	TArray<TObjectPtr<class ACS_EnemyTriggerBox>> WatchedSpawnBoxes;

	/** 是否在关卡开始时自动播放背景音乐 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Music")
	bool bAutoPlayOnBeginPlay = true;

private:
	/** 当前是否处于战斗音乐状态 */
	bool bInBattle = false;

	/** 已经触发过战斗的存档点（避免重复触发） */
	UPROPERTY()
	TArray<TObjectPtr<ACS_BossCheckpoint>> TriggeredCheckpoints;

	/** 当前正在打的是哪个房间的存档点 */
	UPROPERTY()
	TObjectPtr<ACS_BossCheckpoint> ActiveCheckpoint;

	/**
	 * 本场战斗要盯的刷怪盒
	 *
	 * 一关多个 Boss 房时，每个存档点只盯自己房间的刷怪盒——
	 * 打完 A 房就恢复背景音乐，而不是等 B、C 也打完。
	 */
	UPROPERTY()
	TArray<TObjectPtr<class ACS_EnemyTriggerBox>> CurrentBattleBoxes;

	/** 按存档点算出本场要盯的刷怪盒（按 Boss 类匹配） */
	void ResolveBattleBoxesForCheckpoint(ACS_BossCheckpoint* Checkpoint);

	/** 刷新监听列表：没手动配就自动找场景里的 Boss 存档点 */
	void RefreshWatchedCheckpoints();

	/** 检查是否有 Boss 存档点被玩家踩到 */
	void CheckCheckpointTriggers();

	/** 判断某个存档点关联的 Boss 是否已全部死亡 */
	bool AreBossesOfCheckpointAllDead(ACS_BossCheckpoint* Checkpoint) const;
};
