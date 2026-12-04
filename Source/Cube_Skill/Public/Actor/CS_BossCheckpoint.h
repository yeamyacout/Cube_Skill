// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_BossCheckpoint.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class ACS_EnemyCharacter;

/**
 * Boss 房存档点
 *
 * 放在 Boss 房【门外】。玩家走进去就记录：
 *   · 复活位置（就是这块区域）
 *   · 玩家血量与已解锁方块
 *   · 这场 Boss（死亡后要满血复位）
 *
 * 和 ACS_ArenaBarrier 的分工：
 *   · 本类只负责"存档 / 复活点在哪"
 *   · 空气墙由 ACS_ArenaBarrier 单独摆放和触发
 *   两者互相不引用，位置都由你在关卡里决定，不会互相卡住。
 */
UCLASS()
class CUBE_SKILL_API ACS_BossCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	ACS_BossCheckpoint();

	/** 是否已激活过 */
	UFUNCTION(BlueprintPure, Category = "CS|BossCheckpoint")
	bool IsActivated() const { return bActivated; }

	/** 手动存档（玩家站在这里时用） */
	UFUNCTION(BlueprintCallable, Category = "CS|BossCheckpoint")
	void SaveCheckpoint(AActor* PlayerActor);

protected:
	virtual void BeginPlay() override;

	/** 玩家进入 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/** 切换激活后的外观 */
	void ApplyActivatedVisuals();

	// ---------- 组件 ----------

	/** 触发区（根）：玩家走进这块区域即存档 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|BossCheckpoint")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 地面上的视觉圆环 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|BossCheckpoint")
	TObjectPtr<UStaticMeshComponent> IndicatorMesh;

	// ---------- 配置 ----------

	/** 触发区半尺寸（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|Shape", meta = (Units = "cm"))
	FVector TriggerExtent = FVector(150.f, 150.f, 100.f);

	/**
	 * 本场的 Boss
	 *
	 * 玩家死亡时它会被满血复位到出生点。
	 * 留空则不重置任何敌人。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|BossCheckpoint|Setup")
	TObjectPtr<ACS_EnemyCharacter> BossActor;

	/** 是否每次进入都重新存档（false = 只存第一次，适合 Boss 房） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint")
	bool bResaveEveryEntry = false;

	/** 未激活颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX")
	FLinearColor InactiveColor = FLinearColor(0.4f, 0.4f, 0.9f, 1.f);

	/** 激活后颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX")
	FLinearColor ActiveColor = FLinearColor(0.2f, 1.f, 0.6f, 1.f);

private:
	/** 是否已激活 */
	bool bActivated = false;
};
