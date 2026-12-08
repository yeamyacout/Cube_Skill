// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_AbilityTipWidget.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSAbilityTip, Log, All);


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


void UCS_AbilityTipWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 控件树为空时自动搭一套默认布局，
	// 这样"新建一个继承本类的空 WBP"就能直接用，不用手动拖控件。
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	// 没指定按键时默认 Tab
	if (!CloseKey.IsValid())
	{
		CloseKey = EKeys::Tab;
	}

	RefreshContent();
}


void UCS_AbilityTipWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// ---------- 根画布 ----------
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	// ---------- 居中卡片：半透明深色底，四周留白 ----------
	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TipCard"));
	Card->SetBrushColor(FLinearColor(0.05f, 0.05f, 0.08f, 0.92f));
	Card->SetPadding(FMargin(28.f));

	if (UCanvasPanelSlot* CardSlot = Root->AddChildToCanvas(Card))
	{
		// 锚点居中，固定大小，不随分辨率拉伸
		CardSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		CardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		CardSlot->SetPosition(FVector2D(0.f, 0.f));
		CardSlot->SetAutoSize(false);
		CardSlot->SetSize(FVector2D(720.f, 340.f));
	}

	// ---------- 卡片内竖向排列 ----------
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TipColumn"));
	Card->SetContent(Column);

	// 图标行：图标 + 标题并排
	UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderRow"));
	Column->AddChildToVerticalBox(HeaderRow);

	// 64x64 固定尺寸的图标位。图标资产还没做时，RefreshContent 会把它染成能力代表色，
	// 所以留一个可见的方块比留空更好认。
	USizeBox* IconSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("IconSize"));
	IconSize->SetWidthOverride(64.f);
	IconSize->SetHeightOverride(64.f);

	IconImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("IconImage"));
	IconSize->AddChild(IconImage);

	if (UHorizontalBoxSlot* IconSlot = HeaderRow->AddChildToHorizontalBox(IconSize))
	{
		IconSlot->SetPadding(FMargin(0.f, 0.f, 18.f, 0.f));
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}

	// 标题：能力名
	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
	{
		FSlateFontInfo TitleFont = TitleText->GetFont();
		TitleFont.Size = 32;
		TitleText->SetFont(TitleFont);
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		TitleText->SetText(FText::FromString(TEXT("能力名")));

		UHorizontalBoxSlot* TitleSlot = HeaderRow->AddChildToHorizontalBox(TitleText);
		TitleSlot->SetVerticalAlignment(VAlign_Center);
		TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	// 分隔留白
	USpacer* Spacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("Spacer"));
	Spacer->SetSize(FVector2D(1.f, 20.f));
	Column->AddChildToVerticalBox(Spacer);

	// 正文：用法说明，自动换行
	DescText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DescText"));
	{
		FSlateFontInfo DescFont = DescText->GetFont();
		DescFont.Size = 20;
		DescText->SetFont(DescFont);
		DescText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.85f, 0.85f, 1.f)));
		DescText->SetAutoWrapText(true);
		DescText->SetText(FText::FromString(TEXT("能力用法说明")));

		UVerticalBoxSlot* DescSlot = Column->AddChildToVerticalBox(DescText);
		DescSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		DescSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	// 底部提示：告诉玩家怎么关
	UTextBlock* Hint = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HintText"));
	{
		FSlateFontInfo HintFont = Hint->GetFont();
		HintFont.Size = 16;
		Hint->SetFont(HintFont);
		Hint->SetColorAndOpacity(FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f, 1.f)));
		Hint->SetText(FText::FromString(TEXT("按 Tab 关闭")));

		UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(Hint);
		HintSlot->SetHorizontalAlignment(HAlign_Right);
		HintSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}
}


void UCS_AbilityTipWidget::NativeDestruct()
{
	Super::NativeDestruct();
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

	// 正文：按能力编号查蓝图里配的说明
	if (DescText)
	{
		DescText->SetText(ResolveDescription());
	}

	// 图标：软引用，这里才真正加载
	if (IconImage)
	{
		if (UTexture2D* Tex = Ability->Icon.LoadSynchronous())
		{
			IconImage->SetBrushFromTexture(Tex, /*bMatchSize=*/false);
		}

		// 图标还没做时至少染成能力代表色，比留空好看
		IconImage->SetColorAndOpacity(Ability->Color);
	}

	UE_LOG(LogCSAbilityTip, Log, TEXT("[能力说明] 展示能力 %s（编号 %d）"),
		*GetNameSafe(Ability), Ability->GetAbilityNumber());
}


FText UCS_AbilityTipWidget::ResolveDescription() const
{
	if (!IsValid(Ability))
	{
		return FText::GetEmpty();
	}

	// 按能力编号取对应文案；没填返回空，界面会显示成空白正文
	switch (Ability->GetAbilityNumber())
	{
	case 1:
		return FireDescription;
	case 2:
		return LightningDescription;
	case 3:
		return NatureDescription;
	default:
		UE_LOG(LogCSAbilityTip, Warning,
			TEXT("[能力说明] 能力编号 %d 超出 1~3，没有对应文案"),
			Ability->GetAbilityNumber());
		return FText::GetEmpty();
	}
}


FReply UCS_AbilityTipWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 只认关闭键，其余按键不拦截，避免把 WASD 吃掉
	if (CloseKey.IsValid() && InKeyEvent.GetKey() == CloseKey)
	{
		CloseTip();
		return FReply::Handled();
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}


void UCS_AbilityTipWidget::CloseTip()
{
	UE_LOG(LogCSAbilityTip, Log, TEXT("[能力说明] 关闭"));

	RemoveFromParent();
}
