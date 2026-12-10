// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "CS_InteractPromptWidget.generated.h"

class UTextBlock;
class UBorder;
class FActiveTimerHandle;

/**
 * 交互提示控件
 *
 * 玩家站进检查点范围时显示"按 F 恢复生命"，离开就隐藏。
 *
 * 为什么做成纯 C++ 控件而不是蓝图：
 *   内容就是一个居中的文字条，不需要美术资源。
 *   纯 C++ 直接在 NativeConstruct 里搭 WidgetTree，
 *   不依赖 Content 里额外建 WBP 资产，任何关卡拿过去就能用。
 *   想改样式的话在蓝图里继承本类覆盖 BuildLayout 即可。
 */
UCLASS()
class CUBE_SKILL_API UCS_InteractPromptWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UCS_InteractPromptWidget(const FObjectInitializer& ObjectInitializer);

	/** 设置提示文字（默认"按 F 恢复生命"） */
	UFUNCTION(BlueprintCallable, Category = "CS|UI")
	void SetPromptText(const FText& InText);

	/** 从屏幕上方缓入（外部想让提示重新出场时可以手动调） */
	UFUNCTION(BlueprintCallable, Category = "CS|UI")
	void PlayIntro();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** 搭建默认布局：顶部居中的金色提示条 */
	void BuildDefaultLayout();

	/** 缓入动画的每帧推进（Slate 真时间，世界暂停也照常走） */
	EActiveTimerReturnType HandleIntroTimer(double InCurrentTime, float InDeltaTime);

	/** 提示文字 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptTextBlock;

	/** 承载文字的金边卡片：动画只动它，不动整屏根节点 */
	UPROPERTY()
	TObjectPtr<UBorder> PromptCard;

	/** 当前显示的文本 */
	FText PromptText;

	/** 缓入计时器句柄（Slate 活动计时器） */
	TSharedPtr<FActiveTimerHandle> IntroTimerHandle;

	/** 缓入已用时间 */
	float IntroElapsed = 0.f;

	/** 缓入是否还在进行 */
	bool bIntroPlaying = false;

	/** 缓入时长（秒） */
	static constexpr float IntroDuration = 0.35f;

	/** 起始位置上移量（px）：从上方"落"下来 */
	static constexpr float IntroOffsetY = -56.f;
};
