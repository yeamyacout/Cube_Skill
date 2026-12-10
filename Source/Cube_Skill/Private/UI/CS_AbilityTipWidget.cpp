// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_AbilityTipWidget.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Player/CS_PlayerController.h"
#include "UI/CS_ElementGuide.h"
#include "UI/CS_UIFantasy.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSAbilityTip, Log, All);

namespace
{
	/** 内置说明：WBP 里没填 / 填错时的唯一可信来源 */
	FText BuiltInDescription(int32 AbilityNumber)
	{
		switch (AbilityNumber)
		{
		case 1:
			return FText::FromString(TEXT(
				"按下鼠标左键投掷火焰方块；需要使用基础方块推开敌人时，按下 T 切回基础方块。\n\n"
				"火焰方块生成火舌，对范围内敌人持续造成灼烧伤害，命中后敌人身上留下火星。"));

		case 2:
			return FText::FromString(TEXT(
				"按下鼠标左键投掷雷电方块，命中后对敌人附加雷属性。\n\n"
				"按下 F 可瞬移至方块当前所在位置。"));

		case 3:
			return FText::FromString(TEXT(
				"按下鼠标左键投掷自然方块，命中后对敌人附加自然元素，持续造成伤害。"));

		default:
			return FText::GetEmpty();
		}
	}
}


void UCS_AbilityTipWidget::SetAbility(UCS_CubeAbilityDataAsset* InAbility)
{
	Ability = InAbility;

	// 还没进视口时先刷新也没用（控件可能还没创建），
	// 交给 NativeConstruct 再刷一遍。
	if (IsInViewport())
	{
		RefreshContent();
	}
}


TSharedRef<SWidget> UCS_AbilityTipWidget::RebuildWidget()
{
	const bool bBuiltCppLayout = bUseCppFantasyLayout && !bLayoutBuilt && WidgetTree && !IsDesignTime();
	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("能力说明"), WidgetTree, bBuiltCppLayout);
	return Result;
}


void UCS_AbilityTipWidget::NativeConstruct()
{
	Super::NativeConstruct();

	OpenTimeSeconds = FPlatformTime::Seconds();

	// 控件树为空时自动搭一套默认布局（纯 C++ 使用时走这条）
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildFantasyLayout();
	}

	RefreshContent();
}


void UCS_AbilityTipWidget::NativeDestruct()
{
	// 兜底：如果被外部直接移除（切关、清屏），这里把暂停/输入恢复回去
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->PopModalUI(this);
	}

	Super::NativeDestruct();
}


