// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_LoadingScreenWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/CS_UIFantasy.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSLoading, Log, All);


void UCS_LoadingScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 兜底格式：蓝图没配也能正常显示，避免出现空白文本
	if (LevelNameFormat.IsEmpty())
	{
		LevelNameFormat = NSLOCTEXT("CSLoading", "LevelName", "正在进入：{0}");
	}
	if (ProgressFormat.IsEmpty())
	{
		ProgressFormat = NSLOCTEXT("CSLoading", "Progress", "{0}%");
	}

	// 这时布局还没建（RebuildWidget 在 AddToViewport 时才跑），
	// 所以先把值存起来，NativeConstruct 里再补显示。
	SetLoadingProgress(0.f);
	ShowRandomTip();
}


TSharedRef<SWidget> UCS_LoadingScreenWidget::RebuildWidget()
{
	const bool bRuntime = WidgetTree && !IsDesignTime();
	const bool bBuiltCppLayout = bRuntime && bUseCppFantasyLayout && !bLayoutBuilt;

	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
		UE_LOG(LogCSLoading, Log, TEXT("[加载] 使用 C++ 布局，背景纯黑"));
	}
	else if (bRuntime && !bLayoutBuilt && WidgetTree->RootWidget)
	{
		// WBP 自带布局时不重建，但必须保证它背后有一层纯黑：
		// 否则加载界面只盖住中间那块，四周会透出切关前的场景。
		UOverlay* Wrap = WidgetTree->ConstructWidget<UOverlay>(
			UOverlay::StaticClass(), TEXT("LoadingBlackWrap"));

		UBorder* Black = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("LoadingBlackBg"));
		Black->SetBrushColor(FLinearColor::Black);

		// OverlaySlot 默认左上对齐、不铺满，必须显式 Fill 才是全屏黑底
		if (UOverlaySlot* BlackSlot = Cast<UOverlaySlot>(Wrap->AddChildToOverlay(Black)))
		{
			BlackSlot->SetHorizontalAlignment(HAlign_Fill);
			BlackSlot->SetVerticalAlignment(VAlign_Fill);
		}

		UWidget* OldRoot = WidgetTree->RootWidget;
		OldRoot->RemoveFromParent();
		if (UOverlaySlot* RootSlot = Cast<UOverlaySlot>(Wrap->AddChildToOverlay(OldRoot)))
		{
			RootSlot->SetHorizontalAlignment(HAlign_Fill);
			RootSlot->SetVerticalAlignment(VAlign_Fill);
		}
		WidgetTree->RootWidget = Wrap;

		bLayoutBuilt = true;
		UE_LOG(LogCSLoading, Log, TEXT("[加载] 使用 WBP 布局，已补纯黑底"));
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("加载界面"), WidgetTree, bBuiltCppLayout);
	return Result;
}


void UCS_LoadingScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	ApplyPendingValues();

	// WBP 里控件名写错是最常见的坑，静默失败会很难查
	if (!LoadingBar)
	{
		UE_LOG(LogCSLoading, Warning,
			TEXT("WBP 里没有名为 LoadingBar 的进度条控件，进度不会显示"));
	}
}


void UCS_LoadingScreenWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;
	WidgetTree->RootWidget = nullptr;

	// 加载界面是"全屏遮蔽"：背景纯黑，彻底盖住切关前的旧画面，
	// 不再留 1.5% 的透明（那点透明度在暗场景里看不出，亮场景里会透出地形）
	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("LoadingRoot"), 1.f);
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("LoadingPanelSize"));
	PanelSize->SetWidthOverride(780.f);

	if (UOverlaySlot* PanelSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(PanelSize)))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
		PanelSlot->SetPadding(FMargin(32.f));
	}

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("LoadingColumn"));
	PanelSize->SetContent(Column);

	USizeBox* Diamond = CS::UI::MakeDiamond(WidgetTree, TEXT("LoadingDiamond"));
	if (UVerticalBoxSlot* DiamondSlot = Column->AddChildToVerticalBox(Diamond))
	{
		DiamondSlot->SetHorizontalAlignment(HAlign_Center);
		DiamondSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	}

	// 关卡名
	LevelNameText = CS::UI::MakeTitle(WidgetTree, TEXT("CS_LevelName"), FText::GetEmpty(), 44);
	if (UVerticalBoxSlot* NameSlot = Column->AddChildToVerticalBox(LevelNameText))
	{
		NameSlot->SetHorizontalAlignment(HAlign_Fill);
		NameSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	}

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("LoadingDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 24.f));
	}

	// 进度条：金填充 + 深底
	USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("LoadingBarSize"));
	BarSize->SetWidthOverride(720.f);
	BarSize->SetHeightOverride(16.f);

	LoadingBar = WidgetTree->ConstructWidget<UProgressBar>(
		UProgressBar::StaticClass(), TEXT("CS_LoadingBar"));
	LoadingBar->SetFillColorAndOpacity(CS::UI::Gold());
	LoadingBar->SetPercent(0.f);
	BarSize->SetContent(LoadingBar);

	if (UVerticalBoxSlot* BarSlot = Column->AddChildToVerticalBox(BarSize))
	{
		BarSlot->SetHorizontalAlignment(HAlign_Center);
		BarSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	// 百分比
	ProgressText = CS::UI::MakeBody(WidgetTree, TEXT("CS_ProgressText"),
		FText::FromString(TEXT("0%")), 20);
	ProgressText->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* ProgressSlot = Column->AddChildToVerticalBox(ProgressText))
	{
		ProgressSlot->SetHorizontalAlignment(HAlign_Fill);
		ProgressSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 26.f));
	}

	// 随机提示
	TipText = CS::UI::MakeHint(WidgetTree, TEXT("CS_TipText"), FText::GetEmpty());
	TipText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* TipSlot = Column->AddChildToVerticalBox(TipText))
	{
		TipSlot->SetHorizontalAlignment(HAlign_Fill);
	}
}


