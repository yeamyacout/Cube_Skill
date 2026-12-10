// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_HealthWidget.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UnrealClient.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Styling/SlateBrush.h"
#include "TimerManager.h"
#include "UObject/SoftObjectPath.h"
#include "UI/CS_HealthCubePreview.h"

// 血量 UI 专用的日志分类，Output Log 里过滤 "CS_HealthUI" 即可。
DEFINE_LOG_CATEGORY_STATIC(LogCSHealthUI, Log, All);


/**
 * 控件创建时（≈ Unity 的 OnEnable）
 *
 * 三件事：
 *   1. 确保拿到血条控件
 *   2. 订阅血量百分比事件（角色可能还没生成，交给定时器重试）
 *   3. 先按当前百分比画一次，否则会一直显示满血直到第一次受伤
 */
void UCS_HealthWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// ---------- 0. 控件树为空时自动搭一个默认血条 ----------
	// 这样"新建一个继承本类的空 Widget Blueprint"就能直接用，
	// 不用非得去设计器里手动拖 ProgressBar 再改名。
	// 想自定义样式就在设计器里自己放控件，这里不会再插手。
	if (!HealthBar && WidgetTree && !WidgetTree->RootWidget)
	{
		BuildDefaultLayout();
	}

	// BindWidgetOptional 靠变量名。没勾成变量时按控件名再找一次。
	if (WidgetTree)
	{
		if (!HealthBar)
		{
			HealthBar = Cast<UProgressBar>(WidgetTree->FindWidget(TEXT("HealthBar")));
		}
		if (!CubeIcon)
		{
			CubeIcon = Cast<UImage>(WidgetTree->FindWidget(TEXT("CubeIcon")));
		}
	}

	if (HealthBar)
	{
		// 蓝图里还留着横着的细线。进游戏时改成左侧竖条，宽度用 BarWidth。
		ApplyVerticalBar();
		HealthBar->SetPercent(DisplayedPercent);
		CacheRestBarSize();
	}

	if (CubeIcon)
	{
		// 图片只用来占住竖线上端的位置。真正的网格画在这个位置上，图片本身藏掉。
		CubeIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		CubeIcon->SetRenderOpacity(0.f);
	}

	ApplyLayout();

	// 5.8 里这个委托在 FViewport 上，而且是静态的，所有视口共用。
	ViewportResizedHandle = FViewport::ViewportResizedEvent.AddUObject(
		this, &UCS_HealthWidget::HandleViewportResized);

	// ---------- 2. 订阅事件 ----------
	TryBindHealth();

	// ---------- 3. 补一次初值 ----------
	ForceRefresh();

	// 角色或手上的网格可能还没就绪。UUserWidget 默认关掉了 NativeTick，只能用定时器重试。
	const bool bPreviewPending = VisualPlayer.IsValid()
		&& (!IsValid(CubePreview) || !CubePreview->IsReady() || !CubePreview->IsViewLocked());
	if ((!CachedHealth || bPreviewPending) && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(
			BindRetryTimer, this, &UCS_HealthWidget::RetryBind, 0.1f, /*bLoop=*/true);
	}
}


/**
 * 定时器回调：反复尝试绑定，直到成功
 */
void UCS_HealthWidget::RetryBind()
{
	TryBindHealth();

	if (!CachedHealth)
	{
		return;
	}

	const bool bPreviewPending = VisualPlayer.IsValid()
		&& (!IsValid(CubePreview) || !CubePreview->IsReady() || !CubePreview->IsViewLocked());
	if (bPreviewPending && PreviewBindAttempts < 50)
	{
		++PreviewBindAttempts;
		SyncPreview();
		return;
	}

	if (bPreviewPending)
	{
		UE_LOG(LogTemp, Warning, TEXT("[血条方块] 没能锁到血条坐标上，方块留在摄像机左前方"));
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindRetryTimer);
	}

	if (!bHasDisplayed)
	{
		ForceRefresh();
	}
	else
	{
		SyncPreview();
	}
}