void UCS_AbilityTipWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;
	WidgetTree->RootWidget = nullptr;

	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("AbilityTipRoot"), 0.58f);
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("AbilityTipCardSize"));
	CardSize->SetWidthOverride(780.f);

	if (UOverlaySlot* CardSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(CardSize)))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Center);
		CardSlot->SetVerticalAlignment(VAlign_Center);
		CardSlot->SetPadding(FMargin(24.f));
	}

	UBorder* GoldFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("AbilityTipGoldFrame"));
	CardSize->SetContent(GoldFrame);

	UBorder* CardBackground = CS::UI::MakeCard(WidgetTree, TEXT("AbilityTipCard"),
		FMargin(40.f, 30.f, 40.f, 24.f));
	GoldFrame->SetContent(CardBackground);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("AbilityTipColumn"));
	CardBackground->SetContent(Column);

	// ---------- 头部：方块色块 + 能力名 ----------

	UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(
		UHorizontalBox::StaticClass(), TEXT("AbilityTipHeaderRow"));
	Column->AddChildToVerticalBox(HeaderRow);

	// 展示"这个方块长什么样"：一个纯色方块，颜色取能力资产上的代表色。
	// 不靠图标是因为三个能力的图标资源还没做，色块反而最能说明"是什么颜色"。
	USizeBox* CubeSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("AbilityCubeSize"));
	CubeSize->SetWidthOverride(96.f);
	CubeSize->SetHeightOverride(96.f);

	UBorder* CubeFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("AbilityCubeFrame"), 2.f);
	CubeSize->SetContent(CubeFrame);

	CubeSwatch = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(), TEXT("CS_AbilityCubeSwatch"));
	CubeSwatch->SetBrushColor(FLinearColor(1.f, 0.15f, 0.05f));
	CubeFrame->SetContent(CubeSwatch);

	if (UHorizontalBoxSlot* CubeSlot = HeaderRow->AddChildToHorizontalBox(CubeSize))
	{
		CubeSlot->SetPadding(FMargin(0.f, 0.f, 22.f, 0.f));
		CubeSlot->SetVerticalAlignment(VAlign_Center);
		CubeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}

	TitleText = CS::UI::MakeTitle(WidgetTree, TEXT("CS_AbilityTitle"),
		FText::FromString(TEXT("能力名")), 34);
	TitleText->SetJustification(ETextJustify::Left);

	if (UHorizontalBoxSlot* TitleSlot = HeaderRow->AddChildToHorizontalBox(TitleText))
	{
		TitleSlot->SetVerticalAlignment(VAlign_Center);
		TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	// ---------- 分隔线 ----------

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("AbilityTipDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 20.f, 0.f, 20.f));
	}

	// ---------- 说明（过长可滚） ----------

	USizeBox* DescSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("AbilityTipDescSize"));
	DescSize->SetMaxDesiredHeight(280.f);

	UScrollBox* DescScroll = WidgetTree->ConstructWidget<UScrollBox>(
		UScrollBox::StaticClass(), TEXT("AbilityTipDescScroll"));
	DescScroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
	DescSize->SetContent(DescScroll);

	DescText = CS::UI::MakeBody(WidgetTree, TEXT("CS_AbilityDesc"),
		FText::FromString(TEXT("能力用法说明")), 21);
	DescScroll->AddChild(DescText);

	if (UVerticalBoxSlot* DescSlot = Column->AddChildToVerticalBox(DescSize))
	{
		DescSlot->SetPadding(FMargin(0.f));
	}

	// ---------- 新组合（没有就整段折叠） ----------

	ComboSection = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("CS_AbilityComboSection"));
	ComboSection->SetVisibility(ESlateVisibility::Collapsed);

	if (UVerticalBoxSlot* ComboSlot = Column->AddChildToVerticalBox(ComboSection))
	{
		ComboSlot->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}

	USizeBox* ComboDivider = CS::UI::MakeDivider(WidgetTree, TEXT("AbilityComboDivider"));
	if (UVerticalBoxSlot* ComboDividerSlot = ComboSection->AddChildToVerticalBox(ComboDivider))
	{
		ComboDividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	UTextBlock* ComboCaption = CS::UI::MakeTitle(WidgetTree, TEXT("CS_AbilityComboCaption"),
		FText::FromString(TEXT("新组合")), 22);
	ComboCaption->SetJustification(ETextJustify::Left);
	if (UVerticalBoxSlot* CaptionSlot = ComboSection->AddChildToVerticalBox(ComboCaption))
	{
		CaptionSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}

	ComboColumn = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("CS_AbilityComboColumn"));
	ComboSection->AddChildToVerticalBox(ComboColumn);

	// ---------- 关闭提示 ----------

	UTextBlock* Hint = CS::UI::MakeHint(WidgetTree, TEXT("AbilityTipHint"),
		FText::FromString(TEXT("按 P 关闭")));
	if (UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(Hint))
	{
		HintSlot->SetHorizontalAlignment(HAlign_Center);
		HintSlot->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
	}
}


void UCS_AbilityTipWidget::RefreshContent()
{
	if (!IsValid(Ability))
	{
		UE_LOG(LogCSAbilityTip, Warning, TEXT("[能力说明] 没有传能力进来，界面保持蓝图里的静态内容"));
		return;
	}

	// 标题：用能力资产上的显示名
	if (TitleText)
	{
		const FText Name = Ability->DisplayName.IsEmpty()
			? FText::FromString(GetNameSafe(Ability))
			: Ability->DisplayName;
		TitleText->SetText(Name);
	}

	// 正文：按能力编号取内置说明（或蓝图里填的）
	if (DescText)
	{
		DescText->SetText(ResolveDescription());
	}

	// 方块色块：直接取能力资产上的代表色（默认能力色就是火焰橙红 / 雷电蓝紫 / 自然浅绿），
	// 这样以后在数据资产里调色，弹窗会跟着变，不用改代码。
	if (CubeSwatch)
	{
		CubeSwatch->SetBrushColor(Ability->Color);
	}

	// 图标：软引用，这里才真正加载（没有图标就留空，色块已经说明颜色）
	if (IconImage && !Ability->Icon.IsNull())
	{
		if (UTexture2D* Tex = Ability->Icon.LoadSynchronous())
		{
			IconImage->SetBrushFromTexture(Tex, /*bMatchSize=*/false);
		}
	}

	RefreshComboSection();

	UE_LOG(LogCSAbilityTip, Log, TEXT("[能力说明] 展示能力 %s（编号 %d）"),
		*GetNameSafe(Ability), Ability->GetAbilityNumber());
}


