// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_CheckpointManager.generated.h"

class ACS_EnemyCharacter;

/**
 * 死亡与复活管理器
 *
 * 职责：
 *   1. 监听玩家死亡（血量归零）或掉出地图，触发"黑屏 -> 复活"流程
 *   2. 按 GameInstance 里记录的读档点，把玩家放回去并恢复血量/方块
 *   3. 复位"最后进入的那个读档点"所配的敌人（回到存档瞬间的位置与血量）
 *
 * 敌人名单不在这里配：
 *   每个读档点各有自己的敌人名单（见 ACS_Checkpoint::EnemiesToReset），
 *   玩家最后进哪个读档点，复活时就按那个点的名单和快照还原。
 *   本类只负责流程，不持有具体敌人配置。
 *
 * 摆放方式：
 *   每张关卡里放一个即可，不需要额外配参数。
 */
UCLASS()
class CUBE_SKILL_API ACS_CheckpointManager : public AActor
{
	GENERATED_BODY()

public:
	ACS_CheckpointManager();

	/** 让玩家回到读档点（暴露给蓝图：可以做个调试按键手动触发） */
	UFUNCTION(BlueprintCallable, Category = "CS|Respawn")
	void RespawnPlayerNow();

	/** 当前是否在死亡处理中 */
	UFUNCTION(BlueprintPure, Category = "CS|Respawn")
	bool IsRespawning() const { return bRespawning; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 玩家血量归零 */
	UFUNCTION()
	void HandlePlayerDeath(AActor* DamageCauser);

	/** 掉出地图检测 */
	void CheckVoidFall();

	/** 开始死亡流程（黑屏 -> 复位 -> 恢复） */
	void StartRespawnSequence();

	/** 黑屏完全变黑后执行真正的复位 */
	void ExecuteRespawn();

	/** 把指定敌人复位到初始位置与满血 */
	void ResetEnemies();

	/**
	 * 复位场景里的刷怪盒
	 *
	 * 规则：打过这个盒子刷出来的怪 -> 盒子永久失效；
	 *       还没打过 -> 盒子重新武装，玩家再进去会重新刷。
	 *       规则本身在 ACS_EnemyTriggerBox::ResetForRespawn 里，这里只负责挨个通知。
	 */
	void ResetTriggerBoxes();

	/** 绑定玩家血量组件 */
	void BindPlayer();

	/**
	 * 关卡加载时记录所有敌人的初始位置与朝向
	 *
	 * 在关卡刚起来、AI 还没开始追人时采一次，
	 * 之后复活就按这份数据还原，不依赖存档点踩到的时机。
	 */
	void CaptureLevelEnemyStates();

	/**
	 * 如果这次进关卡是"死亡重载"来的，把玩家放回读档点
	 *
	 * 重载关卡后玩家会从 PlayerStart 出生，
	 * 但我们要让他出现在读档点，所以这里再搬一次位置。
	 */
	void RestorePlayerIfRespawning();

	/**
	 * 监听场景里所有敌人的死亡事件
	 *
	 * 敌人死了要记一笔"永久击杀"，这样玩家之后自己送命时，
	 * 重建流程会跳过已击杀的敌人（魂类规则：BOSS 死了不再回来）。
	 */
	void BindEnemyDeathEvents();

	// ---------- 配置 ----------

	/** 黑屏持续时间（秒），要 >= 0.3 才有明显的过渡感 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|FX", meta = (ClampMin = "0.1", Units = "s"))
	float FadeOutDuration = 0.8f;

	/** 全黑保持时长（秒），给世界一点时间"缓过来" */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|FX", meta = (ClampMin = "0.0", Units = "s"))
	float BlackScreenHold = 0.3f;

	/** 淡入时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|FX", meta = (ClampMin = "0.1", Units = "s"))
	float FadeInDuration = 0.8f;

	/** 掉到这个高度以下算掉出地图（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn", meta = (Units = "cm"))
	float VoidKillHeight = -20000.f;

	/** 是否启用掉出地图判定 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn")
	bool bEnableVoidCheck = true;

	/** 复活后是否恢复读档时的方块列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn")
	bool bRestoreCubes = true;

	/** 复活时是否给短暂无敌（秒），防止刚复活又被机关打死 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn", meta = (ClampMin = "0.0", Units = "s"))
	float InvulnerableAfterRespawn = 1.f;

private:
	/** 是否正在复活流程中 */
	bool bRespawning = false;

	/** 剩余黑屏时间 */
	float RespawnTimer = 0.f;

	/** 复活流程的阶段 */
	enum class ERespawnPhase : uint8
	{
		FadeOut,    // 正在变黑
		Hold,       // 全黑等待
		FadeIn,     // 正在变亮
	};

	ERespawnPhase Phase = ERespawnPhase::FadeOut;

	/** 玩家血量组件（弱引用，玩家被销毁时自动失效） */
	TWeakObjectPtr<class UCS_HealthComponent> PlayerHealthComp;

	/** 玩家 Pawn 弱引用 */
	TWeakObjectPtr<class APawn> PlayerPawn;
};
