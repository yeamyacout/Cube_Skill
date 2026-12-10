// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_SimpleTipWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/PlatformTime.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Player/CS_PlayerController.h"
#include "Types/SlateEnums.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "UI/CS_UIFantasy.h"
#include "Widgets/SWidget.h"

namespace
{
	/** 淡入时长（秒） */
	constexpr float FadeInDuration = 0.30f;

	/** 淡入时向上浮动的距离（px） */
	constexpr float FadeInOffsetY = 26.f;
}


void UCS_SimpleTipWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 必须在 AddToViewport 之前设置：Slate 控件是在那一步创建的，
	// 之后再改 bIsFocusable 不会生效，键盘事件就收不到。
	SetIsFocusable(true);
}


void UCS_SimpleTipWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 纯 C++ 使用（没有 WBP 设计器树）且关掉了奇幻布局时，才走老兜底。
	// 奇幻布局在 RebuildWidget 里已经建好，这里不会再进。
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	// 文案可能在建布局之前就通过 SetText 塞进来了，统一在这里刷一次
	ApplyText();

	if (IsDesignTime())
	{
		return;
	}

	OpenTimeSeconds = FPlatformTime::Seconds();

	// 提示是模态的：暂停世界 + 显示鼠标 + 键盘焦点，和暂停菜单同一套行为。
	// 暂停状态交给控制器统一管理，避免界面被外部移除后世界永远停着。
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		bModalActive = PC->PushModalUI(this);
	}

	// 模态时全屏根节点接住点击（点任意处关闭）；非模态时点击穿透，不影响游戏
	if (RootCanvas)
	{
		RootCanvas->SetVisibility(bModalActive
			? ESlateVisibility::Visible
			: ESlateVisibility::SelfHitTestInvisible);
	}

	StartFadeIn();

	// 世界已暂停，世界计时器不会走；淡入只能靠 Slate 的活动计时器（真时间）
	if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
	{
		ActiveTimerHandle = SlateWidget->RegisterActiveTimer(0.f,
			FWidgetActiveTimerDelegate::CreateUObject(this, &UCS_SimpleTipWidget::HandleActiveTimer));
	}
}


void UCS_SimpleTipWidget::NativeDestruct()
{
	if (bModalActive)
	{
		if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
		{
			PC->PopModalUI(this);
		}
		bModalActive = false;
	}

	// 只有淡入还没结束时才需要手动摘掉：已经 Stop 的计时器由 Slate 自己清理，
	// 再摘一次会拿到失效句柄。
	if (ActiveTimerHandle.IsValid() && bFadingIn)
	{
		if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SlateWidget->UnRegisterActiveTimer(ActiveTimerHandle.ToSharedRef());
		}
	}
	ActiveTimerHandle.Reset();

	Super::NativeDestruct();
}


void UCS_SimpleTipWidget::SetText(const FText& InTitle, const FText& InBody)
{
	// 必须存下来：UITriggerBox 是 CreateWidget 之后、AddToViewport 之前调用的，
	// 那时奇幻布局还没建，光写 TextBlock 会在 RebuildWidget 时丢掉。
	TipTitle = InTitle;
	TipBody = InBody;

	ApplyText();
}


void UCS_SimpleTipWidget::ApplyText()
{
	// 兜底：有的触发盒把整段剧情直接塞进 TipTitle。
	// 标题是 34 号金色大字，185 字铺进去会很难看，所以"没有正文 + 标题超长"时
	// 把它当正文显示。
	const int32 TitleLength = TipTitle.ToString().Len();
	const bool bTitleIsActuallyBody = TipBody.IsEmpty() && TitleLength > 60;

	// 标题为空就折叠：关卡里有些触发盒只配一句正文，留一个默认"提示"很出戏
	if (TitleText)
	{
		const bool bHasTitle = !TipTitle.IsEmpty() && !bTitleIsActuallyBody;
		TitleText->SetVisibility(bHasTitle ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bHasTitle)
		{
			TitleText->SetText(TipTitle);
		}
	}

	if (BodyText)
	{
		const FText& Body = bTitleIsActuallyBody ? TipTitle : TipBody;
		if (!Body.IsEmpty())
		{
			BodyText->SetText(Body);
		}
	}
}


