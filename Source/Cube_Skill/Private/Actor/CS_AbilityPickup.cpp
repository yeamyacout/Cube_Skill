// Fill out your copyright notice in the Description page of Project Settings.

#include "Actor/CS_AbilityPickup.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Player/CS_PlayerController.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

ACS_AbilityPickup::ACS_AbilityPickup()
{
	// 只有开了旋转 / 浮动 / 调试框才需要 Tick，BeginPlay 里再决定是否打开
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 触发盒直接作为根：摆了位置就等于设了拾取区，少一层变换不容易对错
	PickupBox = CreateDefaultSubobject<UBoxComponent>(TEXT("PickupBox"));
	SetRootComponent(PickupBox);
	PickupBox->SetBoxExtent(FVector(80.f, 80.f, 80.f));

	// QueryOnly：只做检测，绝不参与物理，避免把路过的玩家顶开
	PickupBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickupBox->SetCollisionObjectType(ECC_WorldDynamic);

	// 先全忽略，再单独放开 Pawn。
	// 只放开 Pawn 而不放开所有通道，是为了让方块、投射物、其他触发器都穿过去不误触。
	PickupBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickupBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 重叠事件要求双方都有这个开关；漏了它是最常见的"重叠没反应"原因
	PickupBox->SetGenerateOverlapEvents(true);

	// 视觉件：纯装饰，不参与任何碰撞（否则会把玩家挡在盒子外面，永远拾取不到）
	PickupMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PickupMesh"));
	PickupMesh->SetupAttachment(PickupBox);
	PickupMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PickupMesh->SetGenerateOverlapEvents(false);

	// 要旋转 / 浮动，移动性必须是 Movable；Static 的组件改变换会被引擎拒绝
	PickupMesh->SetMobility(EComponentMobility::Movable);
}

void ACS_AbilityPickup::BeginPlay()
{
	Super::BeginPlay();

	if (PickupBox)
	{
		// 蓝图里改过的尺寸在这里落地（构造函数里改不了实例值）。
		// 不传 bUpdateOverlaps 而是用默认的 true：
		// 万一玩家出生时就站在盒子里，这一次尺寸更新会立刻补一次重叠检测，
		// 否则要等他走出去再进来才会触发（拾取物这时候"看起来没反应"很费解）。
		PickupBox->SetBoxExtent(PickupExtent);
		PickupBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_AbilityPickup::HandleBeginOverlap);
	}

	if (PickupMesh)
	{
		// 记下初始相对位置：浮动是在这个基准上做正弦偏移，
		// 而不是每帧往上加，避免误差累积把网格体越推越远。
		MeshBaseRelativeLocation = PickupMesh->GetRelativeLocation();
	}

	// 有旋转 / 浮动 / 调试绘制才开 Tick，纯静态盒子零开销
	SetActorTickEnabled(bRotateMesh || bFloatMesh || bShowDebugShape);

	// 配置完整性提示：两种来源都拿不到能力时早点报出来，而不是等玩家踩上去才发现
	const bool bHasAsset = IsValid(Ability);
	const bool bHasNumber = AbilityNumber >= 1 && AbilityNumber <= 3;
	UE_LOG(LogTemp, Log, TEXT("[能力拾取] %s 就绪：能力=%s，编号=%d，范围=%s"),
		*GetName(),
		bHasAsset ? *Ability->GetName() : TEXT("未填资产（按编号用内置默认能力）"),
		AbilityNumber,
		*PickupExtent.ToCompactString());

	if (!bHasAsset && !bHasNumber)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[能力拾取] %s 既没有配置能力资产，编号 %d 也不在 1~3 范围内，踩上去不会给任何能力。"),
			*GetName(), AbilityNumber);
	}
}

void ACS_AbilityPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bDroppingToGround)
	{
		AdvanceDropToGround(DeltaSeconds);
	}

	if (!PickupMesh)
	{
		return;
	}

	// 自转：绕 Z 轴匀速转，让摆件看起来是"活"的
	if (bRotateMesh && RotationSpeed > 0.f)
	{
		PickupMesh->AddLocalRotation(FRotator(0.f, RotationSpeed * DeltaSeconds, 0.f));
	}

	// 下落途中不浮动：正弦偏移和落体叠在一起，方块会看起来一顿一顿的
	if (!bDroppingToGround && bFloatMesh && FloatAmplitude > 0.f && FloatSpeed > 0.f)
	{
		FloatElapsedTime += DeltaSeconds;

		const float OffsetZ = FMath::Sin(FloatElapsedTime * FloatSpeed) * FloatAmplitude;
		PickupMesh->SetRelativeLocation(MeshBaseRelativeLocation + FVector(0.f, 0.f, OffsetZ));
	}

