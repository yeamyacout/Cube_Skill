#include "UI/CS_MainMenuWidget.h"

#include "Components/Button.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"   // EKeys::LeftMouseButton
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Player/CS_GameInstance.h"
#include "UI/CS_MainMenuCube.h"
#include "UI/CS_MainMenuPlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSMainMenu, Log, All);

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
}

void UCS_MainMenuWidget::NativeDestruct()
{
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
