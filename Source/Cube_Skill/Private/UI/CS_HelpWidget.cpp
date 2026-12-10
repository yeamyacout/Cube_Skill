// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_HelpWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Player/CS_PlayerController.h"
#include "Styling/CoreStyle.h"
#include "UI/CS_ElementGuide.h"
#include "UI/CS_UIFantasy.h"

UCS_HelpWidget::UCS_HelpWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 默认文案写在 CDO 上：做 WBP 子类时会继承下来，策划能直接在蓝图里改
	Sections = MakeDefaultSections();
}

TArray<FCSHelpSection> UCS_HelpWidget::MakeDefaultSections()
{
	TArray<FCSHelpSection> Result;

	auto AddSectionText = [&Result](const TCHAR* InTitle, const TCHAR* InBody)
	{
		FCSHelpSection& Section = Result.AddDefaulted_GetRef();
		Section.Title = FText::FromString(InTitle);
		Section.Body = FText::FromString(InBody);
	};

	AddSectionText(TEXT("移动与视角"),
		TEXT("使用 WASD 移动，空格跳跃，移动鼠标调整视角。"));

	AddSectionText(TEXT("丢出方块（鼠标左键）"),
		TEXT("按下鼠标左键，朝准心方向投掷当前方块。基础方块可将敌人推开，不造成直接伤害。"));

	AddSectionText(TEXT("方块自动飞回"),
		TEXT("方块碰撞墙体或距离玩家过远时，将自动飞回手中。"
			 "同一时间仅允许一个方块处于投掷状态，回收后方可再次投掷。"));

	AddSectionText(TEXT("切换方块（T）"),
		TEXT("按下 T 切回基础方块；再次按下则返回上次选中的能力方块。"
			 "能力方块通过击败敌人或拾取获得。"));

	AddSectionText(TEXT("旋转方块（Q / E）"),
		TEXT("使用 Q/E 翻转方块，改变能力释放的方向。"));

	AddSectionText(TEXT("检查点"),
		TEXT("进入检查点范围将记录复活位置，死亡后从最近的检查点复活。"
			 "停留于检查点范围内会出现提示，按下提示按键可恢复生命。"));

	AddSectionText(TEXT("界面说明"),
		TEXT("按 P 关闭提示或开关帮助（帮助打开时游戏暂停），按 ESC 打开暂停菜单。"));

	return Result;
}

TSharedRef<SWidget> UCS_HelpWidget::RebuildWidget()
{
	const bool bBuiltCppLayout = bUseCppFantasyLayout && !bLayoutBuilt && WidgetTree && !IsDesignTime();
	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("帮助面板"), WidgetTree, bBuiltCppLayout);
	return Result;
}


void UCS_HelpWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;
	WidgetTree->RootWidget = nullptr;

	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("HelpRoot"), 0.78f);
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("HelpPanelSize"));
	PanelSize->SetWidthOverride(1120.f);
	PanelSize->SetMaxDesiredHeight(780.f);

	if (UOverlaySlot* PanelSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(PanelSize)))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
		PanelSlot->SetPadding(FMargin(32.f));
	}

	UBorder* GoldFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("HelpGoldFrame"));
	PanelSize->SetContent(GoldFrame);

	UBorder* CardBackground = CS::UI::MakeCard(WidgetTree, TEXT("HelpCardBackground"),
		FMargin(48.f, 34.f, 48.f, 26.f));
	GoldFrame->SetContent(CardBackground);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("HelpColumn"));
	CardBackground->SetContent(Column);

	USizeBox* Diamond = CS::UI::MakeDiamond(WidgetTree, TEXT("HelpDiamond"));
	if (UVerticalBoxSlot* DiamondSlot = Column->AddChildToVerticalBox(Diamond))
	{
		DiamondSlot->SetHorizontalAlignment(HAlign_Center);
		DiamondSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	TitleTextBlock = CS::UI::MakeTitle(WidgetTree, TEXT("CS_HelpTitle"),
		FText::FromString(TEXT("操作与玩法说明")), 40);
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(TitleTextBlock))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Fill);
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
	}

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("HelpDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 20.f));
	}

	// 滚动区限高：条目多的时候滚动，而不是把面板撑出屏幕
	USizeBox* ScrollSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("HelpScrollSize"));
	ScrollSize->SetMaxDesiredHeight(560.f);

	ContentScrollBox = WidgetTree->ConstructWidget<UScrollBox>(
		UScrollBox::StaticClass(), TEXT("CS_HelpScroll"));
	ContentScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
	ScrollSize->SetContent(ContentScrollBox);

	ContentBox = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("CS_HelpContent"));
	ContentScrollBox->AddChild(ContentBox);

	if (UVerticalBoxSlot* ScrollSlot = Column->AddChildToVerticalBox(ScrollSize))
	{
		ScrollSlot->SetPadding(FMargin(0.f));
	}

	UTextBlock* Footer = CS::UI::MakeHint(WidgetTree, TEXT("HelpFooter"),
		FText::FromString(TEXT("按 P 关闭")));
	if (UVerticalBoxSlot* FooterSlot = Column->AddChildToVerticalBox(Footer))
	{
		FooterSlot->SetHorizontalAlignment(HAlign_Center);
		FooterSlot->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}
}


void UCS_HelpWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 蓝图子类已经摆好 ContentBox 就不重复搭；
	// 只有纯 C++ 使用（没有 WBP 提供控件）才自动生成默认布局。
	if (!ContentBox && WidgetTree)
	{
		BuildDefaultLayout();
	}

	if (TitleTextBlock)
	{
		TitleTextBlock->SetText(FText::FromString(TEXT("操作与玩法说明")));
	}

	RefreshContent();
}

