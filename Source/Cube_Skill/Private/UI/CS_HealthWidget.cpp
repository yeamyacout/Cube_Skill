// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CS_HealthWidget.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UI/CS_HealthCubePreview.h"

// 血量 UI 专用的日志分类，Output Log 里过滤 "CS_HealthUI" 即可。
DEFINE_LOG_CATEGORY_STATIC(LogCSHealthUI, Log, All);


/**
 * 控件创建时
 *
 * 屏幕上的旧血条和占位图不再使用。整页藏起来，避免蓝图里残留的进度条还画在画面上。
 * 控件本身继续订阅血量，去推动摄像机上的网格条和方块。
 */
void UCS_HealthWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetVisibility(ESlateVisibility::Collapsed);

	ApplyLayout();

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
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindRetryTimer);
		World->GetTimerManager().ClearTimer(MotionTimer);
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
	if (ACS_PlayerCharacter* Player = VisualPlayer.Get())
	{
		Player->SetHealthBarPercent(FMath::Clamp(DisplayedPercent, 0.f, 1.f));
	}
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
	if (!bMoving && !bFlipping)
	{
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
}