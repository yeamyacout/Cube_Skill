// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_PauseMenuWidget.h"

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
#include "UI/CS_UIFantasy.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSPauseMenu, Log, All);


TSharedRef<SWidget> UCS_PauseMenuWidget::RebuildWidget()
{
	const bool bBuiltCppLayout = bUseCppFantasyLayout && !bLayoutBuilt && WidgetTree && !IsDesignTime();
	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("暂停菜单"), WidgetTree, bBuiltCppLayout);
	return Result;
}


void UCS_PauseMenuWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;
	WidgetTree->RootWidget = nullptr;

	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("PauseRoot"), 0.78f);
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("PausePanelSize"));
	PanelSize->SetWidthOverride(620.f);

	if (UOverlaySlot* PanelSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(PanelSize)))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
		PanelSlot->SetPadding(FMargin(32.f));
	}

	UBorder* GoldFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("PauseGoldFrame"));
	PanelSize->SetContent(GoldFrame);

	UBorder* CardBackground = CS::UI::MakeCard(WidgetTree, TEXT("PauseCardBackground"),
		FMargin(48.f, 36.f, 48.f, 30.f));
	GoldFrame->SetContent(CardBackground);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("PauseColumn"));
	CardBackground->SetContent(Column);

	USizeBox* Diamond = CS::UI::MakeDiamond(WidgetTree, TEXT("PauseDiamond"));
	if (UVerticalBoxSlot* DiamondSlot = Column->AddChildToVerticalBox(Diamond))
	{
		DiamondSlot->SetHorizontalAlignment(HAlign_Center);
		DiamondSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	UTextBlock* Title = CS::UI::MakeTitle(WidgetTree, TEXT("PauseTitle"),
		FText::FromString(TEXT("游戏已暂停")), 42);
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(Title))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Fill);
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("PauseDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 28.f));
	}

	// ---------- 继续游戏 ----------

	USizeBox* ContinueSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("ContinueButtonSize"));
	ContinueSize->SetWidthOverride(420.f);
	ContinueSize->SetHeightOverride(64.f);

	ContinueButton = CS::UI::MakeButton(WidgetTree, TEXT("CS_ContinueButton"),
		FText::FromString(TEXT("继续游戏")), 24);
	ContinueSize->SetContent(ContinueButton);

	if (UVerticalBoxSlot* ContinueSlot = Column->AddChildToVerticalBox(ContinueSize))
	{
		ContinueSlot->SetHorizontalAlignment(HAlign_Center);
		ContinueSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	}

	// ---------- 回到主界面 ----------

	USizeBox* MainMenuSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("MainMenuButtonSize"));
	MainMenuSize->SetWidthOverride(420.f);
	MainMenuSize->SetHeightOverride(64.f);

	MainMenuButton = CS::UI::MakeButton(WidgetTree, TEXT("CS_MainMenuButton"),
		FText::FromString(TEXT("返回主界面")), 24);
	MainMenuSize->SetContent(MainMenuButton);

	if (UVerticalBoxSlot* MainMenuSlot = Column->AddChildToVerticalBox(MainMenuSize))
	{
		MainMenuSlot->SetHorizontalAlignment(HAlign_Center);
		MainMenuSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	// ---------- 底部提示 ----------

	UTextBlock* Hint = CS::UI::MakeHint(WidgetTree, TEXT("PauseHint"),
		FText::FromString(TEXT("按 ESC 继续游戏")));
	if (UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(Hint))
	{
		HintSlot->SetHorizontalAlignment(HAlign_Center);
	}
}


void UCS_PauseMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 绑在 Construct 而不是 OnInitialized：
	// 关闭菜单用的是 RemoveFromParent，再次打开会重新走一遍 Construct。
	// 配合 NativeDestruct 里的解绑，保证"开-关-开"之后按钮依然有效且不重复触发。
	if (ContinueButton)
	{
		ContinueButton->OnClicked.AddUniqueDynamic(this, &UCS_PauseMenuWidget::HandleContinueClicked);
	}
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.AddUniqueDynamic(this, &UCS_PauseMenuWidget::HandleMainMenuClicked);
	}
}

void UCS_PauseMenuWidget::NativeDestruct()
{
	if (ContinueButton)
	{
		ContinueButton->OnClicked.RemoveDynamic(this, &UCS_PauseMenuWidget::HandleContinueClicked);
	}
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.RemoveDynamic(this, &UCS_PauseMenuWidget::HandleMainMenuClicked);
	}
	Super::NativeDestruct();
}

void UCS_PauseMenuWidget::RefreshMenu()
{
	if (bWarnedAboutMissingButtons)
	{
		return;
	}

	// 两个按钮都缺才算配置错误；只缺一个也要提醒，否则玩家会少一条出路。
	if (!ContinueButton || !MainMenuButton)
	{
		bWarnedAboutMissingButtons = true;
		UE_LOG(LogCSPauseMenu, Warning,
			TEXT("WBP_PauseMenu 缺少按钮控件：ContinueButton=%s，MainMenuButton=%s。"
				 "请在 Designer 里把按钮命名为 ContinueButton / MainMenuButton"),
			ContinueButton ? TEXT("有") : TEXT("缺失"),
			MainMenuButton ? TEXT("有") : TEXT("缺失"));
	}
}

void UCS_PauseMenuWidget::HandleContinueClicked()
{
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->RequestResume();
	}
}

void UCS_PauseMenuWidget::HandleMainMenuClicked()
{
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->RequestReturnToMainMenu();
	}
}
