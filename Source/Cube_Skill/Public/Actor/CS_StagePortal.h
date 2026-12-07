// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_StagePortal.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class ACS_EnemyCharacter;

/**
 * 关卡出口光圈
 *
 * 玩法设计：
 *   击杀 BOSS 之前完全隐藏，BOSS 一死就地亮起；
 *   玩家走进光圈即切换到下一关。
 *
 * 为什么监听生命组件而不是自己数敌人：
 *   CS_HealthComponent 已经有 OnDeath 委托，且保证只广播一次；
 *   直接绑定它比每帧轮询敌人数量更准，也不会漏掉"被打死后尸体还在"的情况。
 *
 * 摆放方式：
 *   在每个关卡需要的位置放一个，然后在细节面板里指定：
 *     · BossClass   本关 BOSS 的【类】（敌人是运行时生成的时填这个）
 *     · BossActor   场景里的那个 BOSS（BOSS 是直接摆出来的时拖这个）
 *     · NextLevelName  下一关路径
 */
UCLASS()
class CUBE_SKILL_API ACS_StagePortal : public AActor
{
	GENERATED_BODY()

public:
	ACS_StagePortal();

	/** BOSS 是否已死亡（光圈是否已激活） */
	UFUNCTION(BlueprintPure, Category = "CS|Portal")
	bool IsPortalActive() const { return bPortalActive; }

	/** 手动激活光圈（BOSS 死亡外的其他触发方式可用） */
	UFUNCTION(BlueprintCallable, Category = "CS|Portal")
	void ActivatePortal();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/**
	 * 检查光圈特效是否还在播放，停了就重启
	 *
	 * 传送门特效多数是一次性爆发，播完即空。
	 * 这里在激活后每帧检查一次，实现"一直亮着"的效果。
	 */
	void MaintainPortalFX(float DeltaSeconds);

