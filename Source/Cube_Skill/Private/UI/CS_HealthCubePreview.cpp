#include "UI/CS_HealthCubePreview.h"

#include "Characters/CS_PlayerCharacter.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"

ACS_HealthCubePreview::ACS_HealthCubePreview()
{
	PrimaryActorTick.bCanEverTick = false;
	SetActorEnableCollision(false);

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// 只有这块枢轴在转。相机和灯留在原地，血条上看到的朝向才稳定。
	PreviewPivot = CreateDefaultSubobject<USceneComponent>(TEXT("PreviewPivot"));
	PreviewPivot->SetupAttachment(Root);

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
	Capture->SetupAttachment(Root);
	// 从斜上方看，三个面都露出来，和手上举着的方块接近。
	Capture->SetRelativeLocation(FVector(-260.f, -180.f, 150.f));
	Capture->SetRelativeRotation((FVector::ZeroVector - Capture->GetRelativeLocation()).Rotation());
	Capture->FOVAngle = 28.f;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	// 用 LDR，并锁死曝光。关掉色调映射时，方块会黑到在 UI 上看不见。
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->PostProcessBlendWeight = 1.f;
	Capture->PostProcessSettings.bOverride_AutoExposureMethod = true;
	Capture->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true;
	Capture->PostProcessSettings.AutoExposureBias = 1.5f;
	Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetVolumetricFog(false);
	Capture->ShowFlags.SetCloud(false);
	Capture->ShowFlags.SetBloom(false);
	Capture->ShowFlags.SetMotionBlur(false);

	KeyLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("KeyLight"));
	KeyLight->SetupAttachment(Root);
	KeyLight->SetMobility(EComponentMobility::Movable);
	KeyLight->SetIntensity(15.f);
	KeyLight->SetCastShadows(false);
	KeyLight->SetRelativeRotation(FRotator(-48.f, 35.f, 0.f));

	FillLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Root);
	FillLight->SetMobility(EComponentMobility::Movable);
	FillLight->SetIntensity(5.f);
	FillLight->SetCastShadows(false);
	FillLight->SetRelativeRotation(FRotator(20.f, -150.f, 0.f));

	// 灯只打通道 1，不照关卡。方块自己同时开通道 0 和 1，地牢里的灯也能照到它。
	FLightingChannels PreviewChannel;
	PreviewChannel.bChannel0 = false;
	PreviewChannel.bChannel1 = true;
	PreviewChannel.bChannel2 = false;
	KeyLight->LightingChannels = PreviewChannel;
	FillLight->LightingChannels = PreviewChannel;
}

void ACS_HealthCubePreview::BeginPlay()
{
	Super::BeginPlay();
	if (Capture)
	{
		Capture->Deactivate();
		Capture->SetComponentTickEnabled(false);
		Capture->bCaptureEveryFrame = false;
	}
}

void ACS_HealthCubePreview::InitializeCapture()
{
	if (!Capture)
	{
		return;
	}

	if (!RenderTarget)
	{
		RenderTarget = NewObject<UTextureRenderTarget2D>(this);
		RenderTarget->ClearColor = FLinearColor(0.f, 0.f, 0.f, 0.f);
		RenderTarget->InitCustomFormat(256, 256, PF_B8G8R8A8, false);
		// 捕获出来的是线性颜色，按 sRGB 写进贴图，UMG 上才不会发黑。
		RenderTarget->TargetGamma = 2.2f;
		RenderTarget->UpdateResourceImmediate(true);
	}

	Capture->TextureTarget = RenderTarget;
	Capture->ShowOnlyActors.Reset();
	Capture->ShowOnlyActors.Add(this);
	bCaptureDirty = true;
}

void ACS_HealthCubePreview::AdoptHeldCube(ACS_PlayerCharacter* Player)
{
	if (!IsValid(Player) || !Player->CubeDisplayMesh || bAdopted)
	{
		return;
	}

	GlowParamName = Player->GlowColorParam.IsNone() ? FName(TEXT("GlowColor")) : Player->GlowColorParam;
	SourceRoot = Player->CubeDisplayMesh;
	CopyStaticMeshes(Player->CubeDisplayMesh, Player->CubeDisplayMesh);
	bAdopted = CopiedMeshes.Num() > 0;
	if (bAdopted)
	{
		FrameSubject();
		UE_LOG(LogTemp, Log, TEXT("[血条方块] 已抄手上网格 %d 个"), CopiedMeshes.Num());
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[血条方块] %s 下面没有静态网格，血条末端仍是占位图"),
			*GetNameSafe(Player->CubeDisplayMesh));
	}
	bCaptureDirty = true;
}

