// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_SimpleTipWidget.generated.h"

class UTextBlock;

/**
 * 通用提示界面
 *
 * 一个标题 + 一段正文，供 CS_UITriggerBox 这类"进出触发"的场景使用。
 *
 * 内容来源有两条路：
 *   1. 蓝图里配 TipTitle / TipBody（默认只有一处提示时最省事）；
 *   2. 代码里调 SetText 覆盖（同一个 WBP 复用到多个触发盒，各显示各的）。
 *
 * 布局：控件树为空时自动搭一套居中卡片，想自定义就在设计器里自己摆。
 */
UCLASS()
class CUBE_SKILL_API UCS_SimpleTipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 运行时改文案（可选） */
	UFUNCTION(BlueprintCallable, Category = "CS|SimpleTip")
	void SetText(const FText& InTitle, const FText& InBody);

protected:
	virtual void NativeConstruct() override;

	/** 控件树为空时自动搭默认布局 */
	void BuildDefaultLayout();

	/** 标题文本块（变量名必须是 TitleText） */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	/** 正文文本块（变量名必须是 BodyText） */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BodyText;

	/** 蓝图里配的标题 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip", meta = (MultiLine = true))
	FText TipTitle;

	/** 蓝图里配的正文 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip", meta = (MultiLine = true))
	FText TipBody;
};