/**
 * 找到玩家身上的 HealthComponent 并订阅 OnHealthPercentChanged
 */
void UCS_HealthWidget::TryBindHealth()
{
	if (CachedHealth)
	{
		return;
	}

	// GetOwningPlayerPawn ≈ Unity 里"拿到本地玩家角色"
	AActor* OwnerActor = GetOwningPlayerPawn();

	// 兜底：控件如果没设 Owning Player，就直接取 0 号玩家角色
	if (!IsValid(OwnerActor))
	{
		OwnerActor = UGameplayStatics::GetPlayerCharacter(this, 0);
	}

	if (!IsValid(OwnerActor))
	{
		return;
	}

	// FindComponentByClass ≈ Unity 的 GetComponent<T>()
	UCS_HealthComponent* Health = OwnerActor->FindComponentByClass<UCS_HealthComponent>();
	if (!IsValid(Health))
	{
		// 组件不存在：多半是玩家蓝图里没挂，或者换成了别的角色类
		if (bLogDebug)
		{
			UE_LOG(LogCSHealthUI, Warning, TEXT("%s 身上没有找到 HealthComponent"), *GetNameSafe(OwnerActor));
		}
		return;
	}

	CachedHealth = Health;

	// AddDynamic ≈ Unity 的 +=
	CachedHealth->OnHealthPercentChanged.AddDynamic(this, &UCS_HealthWidget::HandleHealthPercentChanged);

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OwnerActor))
	{
		BindPlayerVisuals(Player);
	}

	if (bLogDebug)
	{
		UE_LOG(LogCSHealthUI, Log, TEXT("已绑定 %s 的血量百分比事件"), *GetNameSafe(OwnerActor));
	}
}


/**
 * 用组件当前百分比立刻刷新一次
 */
void UCS_HealthWidget::ForceRefresh()
{
	if (!CachedHealth)
	{
		return;
	}

	// 进游戏时直接停在当前血量，不要从满血滚过去
	SetTargetPercent(CachedHealth->GetHealthPercent(), /*bInstant=*/true);
}


/**
 * 血量百分比变化回调（受伤 / 治疗 / 自动回复 / 复活都会走到这里）
 */
void UCS_HealthWidget::HandleHealthPercentChanged(float HealthPercent)
{
	SetTargetPercent(HealthPercent, /*bInstant=*/false);

	if (bLogDebug)
	{
		UE_LOG(LogCSHealthUI, Log, TEXT("血条更新：%.0f%%"), HealthPercent * 100.f);
	}
}

void UCS_HealthWidget::HandleAbilitySelected(int32 SlotIndex, UCS_CubeAbilityDataAsset* Ability)
{
	// 槽位 -1 时 Ability 为空，颜色回到基础白方块。
	if (bLogDebug)
	{
		UE_LOG(LogCSHealthUI, Log, TEXT("血条方块跟随能力槽 %d（%s）"),
			SlotIndex, *GetNameSafe(Ability));
	}
	SyncPreview();
}

void UCS_HealthWidget::HandleCubeOrientationChanged()
{
	// 翻转要播 0.2 秒，按下时开表，播完由表自己停
	EnsureMotionTimer();
	SyncPreview();
}


/**
 * 控件销毁（≈ Unity 的 OnDisable）
 *
 * 动态委托内部存的是弱引用，控件销毁后即使不解绑，广播时也会跳过它、不会崩。
 * 但规范上还是解绑：避免 CachedHealth 持有无效引用，也方便以后换绑定方式。
 */
void UCS_HealthWidget::NativeDestruct()
{
	FViewport::ViewportResizedEvent.Remove(ViewportResizedHandle);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindRetryTimer);
		World->GetTimerManager().ClearTimer(MotionTimer);
		World->GetTimerManager().ClearTimer(ViewportLockTimer);
	}

	UnbindPlayerVisuals();
	UnbindHealth();

	if (IsValid(CubePreview))
	{
		CubePreview->Destroy();
		CubePreview = nullptr;
	}

	Super::NativeDestruct();
}


