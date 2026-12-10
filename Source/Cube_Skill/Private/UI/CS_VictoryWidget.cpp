// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_VictoryWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Player/CS_PlayerController.h"
#include "Styling/CoreStyle.h"
#include "UI/CS_UIFantasy.h"

UCS_VictoryWidget::UCS_VictoryWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 默认文案写在 CDO 上：做 WBP 子类时会继承下来，策划能直接在蓝图里改
	TitleText = FText::FromString(TEXT("胜  利"));
	DefaultMessage = FText::FromString(TEXT("你已击败本关的 BOSS。"));
}

TSharedRef<SWidget> UCS_VictoryWidget::RebuildWidget()
{
	const bool bBuiltCppLayout = bUseCppFantasyLayout && !bLayoutBuilt && WidgetTree && !IsDesignTime();
	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("胜利界面"), WidgetTree, bBuiltCppLayout);
	return Result;
}


void UCS_VictoryWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;
	WidgetTree->RootWidget = nullptr;

	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("VictoryRoot"), 0.78f);
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("VictoryPanelSize"));
	PanelSize->SetWidthOverride(860.f);
	PanelSize->SetMaxDesiredHeight(680.f);

	if (UOverlaySlot* PanelSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(PanelSize)))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
		PanelSlot->SetPadding(FMargin(32.f));
	}

	UBorder* GoldFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("VictoryGoldFrame"));
	PanelSize->SetContent(GoldFrame);

	UBorder* CardBackground = CS::UI::MakeCard(WidgetTree, TEXT("VictoryCardBackground"),
		FMargin(48.f, 36.f, 48.f, 30.f));
	GoldFrame->SetContent(CardBackground);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("VictoryColumn"));
	CardBackground->SetContent(Column);

	USizeBox* Diamond = CS::UI::MakeDiamond(WidgetTree, TEXT("VictoryDiamond"));
	if (UVerticalBoxSlot* DiamondSlot = Column->AddChildToVerticalBox(Diamond))
	{
		DiamondSlot->SetHorizontalAlignment(HAlign_Center);
		DiamondSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	TitleTextBlock = CS::UI::MakeTitle(WidgetTree, TEXT("CS_VictoryTitle"),
		FText::FromString(TEXT("胜  利")), 46);
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(TitleTextBlock))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Fill);
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("VictoryDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	MessageTextBlock = CS::UI::MakeBody(WidgetTree, TEXT("CS_VictoryMessage"),
		FText::GetEmpty(), 22);
	MessageTextBlock->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* MessageSlot = Column->AddChildToVerticalBox(MessageTextBlock))
	{
		MessageSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 28.f));
	}

	// 按钮固定 320x64，长短不一的文案不会把按钮撑变形
	USizeBox* ButtonSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("VictoryButtonSize"));
	ButtonSize->SetWidthOverride(320.f);
	ButtonSize->SetHeightOverride(64.f);

	ReturnButton = CS::UI::MakeButton(WidgetTree, TEXT("CS_VictoryReturn"),
		FText::FromString(TEXT("返回主界面")), 24);
	ButtonSize->SetContent(ReturnButton);

	if (UVerticalBoxSlot* ButtonSlot = Column->AddChildToVerticalBox(ButtonSize))
	{
		ButtonSlot->SetHorizontalAlignment(HAlign_Center);
	}
}


void UCS_VictoryWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 蓝图子类已经摆好按钮就不重复搭；
	// 只有纯 C++ 使用（没有 WBP 提供控件）才自动生成默认布局。
	//
	// 判断条件比帮助界面多一条 RootWidget：
	// WBP 就算把控件名写错了也一定有根控件，这时候应该保留它自己的布局，
	// 只是按钮绑不上去（界面上看得出来），而不是把整个 Designer 布局覆盖掉。
	if (!ReturnButton && WidgetTree && !WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	if (TitleTextBlock)
	{
		TitleTextBlock->SetText(TitleText);
	}

	// 正文优先用方块传进来的；没传过就回落到默认文案
	if (MessageTextBlock)
	{
		MessageTextBlock->SetText(MessageText.IsEmpty() ? DefaultMessage : MessageText);
	}

	// 绑在 Construct 而不是 OnInitialized：
	// 关闭界面用的是 RemoveFromParent，再次打开会重新走一遍 Construct。
	// 配合 NativeDestruct 里的解绑，保证"开-关-开"之后按钮依然有效且不重复触发。
	if (ReturnButton)
	{
		ReturnButton->OnClicked.AddUniqueDynamic(this, &UCS_VictoryWidget::HandleReturnClicked);
	}
}