void UCS_AbilityTipWidget::RefreshComboSection()
{
	if (!IsValid(ComboSection) || !IsValid(ComboColumn) || !WidgetTree)
	{
		return;
	}

	ComboColumn->ClearChildren();
	ComboSection->SetVisibility(ESlateVisibility::Collapsed);

	if (!IsValid(Ability))
	{
		return;
	}

	ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>();
	UCS_AbilityCollectionComponent* Collection = PC ? PC->GetAbilityCollection() : nullptr;

	// 只算"这一格参与"的组合：这次拿到的是火，就只提它和已有方块的配合，
	// 不把别的组合一起抖出来，玩家没拿到的东西不提前露面。
	const TArray<FCSComboInfo> Combos =
		CS::Guide::GetUnlockedCombos(Collection, Ability->GetSlotIndex());

	if (Combos.Num() == 0)
	{
		return;
	}

	ComboSection->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	for (const FCSComboInfo& Combo : Combos)
	{
		UTextBlock* TitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(
			UTextBlock::StaticClass());
		TitleTextBlock->SetText(Combo.Title);
		TitleTextBlock->SetFont(CS::UI::MakeFont(19, /*bTitle=*/true, /*bOutline=*/true));
		TitleTextBlock->SetColorAndOpacity(FSlateColor(CS::UI::Gold()));

		if (UVerticalBoxSlot* TitleSlot = ComboColumn->AddChildToVerticalBox(TitleTextBlock))
		{
			TitleSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 2.f));
		}

		UTextBlock* DescTextBlock = WidgetTree->ConstructWidget<UTextBlock>(
			UTextBlock::StaticClass());
		DescTextBlock->SetText(Combo.Desc);
		DescTextBlock->SetFont(CS::UI::MakeFont(17, /*bTitle=*/false, /*bOutline=*/false));
		DescTextBlock->SetColorAndOpacity(FSlateColor(CS::UI::BodyColor()));
		DescTextBlock->SetAutoWrapText(true);

		if (UVerticalBoxSlot* DescSlot = ComboColumn->AddChildToVerticalBox(DescTextBlock))
		{
			DescSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		}
	}
}


FText UCS_AbilityTipWidget::ResolveDescription() const
{
	if (!IsValid(Ability))
	{
		return FText::GetEmpty();
	}

	const int32 Number = Ability->GetAbilityNumber();

	const FText* BlueprintText = nullptr;
	switch (Number)
	{
	case 1:
		BlueprintText = &FireDescription;
		break;
	case 2:
		BlueprintText = &LightningDescription;
		break;
	case 3:
		BlueprintText = &NatureDescription;
		break;
	default:
		UE_LOG(LogCSAbilityTip, Warning,
			TEXT("[能力说明] 能力编号 %d 超出 1~3，没有对应文案"),
			Number);
		return FText::GetEmpty();
	}

	// 默认用内置文案：编辑器里没法核对 WBP 字段时，至少保证玩家看到的是对的
	if (bPreferBlueprintDescription && BlueprintText && !BlueprintText->IsEmpty())
	{
		return *BlueprintText;
	}

	return BuiltInDescription(Number);
}


FReply UCS_AbilityTipWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 长按的重复事件不算按键，否则跑动中弹出的提示会被 W 的自动重复秒关
	if (InKeyEvent.IsRepeat() || IsCloseInputBlocked())
	{
		return FReply::Handled();
	}

	// 所有提示统一 P 关闭；其他键不响应，避免误触
	if (InKeyEvent.GetKey() == EKeys::P)
	{
		CloseTip();
		return FReply::Handled();
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}


FReply UCS_AbilityTipWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (IsCloseInputBlocked())
	{
		// 刚弹出的防误触窗口：吃掉点击但不关闭
		return FReply::Handled();
	}

	// 点击任意处关闭（根节点铺满屏幕，和暂停菜单一样接住鼠标）
	CloseTip();
	return FReply::Handled();
}


bool UCS_AbilityTipWidget::IsCloseInputBlocked() const
{
	return FPlatformTime::Seconds() - OpenTimeSeconds < 0.25;
}


void UCS_AbilityTipWidget::CloseTip()
{
	UE_LOG(LogCSAbilityTip, Log, TEXT("[能力说明] 关闭"));

	// 交给控制器：它会先恢复暂停/输入，再把界面移除并清掉引用
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->HideAbilityTip();
		return;
	}

	RemoveFromParent();
}