void UCS_HealthWidget::UnbindHealth()
{
	if (CachedHealth)
	{
		CachedHealth->OnHealthPercentChanged.RemoveDynamic(this, &UCS_HealthWidget::HandleHealthPercentChanged);
		CachedHealth = nullptr;
	}
}

void UCS_HealthWidget::SetTargetPercent(float Percent, bool bInstant)
{
	TargetPercent = FMath::Clamp(Percent, 0.f, 1.f);

	if (bInstant || !bHasDisplayed)
	{
		DisplayedPercent = TargetPercent;
		bHasDisplayed = true;
		ApplyLayout();
		SyncPreview();
		return;
	}

	EnsureMotionTimer();
}

void UCS_HealthWidget::ApplyLayout()
{
	if (HealthBar)
	{
		HealthBar->SetPercent(FMath::Clamp(DisplayedPercent, 0.f, 1.f));
	}
}

void UCS_HealthWidget::ApplyVerticalBar()
{
	if (!HealthBar)
	{
		return;
	}

	// 从下往上填。掉血时填充上沿往下走。
	HealthBar->SetBarFillType(EProgressBarFillType::BottomToTop);

	if (UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(HealthBar->Slot))
	{
		const FVector2D Size = PanelSlot->GetSize();
		const float Length = FMath::Max(FMath::Max(Size.X, Size.Y), LineLength);
		PanelSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
		PanelSlot->SetAlignment(FVector2D(0.f, 0.f));
		PanelSlot->SetAutoSize(false);
		PanelSlot->SetPosition(LineMargin);
		PanelSlot->SetSize(FVector2D(FMath::Max(BarWidth, 8.f), Length));
	}
}

void UCS_HealthWidget::CacheRestBarSize()
{
	if (bRestBarSizeCached || !HealthBar)
	{
		return;
	}

	FVector2D Size = FVector2D::ZeroVector;
	if (const UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(HealthBar->Slot))
	{
		Size = PanelSlot->GetSize();
	}
	if (Size.GetMax() < 1.f)
	{
		Size = HealthBar->GetCachedGeometry().GetLocalSize();
	}
	if (Size.GetMax() < 1.f)
	{
		return;
	}

	RestBarSize = Size;
	bRestBarSizeCached = true;
	LineLength = FMath::Max(Size.X, Size.Y);
}

void UCS_HealthWidget::UpdateRollFace(bool bHealthMoving)
{
	if (!HealthBar)
	{
		return;
	}

	CacheRestBarSize();

	const float TargetOpen = bHealthMoving ? 1.f : 0.f;
	FaceOpen = FMath::FInterpTo(FaceOpen, TargetOpen, 0.016f, 8.f);
	if (!bHealthMoving && FaceOpen < 0.02f)
	{
		FaceOpen = 0.f;
	}

	if (UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(HealthBar->Slot))
	{
		if (bRestBarSizeCached)
		{
			const bool bVertical = RestBarSize.Y >= RestBarSize.X;
			const float RestShort = bVertical ? RestBarSize.X : RestBarSize.Y;
			const float OpenShort = FMath::Max(CubeSize, RestShort);
			const float Short = FMath::Lerp(RestShort, OpenShort, FaceOpen);
			FVector2D Size = RestBarSize;
			if (bVertical)
			{
				Size.X = Short;
			}
			else
			{
				Size.Y = Short;
			}
			PanelSlot->SetSize(Size);
		}
	}

	const bool bShowFace = FaceOpen > 0.02f;
	if (!bShowFace)
	{
		if (bFaceBrushActive)
		{
			HealthBar->SetWidgetStyle(SavedBarStyle);
			HealthBar->SetPercent(FMath::Clamp(DisplayedPercent, 0.f, 1.f));
			bFaceBrushActive = false;
		}
		return;
	}

	if (RollFaceMaterial.IsNull())
	{
		RollFaceMaterial = TSoftObjectPtr<UMaterialInterface>(
			FSoftObjectPath(TEXT("/Game/UI/M_HealthBarFace.M_HealthBarFace")));
	}

	if (!RollFaceMID)
	{
		if (UMaterialInterface* Parent = RollFaceMaterial.LoadSynchronous())
		{
			RollFaceMID = UMaterialInstanceDynamic::Create(Parent, this);
		}
	}
	if (!RollFaceMID)
	{
		return;
	}

	if (!bFaceBrushActive)
	{
		SavedBarStyle = HealthBar->GetWidgetStyle();
		FProgressBarStyle Style = SavedBarStyle;
		FSlateBrush Fill = Style.FillImage;
		Fill.SetResourceObject(RollFaceMID);
		Fill.DrawAs = ESlateBrushDrawType::Image;
		Style.SetFillImage(Fill);
		HealthBar->SetWidgetStyle(Style);
		bFaceBrushActive = true;
	}

	const bool bVertical = bRestBarSizeCached && RestBarSize.Y >= RestBarSize.X;
	RollFaceMID->SetScalarParameterValue(TEXT("Roll"), RollDegrees / 90.f);
	RollFaceMID->SetScalarParameterValue(TEXT("AlongY"), bVertical ? 1.f : 0.f);
	RollFaceMID->SetVectorParameterValue(TEXT("FaceColor"), ResolveGlowColor());
}

