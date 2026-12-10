// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_InteractPromptWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"
#include "UI/CS_UIFantasy.h"
#include "Widgets/SWidget.h"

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

	// 检查点是"人走近就新建一个提示"，所以每次出场都播一遍缓入
	PlayIntro();
}


void UCS_InteractPromptWidget::NativeDestruct()
{
	if (bIntroPlaying && IntroTimerHandle.IsValid())
	{
		if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SlateWidget->UnRegisterActiveTimer(IntroTimerHandle.ToSharedRef());
		}
	}
	IntroTimerHandle.Reset();
	bIntroPlaying = false;

	Super::NativeDestruct();
}


void UCS_InteractPromptWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// 根：铺满屏幕的 Overlay，把提示条压在上方居中。
	// 放头顶而不是屏幕下方，是因为下方被血条和交互键位占了，
	// 玩家视线又主要在看前方，抬头一眼就能看到。
	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("PromptRoot"));
	WidgetTree->RootWidget = Root;
	// 提示不锁输入：整层不参与命中，玩家的鼠标点击照常进游戏
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	// 半透明黑底：提示出现时把场景压暗，金色文字才有对比；
	// 用 SelfHitTestInvisible 是让点击穿透，不影响继续操作
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptDim"));
	Dim->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.5f));
	Dim->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	// OverlaySlot 默认左上对齐，不 Fill 就只有 0 大小、根本看不见
	if (UOverlaySlot* DimSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(Dim)))
	{
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	USizeBox* SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PromptSizeBox"));
	SizeBox->SetHeightOverride(64.f);

	if (UOverlaySlot* RootSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(SizeBox)))
	{
		RootSlot->SetHorizontalAlignment(HAlign_Center);
		RootSlot->SetVerticalAlignment(VAlign_Top);
		RootSlot->SetPadding(FMargin(0.f, 96.f, 0.f, 0.f));
	}

	// 金边 + 深色底：和帮助、能力说明同一套皮肤，不再是裸文字条
	UBorder* GoldFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptGoldFrame"));
	GoldFrame->SetBrushColor(CS::UI::Gold());
	GoldFrame->SetPadding(FMargin(2.f));
	SizeBox->AddChild(GoldFrame);

	PromptCard = GoldFrame;

	UBorder* CardBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptCard"));
	CardBackground->SetBrushColor(CS::UI::DarkCard());
	CardBackground->SetPadding(FMargin(30.f, 12.f));
	GoldFrame->SetContent(CardBackground);

	PromptTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PromptText"));
	if (PromptTextBlock)
	{
		// 换字体：跟其它界面同一套（有主题字体就用主题字体），金色加描边
		PromptTextBlock->SetFont(CS::UI::MakeFont(24, /*bTitle=*/false, /*bOutline=*/true));
		PromptTextBlock->SetColorAndOpacity(FSlateColor(CS::UI::Gold()));
		PromptTextBlock->SetJustification(ETextJustify::Center);
		CardBackground->SetContent(PromptTextBlock);
	}
}


void UCS_InteractPromptWidget::PlayIntro()
{
	if (!IsValid(PromptCard) || !WidgetTree)
	{
		return;
	}

	PromptCard->SetRenderOpacity(0.f);
	PromptCard->SetRenderTranslation(FVector2D(0.f, IntroOffsetY));

	IntroElapsed = 0.f;
	bIntroPlaying = true;

	if (IntroTimerHandle.IsValid())
	{
		return;
	}

	// 世界可能被别的界面暂停；用 Slate 的活动计时器（真时间）才不会被冻住
	if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
	{
		IntroTimerHandle = SlateWidget->RegisterActiveTimer(0.f,
			FWidgetActiveTimerDelegate::CreateUObject(this, &UCS_InteractPromptWidget::HandleIntroTimer));
	}
}


EActiveTimerReturnType UCS_InteractPromptWidget::HandleIntroTimer(double InCurrentTime, float InDeltaTime)
{
	(void)InCurrentTime;

	if (!bIntroPlaying || !IsValid(PromptCard))
	{
		return EActiveTimerReturnType::Stop;
	}

	IntroElapsed += InDeltaTime;
	const float Alpha = FMath::Clamp(IntroElapsed / IntroDuration, 0.f, 1.f);

	// ease-out：上面落下来，起步快、落定稳
	const float Eased = 1.f - FMath::Pow(1.f - Alpha, 3.f);

	PromptCard->SetRenderOpacity(Eased);
	PromptCard->SetRenderTranslation(FVector2D(0.f, (1.f - Eased) * IntroOffsetY));

	if (Alpha >= 1.f)
	{
		bIntroPlaying = false;
		return EActiveTimerReturnType::Stop;
	}

	return EActiveTimerReturnType::Continue;
}


void UCS_InteractPromptWidget::SetPromptText(const FText& InText)
{
	PromptText = InText;

	if (PromptTextBlock)
	{
		PromptTextBlock->SetText(InText);
	}
}
