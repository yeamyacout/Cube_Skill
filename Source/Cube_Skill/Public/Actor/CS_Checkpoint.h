// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_Checkpoint.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UArrowComponent;

/**
 * 读档点
 *
 * 玩家走进来就自动存档：记录当前位置与血量到 GameInstance。
 * 之后玩家死亡（血量归零或掉出地图），由 ACS_CheckpointManager 把他放回这里。
 *
 * 复活落点由本 Actor 上的【复活锚点】决定（RespawnAnchor 箭头），
 * 不是"踩进触发盒那一刻"的位置——想在关卡里改落点，选中读档点拖那个箭头即可。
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

	/**
	 * 复活锚点的世界变换（脚底 + 朝向）
	 *
	 * 复活管理器按名字找到本读档点后读它，决定玩家复活后站哪、朝哪。
	 * 没有锚点组件时退回 Actor 自身的变换，保证不会传送到世界原点。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Checkpoint")
	FTransform GetRespawnTransform() const;

protected:
	virtual void BeginPlay() override;

	/** 玩家进入触发区 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/** 玩家离开触发区 */
	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	/** 玩家在范围内按下 F */
	UFUNCTION()
	void HandleHealInput();

	/** 显示/隐藏交互提示 */
	void ShowPrompt(bool bShow);

	/** 切换激活后的视觉表现 */
	void ApplyActivatedVisuals();

	// ---------- 组件 ----------

	/** 触发区（根） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 视觉指示（圆环） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint")
	TObjectPtr<UStaticMeshComponent> IndicatorMesh;

	/**
	 * 复活位置锚点
	 *
	 * 玩家死亡后复活到这个箭头的世界位置与朝向，而不是"踩进触发盒那一刻"的位置。
	 * 摆放方式：在关卡里选中读档点，拖箭头位置调落点、转箭头调朝向。
	 *
	 * 语义是【脚底】：箭头放在地面，复活后角色的脚就踩在这个点。
	 * 默认放在触发盒底面，所以直接摆在地面上就是对的。
	 * 箭头只在编辑器可见（UArrowComponent 默认 bHiddenInGame = true），不影响画面。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Checkpoint|Respawn")
	TObjectPtr<UArrowComponent> RespawnAnchor;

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

	// ---------- 交互回血 ----------

	/** 是否启用在检查点按 F 回满血 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|Interact")
	bool bEnableHealOnInteract = true;

	/** 交互提示文字 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|Interact")
	FText PromptText = FText::FromString(TEXT("按 F 恢复生命"));

	/**
	 * 交互提示控件类
	 *
	 * 留空则用内置的纯 C++ 样式（屏幕底部居中）。
	 * 想自己调位置/样式就在 UMG Designer 里做个 WBP（父类选 UserWidget 或
	 * CS_InteractPromptWidget），在这里指定它 —— 布局完全由那个蓝图决定。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|Interact")
	TSubclassOf<UUserWidget> PromptWidgetClass;

	/** 特效缩放（不影响圆环，只缩放 Niagara） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Checkpoint|FX", meta = (ClampMin = "0.01"))
	float CheckpointFXScale = 1.f;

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

	/** 当前站在范围内的玩家（离开时用来卸载提示） */
	TWeakObjectPtr<APawn> OverlappingPawn;

	/** 交互提示控件（范围内才有） */
	UPROPERTY()
	TObjectPtr<class UUserWidget> PromptWidget;

	/** F 键在 InputComponent::KeyBindings 里的下标（INDEX_NONE = 未绑定） */
	int32 HealInputHandle = INDEX_NONE;
};