#if ENABLE_DRAW_DEBUG
	if (bShowDebugShape && PickupBox)
	{
		DrawDebugBox(GetWorld(), PickupBox->GetComponentLocation(),
			PickupBox->GetUnscaledBoxExtent(), PickupBox->GetComponentQuat(),
			bPickedUp ? FColor::Silver : FColor::Green,
			/*bPersistentLines=*/false, /*LifeTime=*/0.f, /*DepthPriority=*/0, /*Thickness=*/2.f);
	}
#endif
}

void ACS_AbilityPickup::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (bPickedUp)
	{
		return;
	}

	// 只认玩家：敌人自己走进去、方块飞过去都不该拿走能力
	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor);
	if (!Player || !Player->IsPlayerControlled())
	{
		return;
	}

	TryPickup(Player);
}

bool ACS_AbilityPickup::TryPickup(ACS_PlayerCharacter* Player)
{
	if (bPickedUp)
	{
		return false;
	}

	if (!IsValid(Player))
	{
		return false;
	}

	UCS_AbilityCollectionComponent* Collection = Player->FindComponentByClass<UCS_AbilityCollectionComponent>();
	if (!Collection)
	{
		// 不标成已拿走：玩家角色补上组件后，这个盒子还能再用
		UE_LOG(LogTemp, Warning,
			TEXT("[能力拾取] %s 身上没有 CS 能力集合组件，%s 无法发放。"),
			*GetNameSafe(Player), *GetName());
		return false;
	}

	// 默认能力的 Outer 用组件而不是 this：
	// 本 Actor 发完就销毁，挂在它身上的临时 UObject 会跟着变成垃圾。
	UCS_CubeAbilityDataAsset* AbilityToGrant = ResolveAbility(Collection);
	if (!IsValid(AbilityToGrant))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[能力拾取] %s 解析不出能力（资产为空且编号 %d 非法），无法发放。"),
			*GetName(), AbilityNumber);
		return false;
	}

	// 编号优先：资产为空时按 AbilityNumber 落格；
	// 填了资产就尊重资产自己的 Slot，避免"盒子上写 3、资产配的是 1"这种错位。
	const int32 SlotNumber = IsValid(Ability) ? AbilityToGrant->GetAbilityNumber() : AbilityNumber;

	bPickedUp = true;

	// 先关碰撞再销毁：Destroy 要到帧末生效，这一帧里角色还可能再次触发重叠
	if (PickupBox)
	{
		PickupBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PickupBox->SetGenerateOverlapEvents(false);
	}

	const bool bNewlyUnlocked = Collection->GrantAbilityByNumber(SlotNumber, AbilityToGrant);

	UE_LOG(LogTemp, Log, TEXT("[能力拾取] %s 拾取 %s → 能力 %s（编号 %d，%s）"),
		*GetNameSafe(Player), *GetName(),
		*GetNameSafe(AbilityToGrant), SlotNumber,
		bNewlyUnlocked ? TEXT("新解锁") : TEXT("已拥有，仅刷新"));

	// 弹出用法说明：拿到新能力后立刻告诉玩家怎么用。
	// 不做成"只弹一次"——不同能力内容不同，重复捡同一个也值得再看一眼。
	if (ACS_PlayerController* PC = Cast<ACS_PlayerController>(Player->GetController()))
	{
		PC->ShowAbilityTip(AbilityToGrant);
	}

	Destroy();
	return true;
}


UCS_CubeAbilityDataAsset* ACS_AbilityPickup::ResolveAbility(UObject* GrantTarget) const
{
	// 1) 蓝图里配了资产（或由敌人掉落时注入）：直接用，
	//    参数（颜色、图标、方块类）都来自资产
	if (IsValid(Ability))
	{
		return Ability;
	}

	// 2) 没配资产：按编号造一份内置默认能力（和调试键走同一套兜底）
	if (AbilityNumber >= 1 && AbilityNumber <= 3)
	{
		return UCS_CubeAbilityDataAsset::CreateDefaultAbility(GrantTarget, AbilityNumber);
	}

	return nullptr;
}