void UCS_SimpleTipWidget::CloseTip()
{
	if (bClosing)
	{
		return;
	}

	bClosing = true;
	bFadingIn = false;

	// 先恢复暂停/输入，再移除自己：移除会走 NativeDestruct，
	// 那里也会兜底恢复一次，双保险不会留下"界面没了但世界还停着"。
	if (bModalActive)
	{
		if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
		{
			PC->PopModalUI(this);
		}
		bModalActive = false;
	}

	RemoveFromParent();
}


void UCS_SimpleTipWidget::StartFadeIn()
{
	// 有卡片就只动卡片；没有（老布局）才退回整个控件
	UWidget* Target = IsValid(AnimatedCard)
		? static_cast<UWidget*>(AnimatedCard.Get())
		: static_cast<UWidget*>(this);

	if (!bFadeIn)
	{
		Target->SetRenderOpacity(1.f);
		Target->SetRenderTranslation(FVector2D::ZeroVector);
		return;
	}

	Target->SetRenderOpacity(0.f);
	Target->SetRenderTranslation(FVector2D(0.f, FadeInOffsetY));
	bFadingIn = true;
	FadeElapsed = 0.f;
}


EActiveTimerReturnType UCS_SimpleTipWidget::HandleActiveTimer(double InCurrentTime, float InDeltaTime)
{
	(void)InCurrentTime; // 只用 DeltaTime，避免 MSVC 的未使用参数警告

	// 弹窗是在 AddToViewport 内部（NativeConstruct）里 PushModalUI 的，
	// 那一刻控件可能还没完全进树，SetKeyboardFocus 会失败。
	// Slate 第一次 tick 时补一次，保证"任意键关闭"真的能收到键。
	if (bModalActive && !bFocusApplied)
	{
		bFocusApplied = true;
		SetKeyboardFocus();
	}

	if (!bFadingIn)
	{
		return EActiveTimerReturnType::Stop;
	}

	FadeElapsed += InDeltaTime;
	const float Alpha = FMath::Clamp(FadeElapsed / FadeInDuration, 0.f, 1.f);

	// ease-out：起步快、收尾稳，比线性更像"浮出来"
	const float Eased = 1.f - FMath::Pow(1.f - Alpha, 3.f);

	UWidget* Target = IsValid(AnimatedCard)
		? static_cast<UWidget*>(AnimatedCard.Get())
		: static_cast<UWidget*>(this);
	Target->SetRenderOpacity(Eased);
	Target->SetRenderTranslation(FVector2D(0.f, (1.f - Eased) * FadeInOffsetY));

	if (Alpha >= 1.f)
	{
		bFadingIn = false;
		return EActiveTimerReturnType::Stop;
	}

	return EActiveTimerReturnType::Continue;
}


TSharedRef<SWidget> UCS_SimpleTipWidget::RebuildWidget()
{
	// 关键时机：此时 WidgetTree 已存在、Slate 还没建，
	// 改 RootWidget 才会真正反映到屏幕上。
	//
	// 必须排除设计器预览（IsDesignTime）：预览时 WidgetTree 就是 WBP 资产自己的树，
	// 在这里重建会把运行时控件写进资产，保存后 WBP 设计器就被污染了。
	const bool bBuiltCppLayout = bUseCppFantasyLayout && !bLayoutBuilt && WidgetTree && !IsDesignTime();
	if (bBuiltCppLayout)
	{
		BuildFantasyLayout();
	}

	TSharedRef<SWidget> Result = Super::RebuildWidget();
	CS::UI::LogRebuildResult(TEXT("剧情提示"), WidgetTree, bBuiltCppLayout);
	return Result;
}


FReply UCS_SimpleTipWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 模态时点任意位置关闭（根节点是 Visible，整屏都能收到）；
	// 非模态时只有卡片区域命中，点场景照常交给游戏。
	if (IsCloseInputBlocked())
	{
		// 开局这 0.25 秒是"刚弹出来"的防误触窗口：把点击吃掉但不关闭
		return FReply::Handled();
	}

	if (bCloseOnClick && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		CloseTip();
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}


FReply UCS_SimpleTipWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 长按产生的重复事件不算"按 P"：玩家跑进来时还按着 W，
	// 键盘自动重复会每秒发几十次，不挡的话提示会瞬间被关掉。
	if (InKeyEvent.IsRepeat() || IsCloseInputBlocked())
	{
		return FReply::Handled();
	}

	// 所有提示统一 P 关闭：和帮助、能力说明、检查点提示保持同一个键，
	// 其他键不响应，避免战斗中误触把剧情提示关了。
	if (InKeyEvent.GetKey() == EKeys::P)
	{
		CloseTip();
		return FReply::Handled();
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}


