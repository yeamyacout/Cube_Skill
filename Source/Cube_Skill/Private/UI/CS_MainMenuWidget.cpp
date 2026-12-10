#include "UI/CS_MainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"   // EKeys::LeftMouseButton
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Player/CS_GameInstance.h"
#include "Types/SlateEnums.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "UI/CS_MainMenuCube.h"
#include "UI/CS_UIFantasy.h"
#include "UI/CS_MainMenuPlayerController.h"
#include "Widgets/SWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSMainMenu, Log, All);

namespace
{
	/** Child 是否在 Parent 的子树里（用来确认拖拽热区没有把按钮包进去） */
	bool IsDescendantOf(const UWidget* Child, const UWidget* Parent)
	{
		if (!Child || !Parent)
		{
			return false;
		}

		for (const UWidget* Current = Child->GetParent(); Current; Current = Current->GetParent())
		{
			if (Current == Parent)
			{
				return true;
			}
		}

		return false;
	}
}

void UCS_MainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 按钮事件在 NativeOnInitialized 绑定而不是 NativeConstruct：
	// NativeConstruct 每次被重新加进视口都会再跑一次，容易重复 AddDynamic。
	// （控件只创建一次，所以这里绑一次就够）
	if (StartButton)
	{
		StartButton->OnClicked.AddDynamic(this, &UCS_MainMenuWidget::HandleStartClicked);
	}
	else
	{
		UE_LOG(LogCSMainMenu, Error, TEXT("WBP 里缺少名为 StartButton 的按钮"));
	}

	if (QuitButton)
	{
		QuitButton->OnClicked.AddDynamic(this, &UCS_MainMenuWidget::HandleQuitClicked);
	}
	else
	{
		UE_LOG(LogCSMainMenu, Error, TEXT("WBP 里缺少名为 QuitButton 的按钮"));
	}

	// 主菜单的按钮在蓝图里绑了事件（StartButton_1 = 最终试炼），不能重建树，
	// 只做样式统一：文字字体/颜色、按钮底色。
	// 设计器预览里不套皮肤，避免打开 WBP 就把资产改脏。
	if (!IsDesignTime())
	{
		CS::UI::ApplySkinToTree(WidgetTree);
		AddMenuTitle();

		// 记下需要校正尺寸的按钮：布局跑完第一帧后按实际大小补缩放
		MenuButtons.Reset();
		if (IsValid(StartButton))
		{
			MenuButtons.Add(StartButton);
		}
		if (IsValid(QuitButton))
		{
			MenuButtons.Add(QuitButton);
		}
		if (WidgetTree)
		{
			if (UButton* TrialButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartButton_1"))))
			{
				MenuButtons.Add(TrialButton);
				TrialMenuButton = TrialButton;
			}
		}

		// 「最终试炼」按钮只有在"从地图3光圈进过一次试炼"之后才出现：
		// 首次通关后走光圈 → 解锁；之后主菜单就能直接进，不用再跑一遍流程。
		if (UButton* TrialButton = TrialMenuButton.Get())
		{
			const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
			const bool bUnlocked = GI && GI->IsTrialUnlocked();

			TrialButton->SetVisibility(bUnlocked
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);

			UE_LOG(LogCSMainMenu, Log, TEXT("[主菜单] 最终试炼按钮：%s"),
				bUnlocked ? TEXT("已解锁，显示") : TEXT("未走过光圈，隐藏"));
		}

		// 拖拽热区只是一块"标记范围"的视觉控件，本身不该吃鼠标事件：
		// 它一旦参与命中，盖在下面的按钮 / 文字 UI 就永远点不到。
		// 设成 HitTestInvisible = 自己和子级都不参与命中，点击会穿透到下层。
		// 前提是它没把按钮包进子树，否则按钮也会一起失效。
		if (IsValid(DragArea))
		{
			bool bDragAreaContainsButton = false;
			for (const TWeakObjectPtr<UButton>& WeakButton : MenuButtons)
			{
				if (IsDescendantOf(WeakButton.Get(), DragArea))
				{
					bDragAreaContainsButton = true;
					break;
				}
			}

			if (bDragAreaContainsButton)
			{
				UE_LOG(LogCSMainMenu, Warning,
					TEXT("[主菜单] 拖拽热区 %s 包住了按钮，不能改成点击穿透，请检查 WBP 层级"),
					*DragArea->GetName());
			}
			else
			{
				DragArea->SetVisibility(ESlateVisibility::HitTestInvisible);
				UE_LOG(LogCSMainMenu, Log, TEXT("[主菜单] 拖拽热区 %s 已改为点击穿透"),
					*DragArea->GetName());
			}
		}
	}
}