void ACS_AbilityPickup::StartDropToGround(float RestHeightAboveGround)
{
	UWorld* World = GetWorld();
	if (!World || bPickedUp || bDroppingToGround)
	{
		return;
	}

	// 往下找第一块真正的地面。Pawn 的胶囊会挡住 WorldStatic 通道，
	// 跳过它们，否则方块会落在敌人尸体或玩家头顶上。
	const FVector Start = GetActorLocation();
	const FVector End = Start - FVector(0.f, 0.f, 8000.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_PickupDrop), false, this);
	if (AActor* OwnerActor = GetOwner())
	{
		Params.AddIgnoredActor(OwnerActor);
	}

	TArray<FHitResult> Hits;
	if (!World->LineTraceMultiByChannel(Hits, Start, End, ECC_WorldStatic, Params))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[能力拾取] %s 下方 80m 内没有地面，空中掉落保持在原地。"),
			*GetName());
		return;
	}

	const FHitResult* GroundHit = nullptr;
	for (const FHitResult& Hit : Hits)
	{
		if (!Hit.bBlockingHit)
		{
			continue;
		}
		if (const AActor* HitActor = Hit.GetActor())
		{
			if (HitActor->IsA<APawn>())
			{
				continue;
			}
		}
		GroundHit = &Hit;
		break;
	}

	if (!GroundHit)
	{
		return;
	}

	const float RestZ = GroundHit->ImpactPoint.Z + FMath::Max(0.f, RestHeightAboveGround);
	// 已经贴着目标高度（地上死亡）就不要再掉，避免生成点被拉进地板。
	if (Start.Z - RestZ <= FMath::Max(0.f, DropMinHeight))
	{
		return;
	}

	DropTargetZ = RestZ;
	// 速度配成 0 时直接放到地上，避免 Tick 里一步都走不了、悬浮也永远不回来
	if (DropSpeed <= 0.f)
	{
		const FVector Current = GetActorLocation();
		SetActorLocation(FVector(Current.X, Current.Y, DropTargetZ));
		FinishDropToGround();
		return;
	}

	bDroppingToGround = true;
	// 下落期间必须 Tick；关卡里只转不掉的盒子本来就会开着
	SetActorTickEnabled(true);
}

void ACS_AbilityPickup::AdvanceDropToGround(float DeltaSeconds)
{
	const FVector Current = GetActorLocation();
	const float Step = FMath::Max(0.f, DropSpeed) * DeltaSeconds;
	const float NewZ = FMath::Max(DropTargetZ, Current.Z - Step);
	// 不扫掠：拾取盒是 QueryOnly，扫掠撞不到地板，反而会把玩家顶开的路径搅进来。
	// 目标高度已经由落地那条射线定好了。
	SetActorLocation(FVector(Current.X, Current.Y, NewZ));

	if (NewZ <= DropTargetZ + 1.f)
	{
		FinishDropToGround();
	}
}

void ACS_AbilityPickup::FinishDropToGround()
{
	bDroppingToGround = false;
	const FVector Current = GetActorLocation();
	SetActorLocation(FVector(Current.X, Current.Y, DropTargetZ));

	// 落地后再从 0 开始正弦，避免半空攒的相位让方块猛地一跳
	FloatElapsedTime = 0.f;
	if (PickupMesh)
	{
		PickupMesh->SetRelativeLocation(MeshBaseRelativeLocation);
	}

	if (!(bRotateMesh || bFloatMesh || bShowDebugShape))
	{
		SetActorTickEnabled(false);
	}
}

void ACS_AbilityPickup::SetAbilityToGrant(UCS_CubeAbilityDataAsset* InAbility)
{
	if (!IsValid(InAbility))
	{
		return;
	}

	Ability = InAbility;

	// 编号也一起对齐：TryPickup 在有资产时读资产自己的 Slot，
	// 但日志 / 调试面板显示的是这个字段，两边不一致会看得很困惑。
	AbilityNumber = InAbility->GetAbilityNumber();
}
