// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_CheckpointManager.generated.h"

class ACS_EnemyCharacter;
struct FCSCheckpointData;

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
 *   每张关卡里放一个即可，本类不需要额外配参数。
 *   复活落点不在这里配——它来自每个读档点（ACS_Checkpoint）上的复活锚点，
 *   本类只负责"按读档点名字找回那个锚点，再把玩家放过去"。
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

	/**
	 * 按名字找回读档点，读它复活锚点的实时世界变换
	 *
	 * 只按名字找、不存 Actor 指针：死亡重载关卡后旧指针全部失效。
	 * 返回 false 表示这一关里找不到同名读档点（例如换了关卡），调用方退回存档坐标。
	 */
	bool TryGetCheckpointAnchorTransform(FName CheckpointName, FTransform& OutAnchorTM) const;

	/**
	 * 结算复活落点（角色胶囊中心的世界变换）
	 *
	 * 锚点标的是"脚底"，这里要抬一个胶囊半高才是角色中心；
	 * 找不到读档点 / 旧存档没记录读档点时才退回存档瞬间记录的坐标。
	 */
	FTransform ResolveRespawnTransform(const FCSCheckpointData& Data) const;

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

	/**
	 * 按刷怪盒配置的敌人类型清场
	 *
	 * 玩家一死就调用：把场景里所有"类型等于某个刷怪盒配置类"的敌人全部销毁。
	 * 这些敌人本来就由各自的盒子负责刷，销毁后盒子会重新武装，
	 * 玩家再次进盒才会重新生成 —— 不会在复活时被读档点/兜底名单原样重建。
	 */
	void DestroyEnemiesSelectedByTriggerBoxes();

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

	// ---------- 死亡音效 ----------

	/**
	 * 玩家死亡音效
	 *
	 * 在确认死亡、进入布娃娃之前播，玩家立刻得到"我死了"的听感反馈。
	 * 留空则不播。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Audio")
	TObjectPtr<class USoundBase> DeathSound;

	/** 死亡音效音量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Audio",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DeathSoundVolume = 1.f;

	/** 播死亡音效（2D，保证一定能听到） */
	void PlayDeathSound();

	// ---------- 死亡布娃娃 ----------

	/** 是否在死亡时播放布娃娃倒地 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll")
	bool bEnableDeathRagdoll = true;

	/** 布娃娃持续时长（秒），倒够这段时间再传回存档点 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll",
		meta = (ClampMin = "0.1", Units = "s"))
	float RagdollDuration = 2.f;

	/** 布娃娃期间相机拉远做第三人称，方便看到自己倒下 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll")
	bool bSwitchToThirdPersonOnDeath = true;

	/** 死亡相机离尸体的距离（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll",
		meta = (ClampMin = "100.0", Units = "cm"))
	float DeathCameraDistance = 500.f;

	/** 死亡相机俯角（度）：45 = 从斜上方往下看 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll",
		meta = (ClampMin = "-89.0", ClampMax = "89.0"))
	float DeathCameraPitch = -45.f;

	/** 切换到死亡相机的过渡时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Respawn|Ragdoll",
		meta = (ClampMin = "0.0", Units = "s"))
	float DeathCameraBlendTime = 0.5f;

	/**
	 * 让玩家进入布娃娃状态
	 *
	 * 做法（顺序很重要，反了会报"Body is set to simulate physics but
	 * Collision Enabled is incompatible"并且完全不生效）：
	 *   1. 先确保骨骼网格的碰撞已经开启（PhysicalOnly）
	 *   2. 再开 SetSimulatePhysics
	 *   3. 最后关胶囊碰撞，让胶囊不再绊住身体
	 */
	void EnterRagdoll(APawn* Pawn);

	/** 布娃娃计时结束：恢复玩家并开始复活流程 */
	void FinishRagdollAndRespawn();

	/**
	 * 生成死亡相机并切过去
	 *
	 * 为什么不直接改玩家自己的 SpringArm：
	 * 相机臂每帧被角色/控制器逻辑覆写，改了会被顶回来；
	 * 而且复活时还原稍有偏差就永久改变玩家视角。
	 * 社区通行做法是生成一个独立的 CameraActor，
	 * 用 SetViewTargetWithBlend 切过去，复活时切回来再销毁。
	 */
	void SpawnDeathCamera(APawn* Pawn);

	/** 切回玩家相机并销毁死亡相机 */
	void DestroyDeathCamera();

private:
	/** 是否正在复活流程中 */
	bool bRespawning = false;

	/**
	 * 是否正在播死亡布娃娃
	 *
	 * 单独一个标记的原因：布娃娃阶段 bRespawning 已经置位用于挡住重复死亡，
	 * 但 Tick 里的"死亡兜底检测"看到血量归零会抢先触发复活，
	 * 导致布娃娃刚倒下就被传送走。这里用它把兜底检测挡在布娃娃期间之外。
	 */
	bool bInDeathRagdoll = false;

	/** 死亡期间用的独立相机（复活时销毁，不碰玩家自己的相机） */
	UPROPERTY()
	TObjectPtr<class ACameraActor> DeathCamera;

	/**
	 * 布娃娃之前的骨骼网格相对变换
	 *
	 * 网格相对胶囊一般不是零（典型是 Z=-88 让脚踩在胶囊底）。
	 * 布娃娃结束后必须还原成这个值，写死成 ZeroVector 会让身体
	 * 跑到胶囊中心，视角和视觉都会错位——这是踩过的坑。
	 */
	FTransform SavedMeshRelativeTransform;

	/** 是否成功记录了网格变换 */
	bool bMeshTransformSaved = false;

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
