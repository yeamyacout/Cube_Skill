// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_UITriggerBox.generated.h"

class UBoxComponent;
class UUserWidget;

/**
 * UI 触发盒
 *
 * 玩家走进来弹出界面，走出去自动关掉。不改游戏状态、不暂停。
 *
 * 为什么要单独做一个类而不是复用 CS_AbilityPickup：
 *   拾取物是"一次性、碰到就消失、给能力"，这里是"常驻、进出双向、只显示界面"。
 *   两者的生命周期和碰撞语义完全不同，凑在一起只会让两边都变复杂。
 *
 * 碰撞和 CS_EnemyTriggerBox 保持同一套：
 *   QueryOnly + 全通道 Ignore + 只放开 Pawn 的 Overlap。
 */
UCLASS()
class CUBE_SKILL_API ACS_UITriggerBox : public AActor
{
	GENERATED_BODY()

public:
	ACS_UITriggerBox();

	/** 手动显示（蓝图可用，例如剧情事件不需要玩家走进来） */
	UFUNCTION(BlueprintCallable, Category = "CS|UITriggerBox")
	void ShowUI();

	/** 手动关闭 */
	UFUNCTION(BlueprintCallable, Category = "CS|UITriggerBox")
	void HideUI();

	/** 界面是否正显示 */
	UFUNCTION(BlueprintPure, Category = "CS|UITriggerBox")
	bool IsUIShown() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 玩家进入 / 离开 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	/** 触发区（根） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|UITriggerBox")
	TObjectPtr<UBoxComponent> TriggerBox;

	// ---------- 配置 ----------

	/** 要显示的界面类（填一个 WBP） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Setup")
	TSubclassOf<UUserWidget> UIToShow;

	/**
	 * 标题（界面是 CS_SimpleTipWidget 或其子类时生效）
	 *
	 * 让同一个 WBP 复用到多个触发盒：文案写在触发盒上，各写各的，
	 * 不用为每句提示都复制一个蓝图。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Setup")
	FText TipTitle;

	/** 正文（界面是 CS_SimpleTipWidget 或其子类时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Setup",
		meta = (MultiLine = true))
	FText TipBody;

	/** 触发区半尺寸（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Shape",
		meta = (ClampMin = "10.0", Units = "cm"))
	FVector TriggerExtent = FVector(200.f, 200.f, 150.f);

	/**
	 * 进入后延迟多久弹界面（秒）
	 *
	 * 给 0.2~0.3 一点缓冲，玩家跑过边界时不至于闪一下就消失。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Setup",
		meta = (ClampMin = "0.0", Units = "s"))
	float ShowDelay = 0.f;

	/** 在视口里画出触发区，对位置用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|UITriggerBox|Debug")
	bool bShowDebugShape = true;

private:
	/** 当前显示的界面实例（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UUserWidget> ActiveUI;

	/** 进入计数的玩家数：多人同时站在里面时，最后一个离开才关 */
	int32 PlayerInsideCount = 0;

	/** 延迟弹出的定时器 */
	FTimerHandle ShowTimerHandle;

	/** 这个 Actor 是否只对本地玩家生效 */
	bool IsLocalPlayer(AActor* OtherActor) const;
};
