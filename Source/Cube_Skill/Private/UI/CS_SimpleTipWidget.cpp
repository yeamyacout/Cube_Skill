// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_SimpleTipWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"


void UCS_SimpleTipWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	// 先把蓝图里配的文案刷上去，之后 SetText 会覆盖
	if (TitleText && !TipTitle.IsEmpty())
	{
		TitleText->SetText(TipTitle);
	}
	if (BodyText && !TipBody.IsEmpty())
	{
		BodyText->SetText(TipBody);
	}
}


void UCS_SimpleTipWidget::SetText(const FText& InTitle, const FText& InBody)
{
	if (TitleText)
	{
		TitleText->SetText(InTitle);
	}
	if (BodyText)
	{
		BodyText->SetText(InBody);
	}
}


void UCS_SimpleTipWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	// 居中卡片：深色半透明底，文字才看得清（叠在场景上是纯文字会糊成一片）
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TipCard"));
	Card->SetBrushColor(FLinearColor(0.04f, 0.04f, 0.07f, 0.9f));
	Card->SetPadding(FMargin(28.f));

	if (UCanvasPanelSlot* CardSlot = Root->AddChildToCanvas(Card))
	{
		CardSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		CardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		CardSlot->SetPosition(FVector2D(0.f, 0.f));
		CardSlot->SetAutoSize(false);
		CardSlot->SetSize(FVector2D(680.f, 260.f));
	}

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TipColumn"));
	Card->SetContent(Column);

	// 标题
	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
	{
		FSlateFontInfo Font = TitleText->GetFont();
		Font.Size = 30;
		TitleText->SetFont(Font);
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		TitleText->SetText(FText::FromString(TEXT("标题")));

		if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(TitleText))
		{
			TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
			TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		}
	}

	// 正文：自动换行，占满剩余空间
	BodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("BodyText"));
	{
		FSlateFontInfo Font = BodyText->GetFont();
		Font.Size = 20;
		BodyText->SetFont(Font);
		BodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.85f, 0.85f, 1.f)));
		BodyText->SetAutoWrapText(true);
		BodyText->SetText(FText::FromString(TEXT("正文")));

		if (UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(BodyText))
		{
			BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
	}
}