bool UCS_SimpleTipWidget::IsCloseInputBlocked() const
{
	return FPlatformTime::Seconds() - OpenTimeSeconds < 0.25;
}


void UCS_SimpleTipWidget::BuildFantasyLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	bLayoutBuilt = true;

	// 丢弃设计器里的裸 TextBlock 树（它们是子对象，不会被 GC，只是不再显示）
	WidgetTree->RootWidget = nullptr;

	UOverlay* Root = CS::UI::MakeModalRoot(WidgetTree, TEXT("TipRootCanvas"), 0.58f);
	if (!Root)
	{
		return;
	}

	// 非模态时点击穿透；NativeConstruct 里确认模态后改成 Visible
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RootCanvas = Root;
	WidgetTree->RootWidget = Root;

	USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("TipCardSize"));
	CardSize->SetWidthOverride(CardWidth);
	AnimatedCard = CardSize;

	if (UOverlaySlot* CardSlot = Cast<UOverlaySlot>(Root->AddChildToOverlay(CardSize)))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Center);
		CardSlot->SetVerticalAlignment(VAlign_Center);
		CardSlot->SetPadding(FMargin(24.f));
	}

	// ---------- 卡片外壳 ----------

	UBorder* GoldFrame = CS::UI::MakeGoldFrame(WidgetTree, TEXT("TipGoldFrame"));
	GoldFrame->SetBrushColor(GoldColor);
	CardSize->SetContent(GoldFrame);

	UBorder* CardBackground = CS::UI::MakeCard(WidgetTree, TEXT("TipCardBackground"),
		FMargin(40.f, 28.f, 40.f, 24.f));
	CardBackground->SetBrushColor(CardColor);
	GoldFrame->SetContent(CardBackground);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(), TEXT("TipColumn"));
	CardBackground->SetContent(Column);

	// ---------- 顶部菱形装饰 ----------

	USizeBox* Diamond = CS::UI::MakeDiamond(WidgetTree, TEXT("TipDiamond"));
	if (UVerticalBoxSlot* DiamondSlot = Column->AddChildToVerticalBox(Diamond))
	{
		DiamondSlot->SetHorizontalAlignment(HAlign_Center);
		DiamondSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	// ---------- 标题 ----------

	TitleText = CS::UI::MakeTitle(WidgetTree, TEXT("TipTitleText"),
		FText::FromString(TEXT("提示")), TitleFontSize);
	TitleText->SetColorAndOpacity(FSlateColor(GoldColor));
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(TitleText))
	{
		// 必须 Fill 才能拿到卡片宽度做换行；居中由 Justification 负责
		TitleSlot->SetHorizontalAlignment(HAlign_Fill);
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	// ---------- 分隔线 ----------

	USizeBox* Divider = CS::UI::MakeDivider(WidgetTree, TEXT("TipDivider"));
	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	}

	// ---------- 正文（滚动，解决长剧情溢出） ----------

	USizeBox* BodySize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), TEXT("TipBodySize"));
	BodySize->SetMaxDesiredHeight(MaxBodyHeight);

	UScrollBox* BodyScroll = WidgetTree->ConstructWidget<UScrollBox>(
		UScrollBox::StaticClass(), TEXT("TipBodyScroll"));
	BodyScroll->SetScrollBarVisibility(bShowScrollBar
		? ESlateVisibility::Visible
		: ESlateVisibility::Collapsed);
	BodySize->SetContent(BodyScroll);

	BodyText = CS::UI::MakeBody(WidgetTree, TEXT("TipBodyText"), FText::GetEmpty(), BodyFontSize);
	BodyText->SetColorAndOpacity(FSlateColor(BodyColor));
	BodyScroll->AddChild(BodyText);

	if (UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(BodySize))
	{
		BodySlot->SetPadding(FMargin(0.f));
	}

	// ---------- 底部操作提示 ----------

	UTextBlock* CloseHint = CS::UI::MakeHint(WidgetTree, TEXT("TipCloseHint"),
		FText::FromString(TEXT("按 P 或点击任意处关闭")));
	if (UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(CloseHint))
	{
		HintSlot->SetHorizontalAlignment(HAlign_Center);
		HintSlot->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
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

	if (UCanvasPanelSlot* CardSlot = Cast<UCanvasPanelSlot>(Root->AddChildToCanvas(Card)))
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
