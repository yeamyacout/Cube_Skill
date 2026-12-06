// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_InteractPromptWidget.generated.h"

class UTextBlock;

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

protected:
	virtual void NativeConstruct() override;

	/** 搭建默认布局：底部居中的半透明文字条 */
	void BuildDefaultLayout();

	/** 提示文字 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptTextBlock;

	/** 当前显示的文本 */
	FText PromptText;
};