void ACS_HealthCubePreview::CopyStaticMeshes(USceneComponent* DisplayRoot, USceneComponent* Source)
{
	if (!IsValid(DisplayRoot) || !IsValid(Source) || !PreviewPivot)
	{
		return;
	}

	for (USceneComponent* Child : Source->GetAttachChildren())
	{
		if (UStaticMeshComponent* SrcMesh = Cast<UStaticMeshComponent>(Child))
		{
			UStaticMeshComponent* Dst = NewObject<UStaticMeshComponent>(this);
			Dst->SetStaticMesh(SrcMesh->GetStaticMesh());
			Dst->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Dst->SetCastShadow(false);
			Dst->SetMobility(EComponentMobility::Movable);
			ApplyLightingChannels(Dst);
			Dst->SetupAttachment(PreviewPivot);
			Dst->RegisterComponent();
			// 注册之后再写相对变换，避免注册过程把位置盖回原点。
			const FTransform Relative = SrcMesh->GetComponentTransform().GetRelativeTransform(
				DisplayRoot->GetComponentTransform());
			Dst->SetRelativeTransform(Relative);
			// 前景通道在这个项目里会把方块画丢。挂在摄像机前 80 厘米，墙挡不住。
			Dst->SetDepthPriorityGroup(SDPG_World);
			Dst->SetVisibility(true);
			Dst->SetHiddenInGame(SrcMesh->bHiddenInGame);

			const int32 MaterialCount = SrcMesh->GetNumMaterials();
			for (int32 Index = 0; Index < MaterialCount; ++Index)
			{
				if (UMaterialInterface* Material = SrcMesh->GetMaterial(Index))
				{
					Dst->CreateDynamicMaterialInstance(Index, Material);
				}
			}

			CopiedMeshes.Add(Dst);
			SourceMeshes.Add(SrcMesh);
		}

		CopyStaticMeshes(DisplayRoot, Child);
	}
}

void ACS_HealthCubePreview::SyncSourceVisibility()
{
	// 丢出时根组件连同子网格一起被藏。那是“手上暂时没有方块”，血条末端不跟着消失。
	if (!SourceRoot.IsValid() || SourceRoot->bHiddenInGame)
	{
		return;
	}

	for (int32 Index = 0; Index < CopiedMeshes.Num(); ++Index)
	{
		UStaticMeshComponent* Copy = CopiedMeshes[Index];
		UStaticMeshComponent* Source = SourceMeshes.IsValidIndex(Index) ? SourceMeshes[Index].Get() : nullptr;
		if (!IsValid(Copy) || !IsValid(Source))
		{
			continue;
		}

		if (Copy->bHiddenInGame != Source->bHiddenInGame)
		{
			Copy->SetHiddenInGame(Source->bHiddenInGame);
			bCaptureDirty = true;
		}
	}
}

void ACS_HealthCubePreview::FrameSubject()
{
	FBox Box(ForceInit);
	for (UStaticMeshComponent* Mesh : CopiedMeshes)
	{
		if (IsValid(Mesh))
		{
			Box += Mesh->CalcBounds(Mesh->GetRelativeTransform()).GetBox();
		}
	}
	if (!Box.IsValid)
	{
		return;
	}

	// 把模型中心挪到枢轴上，屏幕上的方块才压在细线右端。
	const FVector Center = Box.GetCenter();
	for (UStaticMeshComponent* Mesh : CopiedMeshes)
	{
		if (IsValid(Mesh))
		{
			Mesh->AddRelativeLocation(-Center);
		}
	}

	SubjectSize = FMath::Max(Box.GetExtent().GetMax() * 2.f, 1.f);
}