void UCS_MainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 等第一帧真正排完版再校正尺寸：这时 WBP 的 CanvasPanel 槽位才算出了最终大小
	if (!bSizeAdjusted)
	{
		if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SizeTimerHandle = SlateWidget->RegisterActiveTimer(0.f,
				FWidgetActiveTimerDelegate::CreateUObject(this, &UCS_MainMenuWidget::HandleEnsureButtonSize));
		}
	}
}


void UCS_MainMenuWidget::AddMenuTitle()
{
	if (bTitleAdded || !WidgetTree)
	{
		return;
	}

	UPanelWidget* RootPanel = Cast<UPanelWidget>(WidgetTree->RootWidget);
	if (!RootPanel)
	{
		return;
	}

	// 标题只在运行时补，不写进 WBP 资产：编辑器没开也能加字
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(), TEXT("CS_MenuTitle"));
	Title->SetText(FText::FromString(TEXT("神骸魔方")));
	Title->SetFont(CS::UI::MakeFont(96, /*bTitle=*/true, /*bOutline=*/true));
	Title->SetColorAndOpacity(FSlateColor(CS::UI::Gold()));
	Title->SetJustification(ETextJustify::Center);
	// 标题只是美术字，不参与命中，避免刚好挡住下面的点击
	Title->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(RootPanel))
	{
		// 顶部居中：锚点定在画布宽 50%、高 14% 处，自动按文字大小撑开
		if (UCanvasPanelSlot* TitleSlot = Canvas->AddChildToCanvas(Title))
		{
			TitleSlot->SetAnchors(FAnchors(0.5f, 0.14f));
			TitleSlot->SetAlignment(FVector2D(0.5, 0.5));
			TitleSlot->SetPosition(FVector2D::ZeroVector);
			TitleSlot->SetAutoSize(true);
		}
	}
	else
	{
		RootPanel->AddChild(Title);
	}

	bTitleAdded = true;
}


