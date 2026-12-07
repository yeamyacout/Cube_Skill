// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_ArenaBarrier.generated.h"

class UBoxComponent;
class UAudioComponent;
class USoundBase;
class ACS_EnemyCharacter;

/**
 * Boss 房空气墙
 *
 * 放在 Boss 房【门内】。玩家走进触发区就在身后升起一道看不见的墙，
 * Boss 被打死后墙消失。
 *
 * 为什么要和存档点分开：
 *   存档点要摆在门外、墙要摆在门内，两个位置不同。
 *   合成一个 Actor 时要靠偏移量算位置，一旦朝向摆反就会把玩家卡在门外进不来。
 *   拆开后各摆各的，位置一眼可见，不会互相干扰。
 *
 * 触发区的摆法：
 *   让触发区盖住门口内侧。玩家穿过去之后墙才在身后生成，
 *   所以不会出现"墙挡在自己前面进不去"的情况。
 */
UCLASS()
class CUBE_SKILL_API ACS_ArenaBarrier : public AActor
{
	GENERATED_BODY()

public:
	ACS_ArenaBarrier();

	/** 升起空气墙 */
	UFUNCTION(BlueprintCallable, Category = "CS|ArenaBarrier")
	void RaiseBarrier();

	/** 落下空气墙 */
	UFUNCTION(BlueprintCallable, Category = "CS|ArenaBarrier")
	void LowerBarrier();