void UCS_LoadingScreenWidget::ApplyPendingValues()
{
	if (LoadingBar)
	{
		LoadingBar->SetPercent(PendingProgress);
	}

	if (ProgressText)
	{
		ProgressText->SetText(FText::Format(
			ProgressFormat.IsEmpty() ? NSLOCTEXT("CSLoading", "Progress", "{0}%") : ProgressFormat,
			FText::AsNumber(FMath::FloorToInt(PendingProgress * 100.f))));
	}

	if (LevelNameText)
	{
		const FText Name = bHasLevelName
			? PendingLevelName
			: FText::FromString(TEXT("..."));

		LevelNameText->SetText(FText::Format(
			LevelNameFormat.IsEmpty() ? NSLOCTEXT("CSLoading", "LevelName", "正在进入：{0}") : LevelNameFormat,
			Name));
	}

	if (TipText && !PendingTip.IsEmpty())
	{
		TipText->SetText(PendingTip);
	}
}


void UCS_LoadingScreenWidget::SetLoadingProgress(float InProgress)
{
	const float Clamped = FMath::Clamp(InProgress, 0.f, 1.f);
	PendingProgress = Clamped;

	if (LoadingBar)
	{
		LoadingBar->SetPercent(Clamped);
	}

	if (ProgressText)
	{
		// 用 FloorToInt 而不是 Round：99.6% 显示成 99% 比显示 100%
		// 更好——进度条没满就显示 100% 会让人以为卡住了。
		const FText Format = ProgressFormat.IsEmpty()
			? NSLOCTEXT("CSLoading", "Progress", "{0}%")
			: ProgressFormat;
		ProgressText->SetText(FText::Format(Format, FText::AsNumber(FMath::FloorToInt(Clamped * 100.f))));
	}
}


void UCS_LoadingScreenWidget::SetLevelDisplayName(const FText& InName)
{
	PendingLevelName = InName;
	bHasLevelName = true;

	if (LevelNameText)
	{
		const FText Format = LevelNameFormat.IsEmpty()
			? NSLOCTEXT("CSLoading", "LevelName", "正在进入：{0}")
			: LevelNameFormat;
		LevelNameText->SetText(FText::Format(Format, InName));
	}
}


void UCS_LoadingScreenWidget::ShowRandomTip()
{
	// 蓝图没配提示池时用这几条内置的，保证界面不空
	static const TArray<FText> DefaultTips = {
		NSLOCTEXT("CSLoading", "Tip1", "提示：方块可以推出敌人，但打不死它们"),
		NSLOCTEXT("CSLoading", "Tip2", "提示：击败敌人可以获得它的能力"),
		NSLOCTEXT("CSLoading", "Tip3", "提示：Q / E 可以旋转方块，改变能力朝向"),
		NSLOCTEXT("CSLoading", "Tip4", "提示：碰到墙或飞得太远，方块会自动回到手上"),
	};

	const TArray<FText>& Pool = LoadingTips.Num() > 0 ? LoadingTips : DefaultTips;
	PendingTip = Pool[FMath::RandRange(0, Pool.Num() - 1)];

	if (TipText)
	{
		TipText->SetText(PendingTip);
	}
}