EActiveTimerReturnType UCS_MainMenuWidget::HandleEnsureButtonSize(double InCurrentTime, float InDeltaTime)
{
	(void)InCurrentTime;
	(void)InDeltaTime;

	++SizeAttempts;

	// 目标尺寸（设计单位）：和 CS_UIFantasy 里的下限保持一致
	const FVector2D TargetSize(640.0, 140.0);

	// 第一阶段：先把按钮的槽位尺寸改成目标大小。
	// 这一步是"布局层面"的放大，字是重新排版出来的，不会糊；
	// 渲染缩放只是最后兜底，能不用就不用。
	if (!bLayoutForced)
	{
		// 等根布局真正排出尺寸再动坐标：第一帧几何可能全是 0，
		// 拿它做排序/换算会把按钮顺序搞乱
		const FGeometry& RootGeometry = GetCachedGeometry();
		if (RootGeometry.GetLocalSize().X <= 1.0)
		{
			return EActiveTimerReturnType::Continue;
		}

		bLayoutForced = true;

		// 固定顺序：开始游戏 → 最终试炼 → 退出游戏。
		// 绝对不能按"当前 Y 排序"：第一帧几何不稳定时排序结果会变，
		// 表现就是开始/退出两个按钮的功能对调（之前踩过）。
		TArray<UButton*> OrderedButtons;
		auto AddIfVisible = [&OrderedButtons](UButton* InButton)
		{
			if (IsValid(InButton) && InButton->GetVisibility() != ESlateVisibility::Collapsed)
			{
				OrderedButtons.Add(InButton);
			}
		};
		AddIfVisible(StartButton);
		AddIfVisible(TrialMenuButton.Get());
		AddIfVisible(QuitButton);

		// 尺寸：画布槽统一到目标大小；竖排槽放开高度并留间距
		for (UButton* Button : OrderedButtons)
		{
			if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Button->Slot))
			{
				CanvasSlot->SetAutoSize(false);
				CanvasSlot->SetSize(TargetSize);
			}
			else if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(Button->Slot))
			{
				VerticalSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
				VerticalSlot->SetPadding(FMargin(0.f, 24.f));
			}
		}

		// 只有全部是画布槽时才接管坐标；混排就交给各自的槽位
		bool bAllCanvas = OrderedButtons.Num() > 0;
		for (UButton* Button : OrderedButtons)
		{
			if (!Cast<UCanvasPanelSlot>(Button->Slot))
			{
				bAllCanvas = false;
				break;
			}
		}

		if (bAllCanvas)
		{
			const double RootLocalWidth = RootGeometry.GetLocalSize().X;
			const double ScreenPerLocal = RootGeometry.GetAbsoluteSize().X / RootLocalWidth;
			const double RootCenterX = RootGeometry.GetAbsolutePosition().X
				+ RootGeometry.GetAbsoluteSize().X * 0.5;

			// 横向保留各自原来的中心：右侧有方块展示，整列硬居中会压到方块
			TArray<double> Offsets;
			Offsets.Reserve(OrderedButtons.Num());
			for (UButton* Button : OrderedButtons)
			{
				const FGeometry& ButtonGeometry = Button->GetCachedGeometry();
				const double ButtonCenterX = ButtonGeometry.GetAbsolutePosition().X
					+ ButtonGeometry.GetAbsoluteSize().X * 0.5;

				Offsets.Add((ButtonCenterX - RootCenterX)
					/ FMath::Max(ScreenPerLocal, KINDA_SMALL_NUMBER));
			}

			constexpr double ButtonGap = 36.0;
			const double HalfCount = (OrderedButtons.Num() - 1) * 0.5;

			for (int32 Index = 0; Index < OrderedButtons.Num(); ++Index)
			{
				if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(OrderedButtons[Index]->Slot))
				{
					CanvasSlot->SetAnchors(FAnchors(0.5f, 0.5f));
					CanvasSlot->SetAlignment(FVector2D(0.5, 0.5));
					CanvasSlot->SetPosition(FVector2D(
						Offsets[Index],
						(Index - HalfCount) * (TargetSize.Y + ButtonGap)));
					CanvasSlot->SetSize(TargetSize);
					CanvasSlot->SetAutoSize(false);
				}
			}
		}

		return EActiveTimerReturnType::Continue;
	}

	// 第二阶段：重新量一次。槽位没吃住（比如按钮的父级把尺寸又压回去）才退回渲染缩放
	bool bAllMeasured = true;
	for (const TWeakObjectPtr<UButton>& WeakButton : MenuButtons)
	{
		const UButton* Button = WeakButton.Get();
		if (!IsValid(Button))
		{
			continue;
		}

		const FVector2D Size = Button->GetCachedGeometry().GetLocalSize();
		if (Size.X <= 1.0 || Size.Y <= 1.0)
		{
			bAllMeasured = false;
			break;
		}
	}

	if (!bAllMeasured && SizeAttempts < 6)
	{
		return EActiveTimerReturnType::Continue;
	}

	bSizeAdjusted = true;

	for (const TWeakObjectPtr<UButton>& WeakButton : MenuButtons)
	{
		UButton* Button = WeakButton.Get();
		if (!IsValid(Button))
		{
			continue;
		}

		const FGeometry& Geometry = Button->GetCachedGeometry();
		const FVector2D ActualSize = Geometry.GetLocalSize();
		const FVector2D ScreenPos = Geometry.GetAbsolutePosition();

		UE_LOG(LogCSMainMenu, Log, TEXT("[主菜单] 按钮 %s 实际尺寸 %.0fx%.0f 位置 (%.0f, %.0f)"),
			*Button->GetName(), ActualSize.X, ActualSize.Y, ScreenPos.X, ScreenPos.Y);

		if (ActualSize.X <= 1.0 || ActualSize.Y <= 1.0)
		{
			continue;
		}

		if (ActualSize.X < TargetSize.X * 0.95 || ActualSize.Y < TargetSize.Y * 0.95)
		{
			const double ScaleX = TargetSize.X / ActualSize.X;
			const double ScaleY = TargetSize.Y / ActualSize.Y;
			const double Scale = FMath::Clamp(FMath::Min(ScaleX, ScaleY), 1.0, 2.5);

			Button->SetRenderTransformPivot(FVector2D(0.5, 0.5));
			Button->SetRenderScale(FVector2D(Scale, Scale));

			UE_LOG(LogCSMainMenu, Log, TEXT("[主菜单] 按钮 %s 槽位没吃住，退回渲染缩放 x%.2f（文字会略糊）"),
				*Button->GetName(), Scale);
		}
	}

	return EActiveTimerReturnType::Stop;
}


