// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Blueprint/UserWidget.h"
#include "CS_HealthWidget.generated.h"

class UCS_HealthComponent;
class UCS_AbilityCollectionComponent;
class UCS_CubeAbilityDataAsset;
class ACS_PlayerCharacter;
class ACS_HealthCubePreview;

/**
 * 血量驱动
 *
 * 屏幕上不再画血条。血条是摄像机上的网格，方块是场景里的预览网格。
 * 这个控件只负责把血量百分比缓动过去，并带动这两样。
 */
UCLASS()
class CUBE_SKILL_API UCS_HealthWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	/** 控件被创建时调用（≈ Unity 的 OnEnable） */
	virtual void NativeConstruct() override;

	/** 控件被销毁时调用（≈ Unity 的 OnDisable / OnDestroy） */
	virtual void NativeDestruct() override;

	/**
	 * 血量百分比变化回调
	 *
	 * 必须标 UFUNCTION()：UE 的动态委托靠反射找函数，
	 * 签名必须和 DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam 完全一致（一个 float）。
	 * Unity 里 += 可以随便绑方法/lambda，这里不行。
	 */
	UFUNCTION()
	void HandleHealthPercentChanged(float HealthPercent);

	UFUNCTION()
	void HandleAbilitySelected(int32 SlotIndex, UCS_CubeAbilityDataAsset* Ability);

	UFUNCTION()
	void HandleCubeOrientationChanged();

private:
	/** 找到玩家身上的 HealthComponent 并订阅事件（找不到就等定时器重试） */
	void TryBindHealth();

	/** 定时器回调：角色迟迟没生成时反复尝试绑定 */
	void RetryBind();

	/** 用组件当前百分比立刻刷新一次（第一次不滚动） */
	void ForceRefresh();

	/** 退订，避免控件销毁后还挂在委托上 */
	void UnbindHealth();

	/** 设定血量目标。第一次直接到位，之后交给滚动动画。 */
	void SetTargetPercent(float Percent, bool bInstant);

	void ApplyLayout();
	void EnsureMotionTimer();
	void TickMotion();
	void SyncPreview();
	void TryLockViewAnchor();
	void BindPlayerVisuals(ACS_PlayerCharacter* Player);
	void UnbindPlayerVisuals();
	FLinearColor ResolveGlowColor() const;

	/** 满血滚到空血时，方块沿血条滚过的距离。和 CubeSize 同一套单位，滚过一个边长转 90 度。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "40.0"))
	float LineLength = 280.f;

	/** 方块边长。有视口标记时按标记的实际大小改写。滚过这么远就转 90 度。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "8.0"))
	float CubeSize = 72.f;

	/** 方块沿血线移动的速度，1 表示一秒滚完整条线 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "0.05"))
	float PercentPerSecond = 0.85f;

	/** 顺着血条滚的方向。画面上滚反了就改成 1。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine")
	float RollSign = -1.f;

	/** 画面上已经滚到的百分比 */
	float DisplayedPercent = 1.f;

	/** 血量组件给出的目标百分比 */
	float TargetPercent = 1.f;

	/** 沿血线已经滚过的角度 */
	float RollDegrees = 0.f;

	bool bHasDisplayed = false;

	/** 手上的方块晚于血量组件就绪时，重试抄网格的次数 */
	int32 PreviewBindAttempts = 0;

	FTimerHandle MotionTimer;

	UPROPERTY()
	TObjectPtr<ACS_HealthCubePreview> CubePreview;

	TWeakObjectPtr<ACS_PlayerCharacter> VisualPlayer;

	TWeakObjectPtr<UCS_AbilityCollectionComponent> VisualCollection;

	/** 缓存的组件引用，解绑时要用 */
	UPROPERTY()
	TObjectPtr<UCS_HealthComponent> CachedHealth;

	/**
	 * 绑定重试定时器
	 *
	 * 为什么不用 NativeTick？
	 *   UUserWidget 的类声明上带 meta=(DisableNativeTick)，
	 *   蓝图子类因此默认被判为"不需要原生 Tick"——NativeTick 很可能根本不会被调用。
	 *   用定时器重试才可靠。
	 */
	FTimerHandle BindRetryTimer;

	/** 打开后在 Output Log 里打印绑定过程和每次更新，排查用 */
	UPROPERTY(EditAnywhere, Category = "CS|Debug")
	bool bLogDebug = false;
};