void UCS_HealthWidget::EnsureMotionTimer()
{
	UWorld* World = GetWorld();
	if (!World || World->GetTimerManager().IsTimerActive(MotionTimer))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		MotionTimer, this, &UCS_HealthWidget::TickMotion, 0.016f, true);
}

void UCS_HealthWidget::TickMotion()
{
	const float Previous = DisplayedPercent;
	DisplayedPercent = FMath::FInterpConstantTo(
		DisplayedPercent, TargetPercent, 0.016f, FMath::Max(PercentPerSecond, 0.05f));

	// 滚过一个方块边长就转 90 度，和真实方块贴着线滚的角度一致。
	const float DeltaPixels = (DisplayedPercent - Previous) * LineLength;
	if (!FMath::IsNearlyZero(DeltaPixels) && CubeSize > KINDA_SMALL_NUMBER)
	{
		RollDegrees += RollSign * (DeltaPixels / CubeSize) * 90.f;
	}

	ApplyLayout();
	SyncPreview();

	const bool bMoving = !FMath::IsNearlyEqual(DisplayedPercent, TargetPercent, 0.001f);
	const ACS_PlayerCharacter* Player = VisualPlayer.Get();
	const bool bFlipping = Player && Player->CubeRotation && Player->CubeRotation->IsAnimating();
	UpdateRollFace(bMoving);
	if (!bMoving && !bFlipping && FaceOpen <= 0.02f)
	{
		FaceOpen = 0.f;
		UpdateRollFace(false);
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(MotionTimer);
		}
	}
}

void UCS_HealthWidget::BindPlayerVisuals(ACS_PlayerCharacter* Player)
{
	if (!IsValid(Player) || VisualPlayer.Get() == Player)
	{
		SyncPreview();
		return;
	}

	UnbindPlayerVisuals();
	VisualPlayer = Player;

	if (UCS_AbilityCollectionComponent* Collection = Player->FindComponentByClass<UCS_AbilityCollectionComponent>())
	{
		VisualCollection = Collection;
		Collection->OnSelectionChanged.AddDynamic(this, &UCS_HealthWidget::HandleAbilitySelected);
	}

	if (Player->CubeRotation)
	{
		Player->CubeRotation->OnOrientationChanged.AddDynamic(this, &UCS_HealthWidget::HandleCubeOrientationChanged);
	}

	UWorld* World = GetWorld();
	if (World && World->IsGameWorld() && !IsValid(CubePreview))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		CubePreview = World->SpawnActor<ACS_HealthCubePreview>(
			ACS_HealthCubePreview::StaticClass(),
			Player->GetActorLocation(),
			FRotator::ZeroRotator,
			Params);
	}

	SyncPreview();
}

