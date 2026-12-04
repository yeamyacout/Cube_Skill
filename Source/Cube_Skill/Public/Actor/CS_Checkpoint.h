// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_Checkpoint.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;

/**
 * 读档点
 *
 * 玩家走进来就自动存档：记录当前位置与血量到 GameInstance。
 * 之后玩家死亡（血量归零或掉出地图），由 ACS_CheckpointManager 把他放回这里。
 *
 * 为什么用盒子而不是球：
 *   读档点通常是一条通道或一块区域，长方体更贴合地形，也方便对准门口/台阶。
 *
 * 视觉：
 *   默认用引擎圆环指示位置，激活后变色并发光，方便玩家看出"这里能存档"。
 */
UCLASS()
class CUBE_SKILL_API ACS_Checkpoint : public AActor
{
	GENERATED_BODY()

public:
	ACS_Checkpoint();

	/** 是否已激活（玩家已经存过档） */
	UFUNCTION(BlueprintPure, Category = "CS|Checkpoint")
	bool IsActivated() const { return bActivated; }

	/** 手动激活存档（不改玩家位置，只写入 GameInstance） */
	UFUNCTION(BlueprintCallable, Category = "CS|Checkpoint")
	void ActivateFromPlayer(AActor* PlayerActor);

protected:
	virtual void BeginPlay() override;

	/** 玩家进入触发区 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/** 切换激活后的视觉表现 */
	void ApplyActivatedVisuals();

	// ---------- 组件 ----------

	/** 触发区（根） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 视觉指示（圆环） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint")
	TObjectPtr<UStaticMeshComponent> IndicatorMesh;

	/** 可选特效 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint")
	TObjectPtr<UNiagaraComponent> CheckpointFXComp;

	// ---------- 配置 ----------

	/** 触发区半尺寸（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|Shape", meta = (ClampMin = "10.0", Units = "cm"))
	FVector TriggerExtent = FVector(150.f, 150.f, 100.f);

	/** 可选特效资源（留空则只有圆环） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|FX")
	TObjectPtr<UNiagaraSystem> CheckpointFX;

	/** 未激活时的颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|FX")
	FLinearColor InactiveColor = FLinearColor(0.6f, 0.6f, 0.6f, 1.f);

	/** 激活后的颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|FX")
	FLinearColor ActiveColor = FLinearColor(0.2f, 1.f, 0.5f, 1.f);

	/** 是否在玩家离开后也保持激活外观（true = 存过一次就一直亮着） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|FX")
	bool bKeepActiveVisual = true;

	/** 每次进入是否都要重新存档（false = 只存第一次） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint")
	bool bResaveEveryEntry = false;

	/**
	 * 这个读档点要复活的敌人
	 *
	 * 每个读档点可以配不同的名单：玩家死亡后只复位"最后进入的那个读档点"
	 * 列在这里的敌人，并且恢复到存档瞬间的位置与血量。
	 *
	 * 在关卡里把敌人拖进来即可。留空表示这个点不复位任何敌人。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|Checkpoint")
	TArray<TObjectPtr<class ACS_EnemyCharacter>> EnemiesToReset;

private:
	/** 是否已激活过 */
	bool bActivated = false;
};