void UCS_MainMenuWidget::NativeDestruct()
{
	if (SizeTimerHandle.IsValid() && !bSizeAdjusted)
	{
		if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget())
		{
			SlateWidget->UnRegisterActiveTimer(SizeTimerHandle.ToSharedRef());
		}
	}
	SizeTimerHandle.Reset();

	if (StartButton)
	{
		StartButton->OnClicked.RemoveDynamic(this, &UCS_MainMenuWidget::HandleStartClicked);
	}

	if (QuitButton)
	{
		QuitButton->OnClicked.RemoveDynamic(this, &UCS_MainMenuWidget::HandleQuitClicked);
	}

	Super::NativeDestruct();
}

void UCS_MainMenuWidget::SetPreviewCube(ACS_MainMenuCube* InCube)
{
	PreviewCube = InCube;
}

bool UCS_MainMenuWidget::IsInsideDragArea(const FVector2f& ScreenPos) const
{
	// 没配热区就当全屏可拖，方便先跑起来再调布局
	if (!DragArea)
	{
		return true;
	}

	// GetCachedGeometry 是控件这一帧的最终几何（含 DPI 缩放与父级变换），
	// 所以拿它做 IsUnderLocation 才是屏幕上真正看到的范围。
	return DragArea->GetCachedGeometry().IsUnderLocation(ScreenPos);
}

FReply UCS_MainMenuWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	const FVector2f ScreenPos = InMouseEvent.GetScreenSpacePosition();

	// 落点在按钮上就不要开始拖拽：按钮自己会处理这次点击，
	// 这里再抢会把"点按钮"变成"拖方块"。
	for (const TWeakObjectPtr<UButton>& WeakButton : MenuButtons)
	{
		const UButton* Button = WeakButton.Get();
		if (IsValid(Button) && Button->GetCachedGeometry().IsUnderLocation(ScreenPos))
		{
			return FReply::Unhandled();
		}
	}

	// 只在按下这一刻判断一次是否在热区内。
	// 不能在拖拽过程中每帧判断：鼠标拖出热区后 OnMouseMove 依然会被送到本控件
	// （因为捕获了鼠标），但一旦离开就判定失败，方块会直接卡住不动。
	// 也不能靠 OnMouseEnter/Leave —— 按住左键时 Slate 不派发这两个事件。
	if (!IsInsideDragArea(ScreenPos))
	{
		return FReply::Unhandled();
	}

	bDragging = true;
	LastMousePos = ScreenPos;

	if (ACS_MainMenuCube* Cube = PreviewCube.Get())
	{
		Cube->SetDragging(true);
	}

	// 必须捕获鼠标：不捕获的话，指针移出控件范围后就不再收到 OnMouseMove，
	// 表现为"拖到边缘就断"。返回值必须是 Handled，否则后面的事件也不会来。
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UCS_MainMenuWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}

	const FVector2f ScreenPos = InMouseEvent.GetScreenSpacePosition();
	const FVector2f Delta = ScreenPos - LastMousePos;
	LastMousePos = ScreenPos;

	if (Delta.IsNearlyZero())
	{
		return FReply::Handled();
	}

	if (ACS_MainMenuCube* Cube = PreviewCube.Get())
	{
		// FVector2f → FVector2D：方块那边对外用蓝图标准类型，方便以后从蓝图调
		Cube->ApplyDrag(FVector2D(Delta));
	}

	return FReply::Handled();
}

