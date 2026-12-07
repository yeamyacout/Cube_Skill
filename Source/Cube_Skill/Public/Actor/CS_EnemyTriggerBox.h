// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_EnemyTriggerBox.generated.h"

class UBoxComponent;
class ACS_EnemyCharacter;

/**
 * 踩入即刷怪的触发盒
 *
 * 玩家（IsPlayerControlled 的 Pawn）进入触发区时，在本 Actor 位置生成一个敌人。
 * 敌人类型通过蓝图暴露的 EnemyClass 选择，一次只生成一个。
 *
 * 一次性设计：
 *   触发后立刻关闭自身碰撞，所以同一个盒子只会生效一次。
 *   想做持续刷怪点就摆多个盒子，间隔一段距离——比让一个盒子反复刷更可控，
 *   也不会出现"玩家站在盒子里被连刷"的情况。
 *
 * 生成位置为什么要抬升：
 *   角色胶囊的坐标原点在胶囊中心，直接把胶囊中心放在地面上会有一半埋进土里，
 *   下一帧 CharacterMovement 的穿透修正会把整只怪顶出地面（表现为瞬移）。
 *   所以默认按胶囊半高把生成点抬起来，让胶囊底刚好贴住地面。
 */
UCLASS()
class CUBE_SKILL_API ACS_EnemyTriggerBox : public AActor
{
	GENERATED_BODY()

public:
	ACS_EnemyTriggerBox();

	/**
	 * 手动触发一次生成
	 *
	 * 触发盒走玩家重叠，这个接口给蓝图用（例如剧情事件、Boss 阶段切换时也刷一只）。
	 * 已经触发过就返回 false，不会重复生成。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|EnemyTrigger")
	bool TriggerSpawn();

	/** 是否已经触发过（一次性，触发过就不会再生成） */
	UFUNCTION(BlueprintPure, Category = "CS|EnemyTrigger")
	bool HasTriggered() const { return bTriggered; }

	/** 已经生成的敌人；还没生成或已被销毁时为空 */
	UFUNCTION(BlueprintPure, Category = "CS|EnemyTrigger")
	ACS_EnemyCharacter* GetSpawnedEnemy() const { return SpawnedEnemy; }

	/**
	 * 这个盒子配置要刷的敌人类
	 *
	 * 玩家死亡时按它清场：凡是这个类的敌人都算这个盒子的怪，全部销毁。
	 * 没配置时返回 nullptr。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|EnemyTrigger")
	UClass* GetEnemyClass() const { return EnemyClass.Get(); }

	/**
	 * 敌人被外部（复活管理器）销毁后调用，清掉本盒对它的引用
	 *
	 * 不清会留下一个已销毁的野指针：虽然 IsValid 能挡住直接使用，
	 * 但死亡委托还挂在旧对象上，重置时容易踩到失效回调。
	 * bTriggered 不动 —— 复位成"可再次触发"由 ResetForRespawn 负责。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|EnemyTrigger")
	void ForgetSpawnedEnemy();

	/** 生成的敌人是否已被击败（击败后本盒永久失效） */
	UFUNCTION(BlueprintPure, Category = "CS|EnemyTrigger")
	bool IsEnemyDefeated() const { return bEnemyDefeated; }

	/**
	 * 玩家复活时调用：按"是否已击败"决定本盒的后续命运
	 *
	 *   - 从没触发过      -> 什么都不做
	 *   - 已击败          -> 永久失效，保持关闭
	 *   - 没击败          -> 清掉旧怪，复位成"可再次触发"
	 *
	 * 判定依据是死亡瞬间记下的 bEnemyDefeated，不是"敌人还在不在"：
	 *   UCS_HealthComponent 死亡后不销毁 Actor（尸体还在），
	 *   而复活流程又会无条件销毁所有敌人，两件事都不能当击败用。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|EnemyTrigger")
	void ResetForRespawn();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 玩家进入触发区 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/** 本盒生成的敌人死亡 */
	UFUNCTION()
	void HandleSpawnedEnemyDeath(AActor* DamageCauser);

	/** 真正执行生成（SpawnDelay 结束时由计时器调用） */
	void SpawnEnemyNow();

	/** 把死亡监听从当前敌人身上摘掉 */
	void UnbindEnemyDeath();

	/** 算出生成点：本 Actor 位置 + 偏移 + 胶囊半高修正 */
	FVector ResolveSpawnLocation() const;

	/** 生成后补一次 AI 接管 */
	void EnsureEnemyAI(ACS_EnemyCharacter* Enemy);

	// ---------- 组件 ----------

	/** 触发区（根）：按 ECC_Pawn 做 Overlap，不阻挡任何东西 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|EnemyTrigger")
	TObjectPtr<UBoxComponent> TriggerBox;

	// ---------- 配置 ----------

	/**
	 * 要生成的敌人（蓝图可选）
	 *
	 * 用 TSubclassOf<ACS_EnemyCharacter> 而不是裸 AActor：编辑器里的类选择器
	 * 只会列出敌人及其子类，选错类的情况从源头上就没了。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Setup")
	TSubclassOf<ACS_EnemyCharacter> EnemyClass;

	/** 触发区半尺寸（cm）。要盖住整条通路，别卡在门口一半 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Shape", meta = (ClampMin = "10.0", Units = "cm"))
	FVector TriggerExtent = FVector(150.f, 150.f, 100.f);

	/** 踩进去后延迟多久生成（秒）。0 = 立刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Setup", meta = (ClampMin = "0.0", Units = "s"))
	float SpawnDelay = 0.f;

	/**
	 * 生成点相对本 Actor 的偏移（cm）
	 *
	 * 默认零：就在盒子中心生成。想让怪出现在盒子后方或前方时改这里。
	 * 会随本 Actor 的朝向一起旋转，摆好方向后不用重新算坐标。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Setup", meta = (Units = "cm"))
	FVector SpawnLocationOffset = FVector::ZeroVector;

	/**
	 * 是否按胶囊半高把生成点抬到地面上
	 *
	 * 开启（默认）时，胶囊底部贴住 Actor 所在的平面，不会陷进地里。
	 * 如果你的触发盒本来就悬空、想让怪直接出现在盒心，就关掉。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Setup")
	bool bAlignCapsuleToGround = true;

	/** 在视口里画出触发区（未触发=橙，已触发=灰），对位置用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|EnemyTrigger|Debug")
	bool bShowDebugShape = true;

private:
	/** 是否已经触发过 */
	bool bTriggered = false;

	/**
	 * 生成的敌人是否已被击败
	 *
	 * 必须在死亡的那一刻记下来。事后查不出来：
	 *   死亡不销毁 Actor，指针一直有效；
	 *   复活时又会无条件销毁敌人，销毁也代表不了击败。
	 */
	bool bEnemyDefeated = false;

	/** 已经生成的敌人（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<ACS_EnemyCharacter> SpawnedEnemy;

	/** 延迟生成的计时器 */
	FTimerHandle SpawnTimerHandle;
};
