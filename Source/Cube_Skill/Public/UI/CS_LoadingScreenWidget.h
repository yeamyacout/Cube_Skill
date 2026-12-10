// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_LoadingScreenWidget.generated.h"

class UProgressBar;
class UTextBlock;

/**
 * 关卡加载界面（黑屏 + 进度条 + 关卡名 + 随机提示）
 *
 * 为什么用 UMG 而不是纯 Slate：
 *   进度更新的前提是"主线程没被阻塞"。加载流程先在主线程空闲时异步预载
 *   目标地图的依赖包（见 UCS_GameInstance::TravelToLevel），这段时间 UMG
 *   的 Tick 正常跑，进度条才能真的动。
 *
 * 蓝图要求（WBP_LoadingScreen 继承本类）：
 *   控件名必须叫 LoadingBar / LevelNameText / TipText，
 *   ProgressText 可选（不建也不会报错，因为全部用 BindWidgetOptional）。
 */
UCLASS()
class CUBE_SKILL_API UCS_LoadingScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 设置进度条（0~1），同时刷新百分比文字 */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void SetLoadingProgress(float InProgress);

	/** 设置显示的关卡名 */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void SetLevelDisplayName(const FText& InName);

	/** 从 LoadingTips 里随机挑一条显示 */
	UFUNCTION(BlueprintCallable, Category = "CS|Loading")
	void ShowRandomTip();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;

	/** 在 Slate 建好之前重建布局（WBP 设计器里的旧样式会被替换） */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 奇幻风加载界面：关名 + 进度条 + 随机提示 */
	void BuildFantasyLayout();

	/** 把 Construct 之前收到的关卡名/进度/提示补显示出来 */
	void ApplyPendingValues();

	/** 是否用 C++ 重建奇幻风界面（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Loading|Style")
	bool bUseCppFantasyLayout = true;

	/** 布局是否已经建过（RebuildWidget 可能被多次调用） */
	bool bLayoutBuilt = false;

	/** AddToViewport 之前收到的值，先存下来等布局建好再写进去 */
	float PendingProgress = 0.f;
	FText PendingLevelName;
	FText PendingTip;
	bool bHasLevelName = false;

	/** 进度条，控件名 LoadingBar */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> LoadingBar;

	/** 关卡名，控件名 LevelNameText */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LevelNameText;

	/** 随机提示，控件名 TipText */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TipText;

	/** 百分比文字，控件名 ProgressText（可选） */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ProgressText;

	/** 提示文字池，在 WBP 的 Class Defaults 里配；留空则用内置的几条 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	TArray<FText> LoadingTips;

	/** 关卡名格式，{0} 替换成关卡名 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	FText LevelNameFormat;

	/** 百分比文字格式，{0} 替换成整数百分比 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Loading")
	FText ProgressFormat;
};