void UCS_VictoryWidget::NativeDestruct()
{
	if (ReturnButton)
	{
		ReturnButton->OnClicked.RemoveDynamic(this, &UCS_VictoryWidget::HandleReturnClicked);
	}

	Super::NativeDestruct();
}

void UCS_VictoryWidget::SetMessageText(const FText& InText)
{
	MessageText = InText;

	if (MessageTextBlock)
	{
		MessageTextBlock->SetText(InText);
	}
}

void UCS_VictoryWidget::SetTitleText(const FText& InText)
{
	TitleText = InText;

	if (TitleTextBlock)
	{
		TitleTextBlock->SetText(InText);
	}
}

void UCS_VictoryWidget::HandleReturnClicked()
{
	/*
	 * 直接走控制器已有的「回到主界面」。
	 *
	 * 那个函数已经处理了三件容易出错的事：
	 *   1) 先解除暂停（否则加载界面的计时器不会走，会卡在黑屏）
	 *   2) 清空存档进度（通关后重开应该是新游戏）
	 *   3) 走统一的加载流程切关
	 * 这里只转发，不重复实现一遍。
	 */
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->RequestReturnToMainMenu();
	}
}

void UCS_VictoryWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// 根：铺满屏幕的 Overlay。第一层压暗背景，第二层放居中的面板。
	UOverlay* RootOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("RootOverlay"));
	WidgetTree->RootWidget = RootOverlay;

	UBorder* DimBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DimBackground"));
	// 比帮助界面更暗：胜利是"结束"语境，不该还看清身后发生了什么
	DimBackground->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.72f));
	if (UOverlaySlot* DimSlot = Cast<UOverlaySlot>(RootOverlay->AddChildToOverlay(DimBackground)))
	{
		// 默认左上对齐会缩成 0 大小，必须 Fill 才铺满
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// 固定尺寸的面板，避免文字长短导致面板忽大忽小
	USizeBox* PanelSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PanelSizeBox"));
	PanelSizeBox->SetWidthOverride(820.f);
	PanelSizeBox->SetHeightOverride(420.f);

	if (UOverlaySlot* PanelSlot = RootOverlay->AddChildToOverlay(PanelSizeBox))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
	}

	UBorder* PanelBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PanelBackground"));
	PanelBackground->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.95f));
	PanelBackground->SetPadding(FMargin(48.f, 36.f));
	PanelSizeBox->AddChild(PanelBackground);

	UVerticalBox* PanelColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PanelColumn"));
	PanelBackground->SetContent(PanelColumn);

	// ---------- 标题 ----------
	TitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CS_VictoryTitle"));
	TitleTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 44));
	TitleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.84f, 0.36f, 1.f)));
	TitleTextBlock->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* TitleSlot = PanelColumn->AddChildToVerticalBox(TitleTextBlock))
	{
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	// ---------- 正文 ----------
	MessageTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CS_VictoryMessage"));
	MessageTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 20));
	MessageTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	MessageTextBlock->SetJustification(ETextJustify::Center);
	// 中文长句不换行会被裁掉，必须打开自动换行
	MessageTextBlock->SetAutoWrapText(true);
	// 占满剩余空间，把按钮压到底部；也保证正文很长时不会把按钮挤出面板
	if (UVerticalBoxSlot* MessageSlot = PanelColumn->AddChildToVerticalBox(MessageTextBlock))
	{
		MessageSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		MessageSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	// ---------- 返回按钮 ----------
	USizeBox* ButtonSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ButtonSizeBox"));
	ButtonSizeBox->SetWidthOverride(320.f);
	ButtonSizeBox->SetHeightOverride(64.f);

	if (UVerticalBoxSlot* ButtonSlot = PanelColumn->AddChildToVerticalBox(ButtonSizeBox))
	{
		ButtonSlot->SetHorizontalAlignment(HAlign_Center);
	}

	ReturnButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CS_VictoryReturn"));
	ReturnButton->SetBackgroundColor(FLinearColor(0.16f, 0.32f, 0.55f, 1.f));
	ButtonSizeBox->AddChild(ReturnButton);

	UTextBlock* ButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ButtonLabel"));
	ButtonLabel->SetText(FText::FromString(TEXT("返回主界面")));
	ButtonLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 22));
	ButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	ButtonLabel->SetJustification(ETextJustify::Center);
	ReturnButton->SetContent(ButtonLabel);
}