void UCS_HealthWidget::UnbindPlayerVisuals()
{
	if (UCS_AbilityCollectionComponent* Collection = VisualCollection.Get())
	{
		Collection->OnSelectionChanged.RemoveDynamic(this, &UCS_HealthWidget::HandleAbilitySelected);
	}

	if (ACS_PlayerCharacter* Player = VisualPlayer.Get())
	{
		if (Player->CubeRotation)
		{
			Player->CubeRotation->OnOrientationChanged.RemoveDynamic(
				this, &UCS_HealthWidget::HandleCubeOrientationChanged);
		}
	}

	VisualCollection = nullptr;
	VisualPlayer = nullptr;
}

FLinearColor UCS_HealthWidget::ResolveGlowColor() const
{
	const ACS_PlayerCharacter* Player = VisualPlayer.Get();
	if (!Player)
	{
		return FLinearColor::White;
	}

	if (const UCS_AbilityCollectionComponent* Collection = VisualCollection.Get())
	{
		if (const UCS_CubeAbilityDataAsset* Ability = Collection->GetSelectedAbility())
		{
			return Ability->Color;
		}
	}

	return Player->DefaultGlowColor;
}

void UCS_HealthWidget::SyncPreview()
{
	if (!IsValid(CubePreview))
	{
		return;
	}

	ACS_PlayerCharacter* Player = VisualPlayer.Get();
	if (!IsValid(Player))
	{
		return;
	}

	CubePreview->AdoptHeldCube(Player);
	if (!CubePreview->IsReady())
	{
		return;
	}

	CubePreview->SyncSourceVisibility();

	CubePreview->SetGlowColor(ResolveGlowColor(), Player->GlowColorParam);

	USceneComponent* Camera = Player->FindComponentByClass<UCameraComponent>();
	const FQuat HandWorld = IsValid(Player->CubeDisplayMesh)
		? Player->CubeDisplayMesh->GetComponentQuat()
		: Player->GetActorQuat();
	CubePreview->EnsureOnCamera(Camera, HandWorld);

	TryLockViewAnchor();
	if (CubePreview->IsViewLocked())
	{
		CubePreview->SetViewPose(DisplayedPercent, HandWorld, RollDegrees);
	}
}

bool UCS_HealthWidget::ScreenPointToParentLocal(
	const FVector2D& ViewportPosition,
	USceneComponent* Parent,
	FVector& OutLocal) const
{
	APlayerController* OwningPlayer = GetOwningPlayer();
	if (!OwningPlayer || !IsValid(Parent))
	{
		return false;
	}

	FVector WorldOrigin = FVector::ZeroVector;
	FVector WorldDirection = FVector::ForwardVector;
	if (!OwningPlayer->DeprojectScreenPositionToWorld(
		ViewportPosition.X, ViewportPosition.Y, WorldOrigin, WorldDirection))
	{
		return false;
	}

	// 挂在摄像机前这一固定距离上。之后跟随父组件，不再每帧反投影。
	const FVector WorldPoint = WorldOrigin + WorldDirection * 80.f;
	OutLocal = Parent->GetComponentTransform().InverseTransformPosition(WorldPoint);
	return true;
}

