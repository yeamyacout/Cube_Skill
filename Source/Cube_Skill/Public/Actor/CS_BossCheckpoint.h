// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_BossCheckpoint.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UNiagaraSystem;
class UNiagaraComponent;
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

	/** 玩家离开 */
	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	/** 玩家在范围内按下 F */
	UFUNCTION()
	void HandleHealInput();

	/** 显示/隐藏交互提示 */
	void ShowPrompt(bool bShow);

	/** 切换激活后的外观 */
	void ApplyActivatedVisuals();

	/** 把场景里所有待命状态的敌人的战斗放开（玩家进过存档点后调用） */
	void ActivateAllDormantBosses();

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

	/**
	 * 玩家进这个存档点时，要放开战斗的 Boss 列表
	 *
	 * 一关可以有多个 Boss 房：每个房间放一个 Boss 存档点，
	 * 各自只填自己房间里的 Boss，这样走哪个存档点就只激活哪个 Boss。
	 * 留空表示不激活任何 Boss（它们会一直待命）。
	 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "CS|BossCheckpoint|Setup")
	TArray<TObjectPtr<ACS_EnemyCharacter>> BossesToActivate;

	/** 是否每次进入都重新存档（false = 只存第一次，适合 Boss 房） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint")
	bool bResaveEveryEntry = false;

	/** 未激活颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX")
	FLinearColor InactiveColor = FLinearColor(0.4f, 0.4f, 0.9f, 1.f);

	/** 激活后颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX")
	FLinearColor ActiveColor = FLinearColor(0.2f, 1.f, 0.6f, 1.f);

	/** 可选特效（玩家在范围内时循环播放） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX")
	TObjectPtr<UNiagaraSystem> CheckpointFX;

	/** 特效缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|FX", meta = (ClampMin = "0.01"))
	float CheckpointFXScale = 1.f;

	// ---------- 交互回血 ----------

	/** 是否启用在检查点按 F 回满血 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|Interact")
	bool bEnableHealOnInteract = true;

	/** 交互提示文字 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|Interact")
	FText PromptText = FText::FromString(TEXT("按 F 恢复生命"));

	/**
	 * 交互提示控件类
	 *
	 * 留空则用内置的纯 C++ 样式（屏幕底部居中）。
	 * 想自己调位置/样式就在 UMG Designer 里做个 WBP，在这里指定它。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BossCheckpoint|Interact")
	TSubclassOf<UUserWidget> PromptWidgetClass;

public:
	/**
	 * 本存档点关联的 Boss 列表（只读）
	 *
	 * 音乐控制器等外部系统需要知道"这场战斗的 Boss 有哪些"，
	 * 才能判断什么时候该结束战斗音乐。
	 */
	const TArray<TObjectPtr<ACS_EnemyCharacter>>& GetBossesToActivate() const { return BossesToActivate; }

private:
	/** 是否已激活 */
	bool bActivated = false;

	/** 特效组件 */
	UPROPERTY()
	TObjectPtr<class UNiagaraComponent> CheckpointFXComp;

	/** 当前站在范围内的玩家 */
	TWeakObjectPtr<APawn> OverlappingPawn;

	/** 交互提示控件 */
	UPROPERTY()
	TObjectPtr<class UUserWidget> PromptWidget;

	/** F 键在 InputComponent::KeyBindings 里的下标（INDEX_NONE = 未绑定） */
	int32 HealInputHandle = INDEX_NONE;
};