	/** 玩家进入光圈 */
	UFUNCTION()
	void HandlePlayerEnter(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/** BOSS 死亡回调 */
	UFUNCTION()
	void HandleBossDeath(AActor* DamageCauser);

	/** 自动查找场景里的 BOSS（BossActor 未指定时使用） */
	void AutoFindBoss();

	/**
	 * 每帧检查 BOSS 状态并同步光圈
	 *
	 * 改用"查击杀记录"而不是监听 BOSS 的 OnDeath：
	 * 敌人会在玩家死亡时被销毁重建，事件绑定跟着旧对象一起没了，
	 * 新 BOSS 死亡时光圈收不到通知。查记录则不受对象重建影响。
	 */
	void EnsureBossBinding();

	/** 从场景推断本关的 BOSS 类（配置的类 > 实例上拖的 > 独一份规则 > 随便找一个） */
	void RefreshBossClassFromScene();

	/**
	 * 把 BOSS 类登记到 GameInstance 的"显式 BOSS 类"名单
	 *
	 * 不登记的话，运行时生成的敌人不在关卡初始快照里，
	 * 击杀记录会被"独一份"规则挡掉，光圈永远不会激活。
	 */
	void RegisterBossClassWithGameInstance();

	/** 把光圈复位成未激活（隐藏 + 关闭触发） */
	void DeactivatePortal();

	// ---------- 组件 ----------

	/** 触发范围：玩家进入这里就切场景 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Portal")
	TObjectPtr<USphereComponent> TriggerVolume;

	/** 视觉表现（可替换成任意网格） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Portal")
	TObjectPtr<UStaticMeshComponent> PortalMesh;

	/** 光圈特效（可选） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Portal")
	TObjectPtr<UNiagaraComponent> PortalFXComp;

	// ---------- 配置 ----------

	/**
	 * 本关 BOSS 的【类】（推荐用这个）
	 *
	 * 为什么不再只靠 BossActor：
	 *   敌人如果是运行时生成的（刷怪盒、蓝图 SpawnActor），场景里根本没有实例，
	 *   BossActor 是场景引用，拖不进来。用类则完全没有这个限制：
	 *   只要这个类被击败过，光圈就会激活。
	 *
	 * 这里填的类会被登记到 GameInstance 的"显式 BOSS 类"名单，
	 * 否则运行时生成出来的敌人击杀记录会被"独一份"规则挡掉，光圈永远不亮。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal")
	TSubclassOf<ACS_EnemyCharacter> BossClass;

	/**
	 * 本关的 BOSS（场景实例，旧配置方式）
	 *
	 * 兼容已经摆好的关卡：BOSS 直接摆在场景里时，把它拖到这个字段上。
	 * 留空时 BeginPlay 会自动找场景里的敌人作为 BOSS。
	 *
	 * 注意：敌人会在玩家死亡时被整体销毁重建，
	 * 这个指针会失效，运行时靠 BossClassCache 重新找回新的实例。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|Portal")
	TObjectPtr<ACS_EnemyCharacter> BossActor;

	/**
	 * 产出 BOSS 的刷怪盒（Boss 由刷怪盒动态生成时用这个）
	 *
	 * 刷怪盒生成的 Boss 在编辑器里不存在实例，BossActor 拖不进去。
	 * 把刷怪盒拖到这里，传送点会一直等到"盒子刷出的敌人被打死"才激活。
	 *
	 * 和 BossActor 二选一即可，都填时以刷怪盒为准。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|Portal")
	TObjectPtr<class ACS_EnemyTriggerBox> BossSpawnBox;

	/**
	 * BOSS 的类（运行时缓存，用于重建后找回新实例）
	 *
	 * 敌人被销毁重建后，按这个类在场景里重新找最新的那只，
	 * 不然光圈还绑在已经销毁的对象上，第二次击杀 BOSS 不会生效。
	 */
	UPROPERTY()
	TSubclassOf<ACS_EnemyCharacter> BossClassCache;

	/**
	 * 下一关的关卡名
	 *
	 * 例如 Dark_Castle 的地图在 /Game/Dark_Castle/Maps/level，
	 * 就填 "Dark_Castle/Maps/level"（不要带 /Game/ 前缀和 .umap 后缀）。
	 * 留空表示这是最后一关，玩家进入后不做任何事。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal")
	FString NextLevelName;

	/** 触发半径（cm），玩家进入该范围即切换 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal", meta = (ClampMin = "10.0", Units = "cm"))
	float TriggerRadius = 150.f;

	/** 光圈特效资源（可选，留空则只有网格） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal")
	TObjectPtr<UNiagaraSystem> PortalFX;

	/**
	 * 光圈特效的缩放倍数
	 *
	 * 1.0 = 资产原始大小。
	 * 有些传送门特效本身做得很大/很小，用它统一调整到合适观感。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal|FX", meta = (ClampMin = "0.01"))
	float PortalFXScale = 1.f;

	/**
	 * 光圈特效是否循环播放
	 *
	 * 开启（默认）：特效播完自动重启，光圈一直亮着等玩家进入。
	 * 关闭：只播一次，播完就消失（除非特效自身已设为无限循环）。
	 *
	 * 为什么需要它：不少传送门特效是一次性爆发（Spawn Burst），
	 * 播完就空，画面上看起来"光圈只闪了一下"。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal|FX")
	bool bLoopPortalFX = true;

	/**
	 * 循环重启的间隔（秒）
	 *
	 * 仅在 bLoopPortalFX 开启时生效：特效停止后等待这么久再重启。
	 * 设得太小会连续触发重启造成闪烁，0.1~0.5 之间比较合适。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal|FX", meta = (ClampMin = "0.0", Units = "s"))
	float PortalFXRestartDelay = 0.2f;

	/** 未激活时是否隐藏（需求：完全隐藏，BOSS 死后才出现） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal")
	bool bHideWhenInactive = true;

	/** 圆圈颜色（未激活时的调试色，激活后用于发光） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Portal")
	FLinearColor ActiveColor = FLinearColor(0.2f, 0.8f, 1.f, 1.f);

private:
	/** 光圈是否已激活 */
	bool bPortalActive = false;

	/** 是否已触发过切换（防止重复） */
	bool bTravelled = false;

	/** 距上次重启特效的累计时间 */
	float FXRestartElapsed = 0.f;
};