bool UCS_HealthWidget::WorldToWidgetLocal(const FVector& WorldPosition, FVector2D& OutLocal) const
{
	APlayerController* OwningPlayer = GetOwningPlayer();
	const FGeometry WidgetGeometry = GetCachedGeometry();
	if (!OwningPlayer || WidgetGeometry.GetLocalSize().IsNearlyZero())
	{
		return false;
	}

	FVector2D ViewportPosition = FVector2D::ZeroVector;
	if (!OwningPlayer->ProjectWorldLocationToScreen(WorldPosition, ViewportPosition, true))
	{
		return false;
	}

	// 用控件局部坐标的两个点反推出视口像素和局部单位的比例，避免 DPI 把线画偏。
	FVector2D PixelOrigin = FVector2D::ZeroVector;
	FVector2D ViewportOrigin = FVector2D::ZeroVector;
	FVector2D PixelUnit = FVector2D::ZeroVector;
	FVector2D ViewportUnit = FVector2D::ZeroVector;
	USlateBlueprintLibrary::LocalToViewport(
		this, WidgetGeometry, FVector2D::ZeroVector, PixelOrigin, ViewportOrigin);
	USlateBlueprintLibrary::LocalToViewport(
		this, WidgetGeometry, FVector2D(100.f, 100.f), PixelUnit, ViewportUnit);
	const FVector2D Scale = (ViewportUnit - ViewportOrigin) / 100.f;
	if (FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y))
	{
		return false;
	}

	OutLocal = (ViewportPosition - ViewportOrigin) / Scale;
	return true;
}

void UCS_HealthWidget::HandleViewportResized(FViewport* Viewport, uint32 /*Unused*/)
{
	UWorld* World = GetWorld();
	UGameViewportClient* ViewportClient = World ? World->GetGameViewport() : nullptr;
	if (!ViewportClient || ViewportClient->Viewport != Viewport)
	{
		return;
	}

	// 拉长或缩放窗口后，屏幕像素和摄像机前方的位置不再对应。解开后按新尺寸对一次。
	if (IsValid(CubePreview))
	{
		CubePreview->UnlockView();
	}

	World->GetTimerManager().SetTimer(
		ViewportLockTimer, this, &UCS_HealthWidget::SyncPreview, 0.05f, false);
}