void UCS_HelpWidget::SetSections(const TArray<FCSHelpSection>& InSections)
{
	Sections = InSections;
	RefreshContent();
}

void UCS_HelpWidget::AddSection(const FCSHelpSection& Section)
{
	Sections.Add(Section);
	RefreshContent();
}

void UCS_HelpWidget::RefreshContent()
{
	if (!ContentBox)
	{
		return;
	}

	ContentBox->ClearChildren();

	// Sections 被清空时回落到内置文案：宁可显示默认内容，也不要弹出一个空面板
	TArray<FCSHelpSection> Rows = Sections.Num() > 0 ? Sections : MakeDefaultSections();

	// 元素配合只列"已经拿到的"：没获得的方块和组合一个字都不出现，
	// 玩家在哪一关拿到第二块方块，才会看到对应的那一条。
	if (const ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		const TArray<FCSComboInfo> Combos =
			CS::Guide::GetUnlockedCombos(PC->GetAbilityCollection());

		for (const FCSComboInfo& Combo : Combos)
		{
			FCSHelpSection& Row = Rows.AddDefaulted_GetRef();
			Row.Title = Combo.Title;
			Row.Body = Combo.Desc;
		}

		// 只有真的解锁了组合才出现这个小标题，否则整段都不存在
		if (Combos.Num() > 0)
		{
			FCSHelpSection& Header = Rows.InsertDefaulted_GetRef(Rows.Num() - Combos.Num());
			Header.Title = FText::FromString(TEXT("元素配合"));
		}
	}

	for (const FCSHelpSection& Section : Rows)
	{
		if (!Section.Title.IsEmpty())
		{
			UTextBlock* SectionTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			SectionTitle->SetText(Section.Title);
			SectionTitle->SetFont(CS::UI::MakeFont(20, /*bTitle=*/true, /*bOutline=*/true));
			SectionTitle->SetColorAndOpacity(FSlateColor(CS::UI::Gold()));

			if (UVerticalBoxSlot* TitleSlot = ContentBox->AddChildToVerticalBox(SectionTitle))
			{
				TitleSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 4.f));
			}
		}

		if (!Section.Body.IsEmpty())
		{
			UTextBlock* SectionBody = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			SectionBody->SetText(Section.Body);
			SectionBody->SetFont(CS::UI::MakeFont(17, /*bTitle=*/false, /*bOutline=*/false));
			SectionBody->SetColorAndOpacity(FSlateColor(CS::UI::BodyColor()));
			// 中文长句不换行会被裁掉，必须打开自动换行
			SectionBody->SetAutoWrapText(true);

			if (UVerticalBoxSlot* BodySlot = ContentBox->AddChildToVerticalBox(SectionBody))
			{
				BodySlot->SetPadding(FMargin(0.f, 0.f, 0.f, 2.f));
			}
		}
	}
}

void UCS_HelpWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// 根：铺满屏幕的 Overlay。第一层压暗背景，第二层放居中的面板。
	UOverlay* RootOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("RootOverlay"));
	WidgetTree->RootWidget = RootOverlay;

	UBorder* DimBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DimBackground"));
	// 压暗而不是全黑：帮助面板打开时玩家还能看见身后的场景，知道自己被停在哪里
	DimBackground->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.55f));
	if (UOverlaySlot* DimSlot = Cast<UOverlaySlot>(RootOverlay->AddChildToOverlay(DimBackground)))
	{
		// 默认左上对齐会缩成 0 大小，必须 Fill 才铺满
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// 固定宽度的面板，避免文字多寡导致面板忽宽忽窄
	USizeBox* PanelSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PanelSizeBox"));
	PanelSizeBox->SetWidthOverride(1000.f);
	PanelSizeBox->SetMaxDesiredHeight(680.f);

	if (UOverlaySlot* PanelSlot = RootOverlay->AddChildToOverlay(PanelSizeBox))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);
	}

	UBorder* PanelBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PanelBackground"));
	PanelBackground->SetBrushColor(FLinearColor(0.03f, 0.04f, 0.06f, 0.94f));
	PanelBackground->SetPadding(FMargin(36.f, 28.f));
	PanelSizeBox->AddChild(PanelBackground);

	UVerticalBox* PanelColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PanelColumn"));
	PanelBackground->SetContent(PanelColumn);

	TitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CS_HelpTitle"));
	TitleTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 28));
	TitleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	TitleTextBlock->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* TitleSlot = PanelColumn->AddChildToVerticalBox(TitleTextBlock))
	{
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	ContentScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("CS_HelpScroll"));
	ContentScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
	if (UVerticalBoxSlot* ScrollSlot = PanelColumn->AddChildToVerticalBox(ContentScrollBox))
	{
		// 条目可能超出面板高度，滚动区吃掉剩下的全部空间
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ScrollSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}

	ContentBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CS_HelpContent"));
	ContentScrollBox->AddChild(ContentBox);

	UTextBlock* FooterTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FooterTextBlock"));
	FooterTextBlock->SetText(FText::FromString(TEXT("按 P 关闭帮助")));
	FooterTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 16));
	FooterTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.6f)));
	FooterTextBlock->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* FooterSlot = PanelColumn->AddChildToVerticalBox(FooterTextBlock))
	{
		FooterSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
	}
}