void ACS_HealthCubePreview::EnsureOnCamera(USceneComponent* Camera, const FQuat& HandWorldRotation)
{
	if (!IsValid(Camera))
	{
		return;
	}

	const bool bNeedAttach = GetRootComponent()->GetAttachParent() != Camera;
	if (bNeedAttach)
	{
		AttachToComponent(Camera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		const float Scale = 16.f / FMath::Max(SubjectSize, 1.f);
		SetActorRelativeScale3D(FVector(Scale));
		// 摄像机局部：前、左、上。近裁剪面外面，先出现在画面左上，锁到血条后再改位置。
		SetActorRelativeLocation(FVector(140.f, -48.f, 40.f));
		UE_LOG(LogTemp, Log, TEXT("[血条方块] 已挂到摄像机 %s"), *Camera->GetName());
	}

	if (!bViewLocked)
	{
		const FQuat Relative = Camera->GetComponentQuat().Inverse() * HandWorldRotation;
		SetActorRelativeRotation(Relative);
	}
}

void ACS_HealthCubePreview::AttachForView(USceneComponent* Parent)
{
	if (!IsValid(Parent))
	{
		return;
	}

	AttachToComponent(Parent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
}

void ACS_HealthCubePreview::LockEndpoints(
	const FVector& InLocalAtEmpty,
	const FVector& InLocalAtFull,
	float UniformScale)
{
	LocalAtEmpty = InLocalAtEmpty;
	LocalAtFull = InLocalAtFull;
	SetActorRelativeScale3D(FVector(FMath::Max(UniformScale, KINDA_SMALL_NUMBER)));
	bViewLocked = true;
}

void ACS_HealthCubePreview::SetViewPose(float Percent, const FQuat& HandWorldRotation, float RollDegrees)
{
	if (!bViewLocked)
	{
		return;
	}

	USceneComponent* Parent = GetRootComponent() ? GetRootComponent()->GetAttachParent() : nullptr;
	const FQuat ParentQuat = Parent ? Parent->GetComponentQuat() : FQuat::Identity;
	// 绕摄像机右轴转：朝向玩家的那一面从上往下翻。掉血时角度增大，顶面转向镜头再往下。
	const FQuat Roll(ParentQuat.GetRightVector(), FMath::DegreesToRadians(RollDegrees));
	const FQuat Relative = ParentQuat.Inverse() * (Roll * HandWorldRotation);

	const float Clamped = FMath::Clamp(Percent, 0.f, 1.f);
	SetActorRelativeLocation(FMath::Lerp(LocalAtEmpty, LocalAtFull, Clamped));
	SetActorRelativeRotation(Relative);
}

void ACS_HealthCubePreview::ApplyLightingChannels(UPrimitiveComponent* Primitive) const
{
	if (!Primitive)
	{
		return;
	}

	// 通道 0 吃关卡的灯，通道 1 吃预览灯。只开通道 1 时地牢里会全黑。
	Primitive->SetLightingChannels(true, true, false);
}

void ACS_HealthCubePreview::SetCubeOrientation(const FQuat& HandRotation, float RollDegrees)
{
	if (!PreviewPivot)
	{
		return;
	}

	// 绕相机朝前的轴转，画面上就是贴着血线滚，不会跟着方块自己的局部轴跑偏。
	const FVector ViewAxis = Capture
		? (-Capture->GetRelativeLocation()).GetSafeNormal()
		: FVector::XAxisVector;
	const FQuat Roll = FQuat(ViewAxis, FMath::DegreesToRadians(RollDegrees));
	const FQuat NewRotation = Roll * HandRotation;
	if (!PreviewPivot->GetRelativeRotation().Quaternion().Equals(NewRotation, 0.01f))
	{
		PreviewPivot->SetRelativeRotation(NewRotation);
		bCaptureDirty = true;
	}
}

void ACS_HealthCubePreview::SetGlowColor(const FLinearColor& Color, FName ParamName)
{
	if (!ParamName.IsNone())
	{
		GlowParamName = ParamName;
	}

	for (UStaticMeshComponent* Mesh : CopiedMeshes)
	{
		if (IsValid(Mesh))
		{
			Mesh->SetColorParameterValueOnMaterials(GlowParamName, Color);
		}
	}

	bCaptureDirty = true;
}

void ACS_HealthCubePreview::CaptureIfDirty()
{
	if (!bCaptureDirty || !Capture || !RenderTarget)
	{
		return;
	}

	Capture->CaptureScene();
	bCaptureDirty = false;
}