void UCS_HealthWidget::TryLockViewAnchor()
{
	if (!IsValid(CubePreview) || !CubePreview->IsReady() || CubePreview->IsViewLocked())
	{
		return;
	}

	ACS_PlayerCharacter* Player = VisualPlayer.Get();
	if (!IsValid(Player) || !IsValid(Player->CubeDisplayMesh))
	{
		return;
	}

	// 视口里只拖这一颗：位置和大小。空血在它的摄像机下方。
	if (IsValid(Player->HealthCubeFull))
	{
		USceneComponent* MarkerParent = Player->HealthCubeFull->GetAttachParent();
		if (IsValid(MarkerParent))
		{
			const UStaticMesh* MarkerMesh = Player->HealthCubeFull->GetStaticMesh();
			const float MeshEdge = MarkerMesh
				? MarkerMesh->GetBounds().BoxExtent.GetMax() * 2.f
				: 100.f;
			const float VisualEdge = MeshEdge * Player->HealthCubeFull->GetRelativeScale3D().GetAbsMax();
			const float UniformScale = VisualEdge / FMath::Max(CubePreview->GetSubjectSize(), 1.f);
			const FVector LocalFull = Player->HealthCubeFull->GetRelativeLocation();
			const FVector LocalEmpty = LocalFull + FVector(0.f, 0.f, -FMath::Max(Player->HealthCubeDrop, 0.f));

			CubePreview->AttachForView(MarkerParent);
			CubePreview->LockEndpoints(LocalEmpty, LocalFull, UniformScale);

			APlayerController* OwningPlayer = GetOwningPlayer();
			int32 ViewX = 0;
			int32 ViewY = 0;
			if (OwningPlayer)
			{
				OwningPlayer->GetViewportSize(ViewX, ViewY);
			}
			(void)ViewX;
			const float Distance = FMath::Max(LocalFull.Size(), 1.f);
			const float HalfFov = OwningPlayer && OwningPlayer->PlayerCameraManager
				? FMath::DegreesToRadians(OwningPlayer->PlayerCameraManager->GetFOVAngle() * 0.5f)
				: FMath::DegreesToRadians(45.f);
			const float WorldHeight = 2.f * Distance * FMath::Tan(HalfFov);
			const float PixelToWorld = WorldHeight / FMath::Max(ViewY, 1);
			CubeSize = FMath::Max(VisualEdge / FMath::Max(PixelToWorld, KINDA_SMALL_NUMBER), 8.f);

			UE_LOG(LogTemp, Log, TEXT("[血条方块] 已用视口标记 满=%s 下移=%.0f 缩放=%.3f"),
				*LocalFull.ToCompactString(), Player->HealthCubeDrop, UniformScale);
			return;
		}
	}

	USceneComponent* Parent = Player->FindComponentByClass<UCameraComponent>();
	if (!Parent)
	{
		Parent = Player->CubeDisplayMesh->GetAttachParent();
	}
	if (!Parent)
	{
		return;
	}

	const FGeometry WidgetGeometry = GetCachedGeometry();
	if (WidgetGeometry.GetLocalSize().IsNearlyZero())
	{
		return;
	}

	auto ToViewport = [this, &WidgetGeometry](const FVector2D& LocalPoint, FVector2D& OutViewport)
	{
		FVector2D PixelPosition = FVector2D::ZeroVector;
		USlateBlueprintLibrary::LocalToViewport(this, WidgetGeometry, LocalPoint, PixelPosition, OutViewport);
	};

	// 用整条竖线的两端，不跟当前血量走。满血在上端，空血在下端。
	FVector2D ViewportFull = FVector2D::ZeroVector;
	FVector2D ViewportEmpty = FVector2D::ZeroVector;
	ToViewport(LineMargin, ViewportFull);
	ToViewport(FVector2D(LineMargin.X, LineMargin.Y + LineLength), ViewportEmpty);

	FVector LocalFull = FVector::ZeroVector;
	FVector LocalEmpty = FVector::ZeroVector;
	if (!ScreenPointToParentLocal(ViewportFull, Parent, LocalFull)
		|| !ScreenPointToParentLocal(ViewportEmpty, Parent, LocalEmpty))
	{
		return;
	}

	// 摄像机局部 +X 是朝前。反投影落到身后时不要锁，否则会把已经摆好的方块藏进相机里。
	if (LocalFull.X < 10.f || LocalEmpty.X < 10.f)
	{
		return;
	}

	APlayerController* OwningPlayer = GetOwningPlayer();
	int32 ViewX = 0;
	int32 ViewY = 0;
	if (OwningPlayer)
	{
		OwningPlayer->GetViewportSize(ViewX, ViewY);
	}
	(void)ViewX;
	const float HalfFov = OwningPlayer && OwningPlayer->PlayerCameraManager
		? FMath::DegreesToRadians(OwningPlayer->PlayerCameraManager->GetFOVAngle() * 0.5f)
		: FMath::DegreesToRadians(45.f);
	const float WorldHeight = 2.f * 80.f * FMath::Tan(HalfFov);
	const float PixelToWorld = WorldHeight / FMath::Max(ViewY, 1);
	const float UniformScale = (FMath::Max(CubeSize, 1.f) * PixelToWorld)
		/ FMath::Max(CubePreview->GetSubjectSize(), 1.f);

	CubePreview->AttachForView(Parent);
	CubePreview->LockEndpoints(LocalEmpty, LocalFull, UniformScale);
	UE_LOG(LogTemp, Log, TEXT("[血条方块] 已锁到血条两端 空=%s 满=%s"),
		*LocalEmpty.ToCompactString(), *LocalFull.ToCompactString());
}

void UCS_HealthWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		return;
	}

	// 默认布局：左上角一条横向血条，深色底 + 红色填充。
	// 用 CanvasPanel 做根，位置靠锚点固定在左上，不随分辨率跑偏。
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HealthCanvas"));
	if (!Root)
	{
		return;
	}
	WidgetTree->RootWidget = Root;

	HealthBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HealthBar"));
	CubeIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("CubeIcon"));
	if (HealthBar)
	{
		Root->AddChildToCanvas(HealthBar);
	}
	if (CubeIcon)
	{
		Root->AddChildToCanvas(CubeIcon);
	}
}