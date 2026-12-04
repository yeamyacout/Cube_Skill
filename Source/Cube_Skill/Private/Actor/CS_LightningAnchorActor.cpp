#include "Actor/CS_LightningAnchorActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NiagaraComponent.h"
#include "UObject/ConstructorHelpers.h"

ACS_LightningAnchorActor::ACS_LightningAnchorActor()
{
	PrimaryActorTick.bCanEverTick = false;

	AnchorRoot = CreateDefaultSubobject<USceneComponent>(TEXT("AnchorRoot"));
	SetRootComponent(AnchorRoot);

	AnchorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AnchorMesh"));
	AnchorMesh->SetupAttachment(AnchorRoot);
	AnchorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AnchorMesh->SetGenerateOverlapEvents(false);
	AnchorMesh->SetCastShadow(false);
	AnchorMesh->SetCanEverAffectNavigation(false);

	// 细长柱方便在关卡里辨认落点
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded())
	{
		AnchorMesh->SetStaticMesh(CylinderFinder.Object);
	}

	AnchorFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("AnchorFX"));
	AnchorFX->SetupAttachment(AnchorMesh);
	AnchorFX->SetAutoActivate(true);

	// 编辑器里好选中
	SetCanBeDamaged(false);
	Tags.AddUnique(TEXT("CS_LightningAnchor"));
}

void ACS_LightningAnchorActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualScale();
}

void ACS_LightningAnchorActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyVisualScale();

	if (bHideMeshInGame && AnchorMesh)
	{
		AnchorMesh->SetVisibility(false, true);
	}
}

FVector ACS_LightningAnchorActor::GetStandLocation() const
{
	return GetActorLocation() + GetActorRotation().RotateVector(StandLocationOffset);
}

void ACS_LightningAnchorActor::GetEnabledAnchors(const UObject* WorldContextObject, TArray<ACS_LightningAnchorActor*>& OutAnchors)
{
	OutAnchors.Reset();

	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	for (TActorIterator<ACS_LightningAnchorActor> It(World); It; ++It)
	{
		ACS_LightningAnchorActor* Anchor = *It;
		if (IsValid(Anchor) && Anchor->IsAnchorEnabled())
		{
			OutAnchors.Add(Anchor);
		}
	}

	OutAnchors.Sort([](const ACS_LightningAnchorActor& A, const ACS_LightningAnchorActor& B)
	{
		return A.GetAnchorIndex() < B.GetAnchorIndex();
	});
}

void ACS_LightningAnchorActor::ApplyVisualScale()
{
	if (!AnchorMesh)
	{
		return;
	}

	// 完全按 MeshScale 套用，避免再写死某一轴比例
	const FVector S(
		FMath::Max(MeshScale.X, 0.01f),
		FMath::Max(MeshScale.Y, 0.01f),
		FMath::Max(MeshScale.Z, 0.01f));
	AnchorMesh->SetRelativeScale3D(S);
}
