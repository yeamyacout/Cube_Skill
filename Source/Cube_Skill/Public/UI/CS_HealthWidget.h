// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Blueprint/UserWidget.h"
#include "Components/ProgressBar.h"
#include "CS_HealthWidget.generated.h"

class UProgressBar;
class UImage;
class UCS_HealthComponent;
class UCS_AbilityCollectionComponent;
class UCS_CubeAbilityDataAsset;
class ACS_PlayerCharacter;
class ACS_HealthCubePreview;
class FViewport;

/**
 * 血量线
 *
 * 进度条平时的位置、颜色和填充方向用蓝图里摆好的那条。
 * 方块滚动时，短边会拉开，铺上当前能力的一面，纹路跟转角一起走，停下后收回。
 * 掉血时方块顺着竖线往下滚，回血时往上滚。窗口大小变了才重新对齐，不每帧重算。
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

	/** 控件树是空的时候搭一条细线和末端方块 */
	void BuildDefaultLayout();

	/** 剩余血量的细线。宽度由百分比决定，进度本身保持铺满。 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> HealthBar;

	/** 末端方块。显示的是场景捕获出来的手上那块方块。 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CubeIcon;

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
	void HandleViewportResized(FViewport* Viewport, uint32 Unused);
	void UpdateRollFace(bool bHealthMoving);
	void CacheRestBarSize();
	void ApplyVerticalBar();
	bool ScreenPointToParentLocal(const FVector2D& ViewportPosition, USceneComponent* Parent, FVector& OutLocal) const;
	bool WorldToWidgetLocal(const FVector& WorldPosition, FVector2D& OutLocal) const;
	void BindPlayerVisuals(ACS_PlayerCharacter* Player);
	void UnbindPlayerVisuals();
	FLinearColor ResolveGlowColor() const;

	/** 竖条高度（像素）。满血时从上铺到下。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "40.0"))
	float LineLength = 280.f;

	/** 竖条宽度（像素）。不再收成细线。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "8.0"))
	float BarWidth = 36.f;

	/** 末端方块的边长（像素）。滚过这么远就转 90 度。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "8.0"))
	float CubeSize = 72.f;

	/** 竖线左上角。满血方块在这里，空血在正下方 LineLength 处。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine")
	FVector2D LineMargin = FVector2D(48.f, 80.f);

	/** 方块沿血线移动的速度，1 表示一秒滚完整条线 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine", meta = (ClampMin = "0.05"))
	float PercentPerSecond = 0.85f;

	/** 顺着竖线滚的方向。画面上滚反了就改成 1。 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine")
	float RollSign = -1.f;

	UPROPERTY(EditAnywhere, Category = "CS|HealthLine")
	FLinearColor LineColor = FLinearColor(0.72f, 0.08f, 0.08f, 1.f);

	/**
	 * 滚动时盖在进度条上的一面
	 *
	 * 平时不用，血条样子仍以蓝图为准。方块一开始滚就换成这张材质，停下后换回去。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|HealthLine")
	TSoftObjectPtr<UMaterialInterface> RollFaceMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RollFaceMID;

	/** 蓝图里进度条的原始样式，滚动结束后原样放回 */
	FProgressBarStyle SavedBarStyle;

	/** 蓝图里进度条的原始尺寸。滚动时只把短边拉开，结束再收回。 */
	FVector2D RestBarSize = FVector2D(4.f, 280.f);

	bool bRestBarSizeCached = false;
	bool bFaceBrushActive = false;

	/** 0 是蓝图里的细线，1 是展开后的那一面 */
	float FaceOpen = 0.f;

	/** 画面上已经滚到的百分比 */
	float DisplayedPercent = 1.f;

	/** 血量组件给出的目标百分比 */
	float TargetPercent = 1.f;

	/** 沿血线已经滚过的角度 */
	float RollDegrees = 0.f;

	bool bHasDisplayed = false;

	/** 手上的方块晚于血量组件就绪时，重试抄网格的次数 */
	int32 PreviewBindAttempts = 0;

	/** 网格刚注册时拍不到，多拍几帧才出画面 */
	int32 PreviewWarmupLeft = 0;

	bool bPreviewBrushSet = false;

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

	/** 窗口尺寸变化后稍等一帧，等界面排版完成再把方块对回竖线 */
	FTimerHandle ViewportLockTimer;

	FDelegateHandle ViewportResizedHandle;

	/** 打开后在 Output Log 里打印绑定过程和每次更新，排查用 */
	UPROPERTY(EditAnywhere, Category = "CS|Debug")
	bool bLogDebug = false;
};