	/**
	 * 玩家死亡复活时把墙复位（只落墙，不碰音乐）
	 *
	 * 和 LowerBarrier 的区别：LowerBarrier 表示"这一场打完了"，
	 * 会连 BOSS 音乐一起停掉；复活只是让玩家回到门外重新走进来，
	 * 战斗还在继续，音乐必须延续，所以单独开一个入口。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|ArenaBarrier")
	void ResetBarrierForRespawn();

	/** 墙是否升起中 */
	UFUNCTION(BlueprintPure, Category = "CS|ArenaBarrier")
	bool IsBarrierUp() const { return bBarrierUp; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 玩家进入触发区（只记录，不升墙） */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/**
	 * 玩家离开触发区 —— 真正的升墙时机
	 *
	 * 为什么要等"离开"而不是"进入"：
	 *   进入时无法判断玩家是往房间走还是在门口探个头就退。
	 *   等到离开时再看他在墙的哪一侧，就知道他是不是真的进屋了。
	 */
	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	/** 判断某个位置是否在空气墙的"房间内侧" */
	bool IsInsideRoom(const FVector& WorldLocation) const;

	/** 按当前状态开关碰撞 */
	void RefreshBarrier();

	// ---------- 组件 ----------

	/** 触发区（根）：玩家走进来就升起墙 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|ArenaBarrier")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 空气墙：完全不可见，只做阻挡 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|ArenaBarrier")
	TObjectPtr<UBoxComponent> BarrierWall;

	/** BOSS 音乐组件（常驻播放，靠音量切换） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|ArenaBarrier|Music")
	TObjectPtr<class UAudioComponent> BossMusicComp;

	/** 环境音乐组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|ArenaBarrier|Music")
	TObjectPtr<class UAudioComponent> ExplorationMusicComp;

	// ---------- 配置 ----------

	/** 触发区半尺寸（cm）：建议盖住整个门口内侧 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Shape", meta = (Units = "cm"))
	FVector TriggerExtent = FVector(200.f, 200.f, 150.f);

	/**
	 * 这道墙守的是哪些 Boss
	 *
	 * 一关有多个 Boss 房时，每个房间的空气墙只填本房间的 Boss：
	 *   · 关卡开始时这些 Boss 进入待命（站着不动）
	 *   · 它们全部被击杀后，墙自动解除
	 * 留空则这道墙不关联任何 Boss（不会自动解除）。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|ArenaBarrier|Setup")
	TArray<TObjectPtr<ACS_EnemyCharacter>> BossesToManage;

	/**
	 * 本房间的刷怪盒（Boss 由刷怪盒动态生成时用这个）
	 *
	 * 为什么需要它：刷怪盒踩点生成的 Boss 在编辑器里不存在那个实例，
	 * BossesToManage 没法拖进去。改成拖"刷怪盒"——盒子本身是关卡里摆好的，
	 * 墙直接问盒子"你生成的敌人死了没"即可。
	 *
	 * 和 BossesToManage 可以只填一个，也可以都填；
	 * 都填时要求两边都满足才算战斗结束。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|ArenaBarrier|Setup")
	TArray<TObjectPtr<class ACS_EnemyTriggerBox>> BossSpawnBoxes;

	/** 空气墙半尺寸（cm）：厚度写小一点，宽度/高度对齐门洞 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Shape", meta = (Units = "cm"))
	FVector BarrierExtent = FVector(20.f, 300.f, 250.f);

	/** 空气墙相对本 Actor 的偏移：默认放在触发区后方（-X） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Shape", meta = (Units = "cm"))
	FVector BarrierOffset = FVector(-200.f, 0.f, 0.f);

	/**
	 * 是否与同关卡的其他空气墙联动
	 *
	 * 开启（默认）：任一入口被触发时，本关卡所有空气墙一起升起/落下。
	 * Boss 房有两个以上入口时必须开启——否则玩家从 A 口进来，
	 * B 口还是空的，可以直接绕到另一个口跑出房间。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Setup")
	bool bLinkWithOtherBarriers = true;

	/**
	 * 永久阻挡模式（地图边界墙用）
	 *
	 * 开启后：
	 *   · 关卡一开始墙就是升起的，堵住出口
	 *   · 不再响应玩家进出触发区，也不会因为 Boss 死亡而解除
	 *   · 不受 bLinkWithOtherBarriers 影响
	 *
	 * 用途：防止玩家跑出地图边界。和 Boss 房那种"进房锁、杀完解"的墙是两种情况。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Setup")
	bool bAlwaysBlock = false;

	/** 在视口里画出触发区（橙）与空气墙（红），调位置用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ArenaBarrier|Debug")
	bool bShowDebugShapes = true;

protected:
	/**
	 * 让关卡内所有空气墙一起动作
	 *
	 * @param bRaise true = 全部升起，false = 全部落下
	 */
	void ApplyToAllBarriers(bool bRaise);

private:
	/** 墙是否升起中 */
	bool bBarrierUp = false;

	/** Boss 是否已被击败 */
	bool bBossDefeated = false;

	// ---------- BOSS 战斗音乐 ----------

	/**
	 * 是否由空气墙自己管理战斗音乐
	 *
	 * 默认关闭：音乐统一交给 CS_MusicController 管理。
	 * 两个地方都切战斗音乐会互相覆盖——实测表现为
	 * "战斗音乐刚响起，一秒后被空气墙配的背景音乐顶掉"。
	 *
	 * 老关卡想继续用空气墙这套逻辑，把它打开即可。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music")
	bool bManageMusic = false;

	/**
	 * BOSS 战音乐（进房时淡入）
	 *
	 * 用两个 AudioComponent 交叉淡入淡出，而不是直接 Play/Stop：
	 * 魂类的做法是音乐"一直在播，只改音量"，这样切换不会有接缝。
	 * 这里两个组件常驻，靠 FadeIn/FadeOut 控制听到哪一层。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music")
	TObjectPtr<class USoundBase> BossMusic;

	/** 探索/环境音乐（BOSS 死后恢复播放） */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music")
	TObjectPtr<class USoundBase> ExplorationMusic;

	/** 淡入时长（秒） */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music", meta = (ClampMin = "0.0", Units = "s"))
	float MusicFadeInTime = 1.5f;

	/** 淡出时长（秒） */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music", meta = (ClampMin = "0.0", Units = "s"))
	float MusicFadeOutTime = 2.0f;

	/** BOSS 音乐音量 */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BossMusicVolume = 1.0f;

	/** 环境音乐音量 */
	UPROPERTY(EditAnywhere, Category = "CS|ArenaBarrier|Music", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ExplorationMusicVolume = 1.0f;

	/** 进入 BOSS 战时切到战斗音乐 */
	UFUNCTION(BlueprintCallable, Category = "CS|ArenaBarrier|Music")
	void PlayBossMusic();

	/** BOSS 结束后淡出战斗音乐、淡入环境音乐 */
	UFUNCTION(BlueprintCallable, Category = "CS|ArenaBarrier|Music")
	void StopBossMusic();

	// ApplyToAllBarriers 需要直接读写同类的其他实例，
	// 这里把两个状态与刷新函数对同类内部可见（C++ 的同类访问权限天然允许，
	// 声明在此仅作说明，无需 friend）。
	friend class ACS_ArenaBarrier;
};
