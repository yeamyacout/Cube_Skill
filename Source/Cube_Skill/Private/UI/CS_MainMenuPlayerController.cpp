#include "UI/CS_MainMenuPlayerController.h"

#include "Camera/CameraActor.h"
#include "Engine/EngineTypes.h"
#include "EngineUtils.h"   // TActorIterator
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Player/CS_GameInstance.h"
#include "UI/CS_MainMenuCube.h"
#include "UI/CS_MainMenuWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSMainMenuPC, Log, All);

ACS_MainMenuPlayerController::ACS_MainMenuPlayerController()
{
	// 平时不 Tick。只有点了开始游戏、铁栅和镜头在动的那几秒才打开。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void ACS_MainMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 加载界面把相机淡黑了，主菜单起来后淡回来
	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->ConsumePendingLevelFadeIn())
		{
			ClientSetCameraFade(false, FColor::Black, FVector2D(1.f, 0.f), 0.35f, false);
		}
	}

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

void ACS_MainMenuPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (StartGatePhase != EStartGatePhase::None)
	{
		AdvanceStartGateSequence(DeltaSeconds);
	}
}

void ACS_MainMenuPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 切关会销毁这个控制器。先停掉过场，避免销毁过程中再调一次 Travel。
	StartGatePhase = EStartGatePhase::None;
	SetActorTickEnabled(false);
	Super::EndPlay(EndPlayReason);
}

bool ACS_MainMenuPlayerController::PlayStartGateSequence(UCS_MainMenuWidget* Widget)
{
	if (StartGatePhase != EStartGatePhase::None)
	{
		return true;
	}

	AActor* Grate = FindTaggedGrate();
	AActor* Camera = ResolveMenuCamera();
	if (!Grate || !Camera || !Widget)
	{
		UE_LOG(LogCSMainMenuPC, Warning,
			TEXT("开场过场缺演员（铁栅=%s，镜头=%s），改为直接进关"),
			Grate ? TEXT("有") : TEXT("无"),
			Camera ? TEXT("有") : TEXT("无"));
		return false;
	}

	StartGateGrate = Grate;
	StartGateCamera = Camera;

	GrateRiseFrom = Grate->GetActorLocation();
	float Rise = GrateRiseDistance;
	if (Rise <= KINDA_SMALL_NUMBER)
	{
		// 按可视高度抬一整扇，门洞才会让开。只抬一点的话铁栅还挡在镜头前。
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		Grate->GetActorBounds(false, Origin, Extent);
		Rise = Extent.Z * 2.f;
	}
	GrateRiseTo = GrateRiseFrom + FVector(0.f, 0.f, Rise);

	// 镜头只在水平面上推到铁栅所在的位置，高度保持现在的机位。
	// 铁栅轴心在门洞中部，如果把镜头也抬到那个高度，会先冲进栅栏里。
	CameraMoveFrom = Camera->GetActorLocation();
	CameraMoveTo = FVector(GrateRiseFrom.X, GrateRiseFrom.Y, CameraMoveFrom.Z);

	StartGatePhaseTime = 0.f;
	bStartGateTravelRequested = false;
	StartGatePhase = EStartGatePhase::RaiseGrate;
	SetActorTickEnabled(true);
	return true;
}

void ACS_MainMenuPlayerController::AdvanceStartGateSequence(float DeltaSeconds)
{
	if (bStartGateTravelRequested)
	{
		return;
	}

	StartGatePhaseTime += DeltaSeconds;

	auto AlphaOf = [](float Duration, float Elapsed) -> float
	{
		if (Duration <= KINDA_SMALL_NUMBER)
		{
			return 1.f;
		}
		return FMath::Clamp(Elapsed / Duration, 0.f, 1.f);
	};

	// 铁栅和镜头从同一帧开始。铁栅可以先升完，镜头不停下来等它。
	if (StartGateGrate)
	{
		const float GrateAlpha = AlphaOf(GrateRiseSeconds, StartGatePhaseTime);
		const float Eased = FMath::InterpEaseInOut(0.f, 1.f, GrateAlpha, 2.f);
		// TeleportPhysics：铁栅嵌在拱里，开 Sweep 会被拱挡住，升不上去。
		const FVector NewLocation = FMath::Lerp(GrateRiseFrom, GrateRiseTo, Eased);
		StartGateGrate->SetActorLocation(NewLocation, false, nullptr, ETeleportType::TeleportPhysics);
	}

	// 匀速推到铁栅原来的水平位置。缓出会在终点减速，看起来像停了一下再切关。
	const float CameraAlpha = AlphaOf(CameraMoveSeconds, StartGatePhaseTime);
	if (StartGateCamera)
	{
		const FVector NewLocation = FMath::Lerp(CameraMoveFrom, CameraMoveTo, CameraAlpha);
		StartGateCamera->SetActorLocation(NewLocation, false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (CameraAlpha < 1.f)
	{
		return;
	}

	// 镜头已经到铁栅处，这一帧就切关，不再多停。
	bStartGateTravelRequested = true;
	StartGatePhase = EStartGatePhase::None;
	SetActorTickEnabled(false);
	if (MenuWidget)
	{
		MenuWidget->CommitStartTravel();
	}
}

AActor* ACS_MainMenuPlayerController::FindTaggedGrate() const
{
	if (GrateActorTag.IsNone())
	{
		return nullptr;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(GrateActorTag))
		{
			return *It;
		}
	}
	return nullptr;
}

AActor* ACS_MainMenuPlayerController::ResolveMenuCamera() const
{
	if (PlayerCameraManager)
	{
		if (AActor* ViewTarget = PlayerCameraManager->GetViewTarget())
		{
			if (ViewTarget->IsA(ACameraActor::StaticClass()))
			{
				return ViewTarget;
			}
		}
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	TSubclassOf<ACameraActor> SearchClass = CameraActorClass;
	if (!SearchClass)
	{
		SearchClass = ACameraActor::StaticClass();
	}

	for (TActorIterator<ACameraActor> It(World, SearchClass); It; ++It)
	{
		return *It;
	}
	return nullptr;
}
