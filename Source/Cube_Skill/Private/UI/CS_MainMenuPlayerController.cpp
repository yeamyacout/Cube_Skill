#include "UI/CS_MainMenuPlayerController.h"

#include "Camera/CameraActor.h"
#include "EngineUtils.h"   // TActorIterator
#include "Kismet/GameplayStatics.h"
#include "UI/CS_MainMenuCube.h"
#include "UI/CS_MainMenuWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSMainMenuPC, Log, All);

ACS_MainMenuPlayerController::ACS_MainMenuPlayerController()
{
	// 主菜单没有 Pawn，也不跑行为树 / 移动逻辑，Tick 完全用不上
	PrimaryActorTick.bCanEverTick = false;
}

void ACS_MainMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 顺序很重要：
	//   1) 先把镜头对准，否则后面几帧会闪一下黑屏
	//   2) 再切输入模式 + 显示鼠标
	//   3) 最后创建控件
	SetupViewTarget();
	CreateMenuWidget();
}

void ACS_MainMenuPlayerController::SetupViewTarget()
{
	// 已经有 Pawn 时（例如误配了 DefaultPawnClass）不要抢它的视角
	if (GetPawn())
	{
		return;
	}

	ACameraActor* TargetCamera = nullptr;

	// 按指定类查；没指定就用 ACameraActor
	TSubclassOf<ACameraActor> SearchClass = CameraActorClass;
	if (!SearchClass)
	{
		SearchClass = ACameraActor::StaticClass();
	}

	for (TActorIterator<ACameraActor> It(GetWorld(), SearchClass); It; ++It)
	{
		TargetCamera = *It;
		break;
	}

	if (!TargetCamera)
	{
		UE_LOG(LogCSMainMenuPC, Error,
			TEXT("关卡里找不到 %s，主菜单会是一片黑。请放一台 CameraActor。"),
			*SearchClass->GetName());
		return;
	}

	// BlendTime=0：直接切，没有过渡。主菜单用不着平滑运镜。
	SetViewTargetWithBlend(TargetCamera, 0.f);
}

void ACS_MainMenuPlayerController::CreateMenuWidget()
{
	if (!MainMenuWidgetClass)
	{
		UE_LOG(LogCSMainMenuPC, Error, TEXT("MainMenuWidgetClass 未指定，主菜单不会显示"));
		return;
	}

	MenuWidget = CreateWidget<UCS_MainMenuWidget>(this, MainMenuWidgetClass);
	if (!MenuWidget)
	{
		UE_LOG(LogCSMainMenuPC, Error, TEXT("创建主菜单控件失败"));
		return;
	}

	// 把关卡里的方块交给控件：控件靠它响应拖拽
	ACS_MainMenuCube* Cube = nullptr;

	TSubclassOf<ACS_MainMenuCube> CubeClass = PreviewCubeClass;
	if (!CubeClass)
	{
		CubeClass = ACS_MainMenuCube::StaticClass();
	}

	for (TActorIterator<ACS_MainMenuCube> It(GetWorld(), CubeClass); It; ++It)
	{
		Cube = *It;
		break;
	}

	if (Cube)
	{
		MenuWidget->SetPreviewCube(Cube);
	}
	else
	{
		UE_LOG(LogCSMainMenuPC, Warning,
			TEXT("关卡里没有找到方块（%s），拖拽不会有反应"),
			*CubeClass->GetName());
	}

	// 必须在 AddToViewport 之前：Slate 控件在这一步创建，之后改 bIsFocusable 不会生效。
	// 不设的话 FInputModeUIOnly 会去聚焦一个不可聚焦的控件，日志报
	// "Attempting to focus Non-Focusable widget"。
	MenuWidget->SetIsFocusable(true);
	MenuWidget->AddToViewport(/*ZOrder=*/0);

	// 输入模式放在 AddToViewport 之后：焦点目标必须已经挂到视口上才有效。
	// UIOnly = 鼠标事件全部给界面，不会漏到游戏输入里。
	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(MenuWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);
	SetShowMouseCursor(true);
}
