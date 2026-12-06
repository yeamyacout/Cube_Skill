// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_InteractPromptWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

UCS_InteractPromptWidget::UCS_InteractPromptWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 默认文案；实际文字由检查点在显示时通过 SetPromptText 覆盖
	PromptText = FText::FromString(TEXT("按 F 恢复生命"));
}


void UCS_InteractPromptWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 蓝图子类已经通过 BindWidget 提供了文字控件时就不重复搭，
	// 只有纯 C++ 使用（WidgetTree 为空）才自动搭建。
	if (!PromptTextBlock && WidgetTree)
	{
		BuildDefaultLayout();
	}

	SetPromptText(PromptText);
}


void UCS_InteractPromptWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// 根节点：一个铺满屏幕的 Overlay，
	// 里面用对齐方式把提示条压在下方居中。
	// 注意 UVerticalBox 本身没有 SetVerticalAlignment/SetHorizontalAlignment，
	// 对齐要设在槽（Slot）上。
	UVerticalBox* RootBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RootBox"));
	WidgetTree->RootWidget = RootBox;

	// 固定尺寸的容器，避免文字长短导致提示条忽大忽小
	USizeBox* SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PromptSizeBox"));
	SizeBox->SetHeightOverride(56.f);

	// AddChildToVerticalBox 会返回新槽，直接用它设对齐，
	// 避开变量名 Slot 与 UWidget::Slot 成员重名的编译警告。
	if (UVerticalBoxSlot* VerticalSlot = RootBox->AddChildToVerticalBox(SizeBox))
	{
		VerticalSlot->SetHorizontalAlignment(HAlign_Center);
		VerticalSlot->SetVerticalAlignment(VAlign_Bottom);
		VerticalSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 160.f));
	}

	// 半透明黑底，保证任何场景亮度下文字都看得清
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptBackground"));
	Background->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.55f));
	Background->SetPadding(FMargin(28.f, 10.f));
	SizeBox->AddChild(Background);

	PromptTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PromptText"));
	if (PromptTextBlock)
	{
		PromptTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 22));
		PromptTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		PromptTextBlock->SetJustification(ETextJustify::Center);
		Background->SetContent(PromptTextBlock);
	}
}


void UCS_InteractPromptWidget::SetPromptText(const FText& InText)
{
	PromptText = InText;

	if (PromptTextBlock)
	{
		PromptTextBlock->SetText(InText);
	}
}