FReply UCS_MainMenuWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bDragging)
	{
		return FReply::Unhandled();
	}

	bDragging = false;

	if (ACS_MainMenuCube* Cube = PreviewCube.Get())
	{
		Cube->SetDragging(false);
	}

	// 与按下时的 CaptureMouse 成对出现，不放会把鼠标"锁"在控件上，
	// 之后连按钮都点不到。
	return FReply::Handled().ReleaseMouseCapture();
}

void UCS_MainMenuWidget::HandleStartClicked()
{
	if (bStartCommitted)
	{
		return;
	}

	if (StartLevelName.IsNone())
	{
		UE_LOG(LogCSMainMenu, Error, TEXT("StartLevelName 未设置，无法开始游戏"));
		return;
	}

	bStartCommitted = true;
	if (StartButton)
	{
		StartButton->SetIsEnabled(false);
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (bResetProgressOnStart)
		{
			// 新游戏：清掉上一次的玩家状态、关卡敌人快照、Boss 击杀记录，
			// 否则会带着上次的血量 / 已解锁方块 / 已死 Boss 进关。
			GI->ClearPlayerState();
			GI->ClearLevelEnemyInitStates();
			GI->ClearKilledEnemies();
			// 读档点也要清：否则上一局的读档点位置会残留在新游戏里
			GI->ClearCheckpoint();
		}

		// 进关后自动弹一次帮助：标记放在 GameInstance 上，
		// 因为过场结束后 PlayerController 会被销毁重建，只有它能跨过切关。
		if (bShowHelpOnStart)
		{
			GI->SetPendingHelpPopup(true);
		}
	}

	// 先演铁栅升起、镜头推进。找不到铁栅时控制器返回 false，马上切关。
	if (ACS_MainMenuPlayerController* PC = Cast<ACS_MainMenuPlayerController>(GetOwningPlayer()))
	{
		if (PC->PlayStartGateSequence(this))
		{
			// 菜单盖住画面的话，升起和推镜头都看不见。
			SetVisibility(ESlateVisibility::Collapsed);
			return;
		}
	}

	CommitStartTravel();
}

void UCS_MainMenuWidget::CommitStartTravel()
{
	if (bTravelStarted)
	{
		return;
	}
	bTravelStarted = true;

	UE_LOG(LogCSMainMenu, Log, TEXT("开始游戏 -> %s"), *StartLevelName.ToString());

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		// 走统一的加载流程：黑屏 + 进度条 + 异步预加载，避免进关卡前卡住几秒。
		// 注意不要再用 ClientSetCameraFade(bHoldWhenFinished=true)：
		// 那样会在新关卡里留下永久黑屏（没人负责淡入）。
		GI->TravelToLevel(StartLevelName.ToString());
		return;
	}

	// GameInstance 不是 CS_GameInstance 时的兜底：直接切关，没有加载界面
	UE_LOG(LogCSMainMenu, Warning, TEXT("GameInstance 不是 CS_GameInstance，直接切关（无加载界面）"));
	UGameplayStatics::OpenLevel(this, StartLevelName);
}

void UCS_MainMenuWidget::StartTrialLevel()
{
	if (TrialLevelName.IsNone())
	{
		UE_LOG(LogCSMainMenu, Error, TEXT("TrialLevelName 未设置，无法进入试炼"));
		return;
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		// 和开始游戏一致的清进度逻辑：试炼关是独立挑战，
		// 不应带着上一局的存档和击杀记录进去。
		GI->ClearPlayerState();
		GI->ClearLevelEnemyInitStates();
		GI->ClearKilledEnemies();
		GI->ClearCheckpoint();

		UE_LOG(LogCSMainMenu, Log, TEXT("进入最终试炼 -> %s"), *TrialLevelName.ToString());

		GI->TravelToLevel(TrialLevelName.ToString());
		return;
	}

	UE_LOG(LogCSMainMenu, Warning, TEXT("GameInstance 不是 CS_GameInstance，直接切关（无加载界面）"));
	UGameplayStatics::OpenLevel(this, TrialLevelName);
}


void UCS_MainMenuWidget::HandleQuitClicked(){
	// PIE 下引擎会拒绝退出编辑器并打日志，这是故意保护，打包后才真正生效
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, /*bIgnorePlatformRestrictions=*/false);
}
