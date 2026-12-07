// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_HelpWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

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
		TEXT("WASD 移动，空格跳跃，移动鼠标转动视角。"));

	AddSectionText(TEXT("丢出方块（鼠标左键）"),
		TEXT("左键朝准心方向丢出手中的方块。方块可以把敌人推开，但不会直接击杀，"
			 "需要靠推挤、地形或其他效果处理敌人。"));

	AddSectionText(TEXT("方块自动飞回"),
		TEXT("方块撞到墙、或者离玩家太远时，会自动飞回手中。"
			 "同一时间只能有一个方块在外面，回收之后才能再丢。"));

	AddSectionText(TEXT("切换能力方块（1 / 2 / 3）"),
		TEXT("1 = 火，2 = 雷电，3 = 自然。按 T 在「基础方块」和「上次选中的能力方块」之间来回切换。"
			 "右下角的方块图标显示当前拥有的能力，颜色对应能力种类。"));

	AddSectionText(TEXT("旋转方块（Q / E）"),
		TEXT("Q 向前翻 90°，E 向右翻 90°。方块朝向决定能力从哪一面释放，"
			 "选中能力时对应的一面会显示粒子特效。"));

	AddSectionText(TEXT("击杀夺取能力"),
		TEXT("击败敌人可以夺取它的能力，被夺取的能力按方块颜色区分。"
			 "也可以直接走进场景里的能力拾取物取得能力。"));

	AddSectionText(TEXT("雷电瞬移（F）"),
		TEXT("当前方块是雷电方块时，按 F 瞬移到方块所在位置。"));

	AddSectionText(TEXT("检查点"),
		TEXT("走进检查点范围会记录复活位置，死亡后从最近的检查点复活。"
			 "站在检查点里会出现提示，按提示的按键可以恢复生命。"));

	AddSectionText(TEXT("界面说明"),
		TEXT("P 打开 / 关闭这份帮助（打开时游戏暂停），ESC 打开暂停菜单。"));

	return Result;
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
	TArray<FCSHelpSection> FallbackSections;
	const TArray<FCSHelpSection>* Source = &Sections;
	if (Source->Num() == 0)
	{
		FallbackSections = MakeDefaultSections();
		Source = &FallbackSections;
	}

	for (const FCSHelpSection& Section : *Source)
	{
		if (!Section.Title.IsEmpty())
		{
			UTextBlock* SectionTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			SectionTitle->SetText(Section.Title);
			SectionTitle->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 20));
			SectionTitle->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.84f, 0.36f, 1.f)));

			if (UVerticalBoxSlot* TitleSlot = ContentBox->AddChildToVerticalBox(SectionTitle))
			{
				TitleSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 4.f));
			}
		}

		if (!Section.Body.IsEmpty())
		{
			UTextBlock* SectionBody = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			SectionBody->SetText(Section.Body);
			SectionBody->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 17));
			SectionBody->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.9f)));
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
	RootOverlay->AddChildToOverlay(DimBackground);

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

	TitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleTextBlock"));
	TitleTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 28));
	TitleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	TitleTextBlock->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* TitleSlot = PanelColumn->AddChildToVerticalBox(TitleTextBlock))
	{
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	ContentScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ContentScrollBox"));
	ContentScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
	if (UVerticalBoxSlot* ScrollSlot = PanelColumn->AddChildToVerticalBox(ContentScrollBox))
	{
		// 条目可能超出面板高度，滚动区吃掉剩下的全部空间
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ScrollSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}

	ContentBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ContentBox"));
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
