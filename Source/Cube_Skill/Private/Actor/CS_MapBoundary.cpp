// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_MapBoundary.h"

#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "DrawDebugHelpers.h"

ACS_MapBoundary::ACS_MapBoundary()
{
	PrimaryActorTick.bCanEverTick = true;

	// 盒体作为根节点：摆到关卡里直接拖位置和旋转即可
	BlockVolume = CreateDefaultSubobject<UBoxComponent>(TEXT("BlockVolume"));
	SetRootComponent(BlockVolume);

	BlockVolume->SetBoxExtent(FVector(20.f, 500.f, 300.f));
	BlockVolume->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BlockVolume->SetCollisionObjectType(ECC_WorldStatic);
	BlockVolume->SetCollisionResponseToAllChannels(ECR_Ignore);
	BlockVolume->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	BlockVolume->SetGenerateOverlapEvents(false);
	BlockVolume->SetHiddenInGame(true);
	BlockVolume->SetMobility(EComponentMobility::Static);

	// 圆形模式的球体：默认关闭，BeginPlay 里按 bUseSphere 决定用哪个
	BlockSphere = CreateDefaultSubobject<USphereComponent>(TEXT("BlockSphere"));
	BlockSphere->SetupAttachment(BlockVolume);
	BlockSphere->SetSphereRadius(500.f);
	BlockSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BlockSphere->SetCollisionObjectType(ECC_WorldStatic);
	BlockSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	BlockSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	BlockSphere->SetGenerateOverlapEvents(false);
	BlockSphere->SetHiddenInGame(true);
	BlockSphere->SetMobility(EComponentMobility::Static);
}


void ACS_MapBoundary::BeginPlay()
{
	Super::BeginPlay();

	if (!BlockVolume)
	{
		return;
	}

	BlockVolume->SetBoxExtent(BlockExtent, false);

	// 圆形模式下球体半径取 BlockExtent 里最大的那一轴。
	// 之前固定取 Z，但 Z 是"厚度"，在坑陷阱里往往填得很小，
	// 结果就是把半径调到几百也没反应——看起来像"圆形范围更改没生效"。
	if (BlockSphere)
	{
		const float Radius = FMath::Max3(
			FMath::Abs(BlockExtent.X),
			FMath::Abs(BlockExtent.Y),
			FMath::Abs(BlockExtent.Z));
		BlockSphere->SetSphereRadius(FMath::Max(Radius, 1.f));
	}

	// 选定用盒体还是球体
	UPrimitiveComponent* Active = bUseSphere ? Cast<UPrimitiveComponent>(BlockSphere.Get())
	                                         : Cast<UPrimitiveComponent>(BlockVolume.Get());
	if (!Active)
	{
		UE_LOG(LogTemp, Error, TEXT("[边界墙] %s 选中的组件无效：bUseSphere=%d，Box=%s，Sphere=%s"),
			*GetName(), bUseSphere ? 1 : 0,
			BlockVolume ? TEXT("有") : TEXT("无"),
			BlockSphere ? TEXT("有") : TEXT("无"));
		return;
	}

	// 两个都关掉碰撞，再按模式只开一个
	if (BlockVolume)
	{
		BlockVolume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (BlockSphere)
	{
		BlockSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	UE_LOG(LogTemp, Log, TEXT("[边界墙诊断] %s bUseSphere=%d 使用组件=%s 半径/尺寸=%s"),
		*GetName(), bUseSphere ? 1 : 0, *Active->GetName(),
		*BlockExtent.ToCompactString());

	// 配置阻挡目标
	Active->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Active->SetCollisionResponseToAllChannels(ECR_Ignore);

	if (bBlockAllPawns)
	{
		// 挡所有人：玩家（ECC_Pawn）和敌人（Enemy 通道）都过不去
		Active->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Active->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	}
	else
	{
		// 默认：只挡敌人，玩家直接穿过。
		// 玩家和敌人的胶囊都是 ECC_Pawn，光靠 Pawn 通道分不开，
		// 所以项目里建了自定义 Object Channel「Enemy」，
		// 敌人胶囊的 Object Type 指到那个通道，这里只 Block 它。
		Active->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	}

	// 是否影响导航由 bAffectNavigation 决定。
	// 坑陷阱那种"Boss 要站在上面继续战斗"的情况必须关掉：
	// WorldStatic 阻挡物默认会切掉脚下的导航网格，
	// 表现为 Boss 站上去后没 NavMesh、AI 僵住不动。
	Active->SetCanEverAffectNavigation(bAffectNavigation);

	UE_LOG(LogTemp, Log, TEXT("[边界墙] %s 就绪：形状=%s，尺寸 %s，位置 %s，模式=%s，影响导航=%s"),
		*GetName(),
		bUseSphere ? TEXT("圆形") : TEXT("盒体"),
		*BlockExtent.ToCompactString(),
		*GetActorLocation().ToCompactString(),
		bBlockAllPawns ? TEXT("挡所有人") : TEXT("只挡敌人"),
		bAffectNavigation ? TEXT("是") : TEXT("否"));
}


void ACS_MapBoundary::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if ENABLE_DRAW_DEBUG
	if (!bShowDebugShape)
	{
		return;
	}

	// 红色 = 隐形墙的实际位置，调尺寸时一眼能看到挡住的范围
	if (bUseSphere && BlockSphere)
	{
		DrawDebugSphere(GetWorld(), BlockSphere->GetComponentLocation(),
			BlockSphere->GetScaledSphereRadius(), 24, FColor::Red,
			/*bPersistentLines=*/false, /*LifeTime=*/0.f, /*DepthPriority=*/0, /*Thickness=*/3.f);
	}
	else if (BlockVolume)
	{
		DrawDebugBox(GetWorld(), BlockVolume->GetComponentLocation(),
			BlockVolume->GetUnscaledBoxExtent(),
			BlockVolume->GetComponentQuat(),
			FColor::Red, /*bPersistentLines=*/false, /*LifeTime=*/0.f,
			/*DepthPriority=*/0, /*Thickness=*/3.f);
	}
#endif
}
