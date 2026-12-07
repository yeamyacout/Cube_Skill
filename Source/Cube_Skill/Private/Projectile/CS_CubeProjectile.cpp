// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_CubeProjectile.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_ElementComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Interface/CS_TrailInterfaces.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "NiagaraComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

#define CS_CUBE_MESH_PATH TEXT("/Engine/BasicShapes/Cube.Cube")

DEFINE_LOG_CATEGORY_STATIC(LogCSCube, Log, All);

// 回收到达判定频率（秒），约 60fps
#define CS_RECALL_CHECK_INTERVAL 0.016f
// 推动敌人频率（秒）
#define CS_ENEMY_PUSH_INTERVAL 0.033f

ACS_CubeProjectile::ACS_CubeProjectile()
{
	// 不使用 Tick：碰撞靠事件、检测靠定时器
	PrimaryActorTick.bCanEverTick = false;

	// ---------- 碰撞球（根组件） ----------
	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionComponent"));
	SetRootComponent(CollisionComponent);

	// 必须设为 Movable，否则 ProjectileMovementComponent 无法移动它
	// （会报 "CollisionComponent的移动性必须为可移动" 警告）
	CollisionComponent->SetMobility(EComponentMobility::Movable);

	CollisionComponent->InitSphereRadius(20.f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionComponent->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);

	// 不开这个 OnComponentHit 不会触发
	CollisionComponent->SetNotifyRigidBodyCollision(true);

	// ---------- 视觉网格 ----------
	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(CollisionComponent);

	// 同样必须是 Movable（StaticMeshComponent 默认是 Static）
	MeshComponent->SetMobility(EComponentMobility::Movable);

	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(CS_CUBE_MESH_PATH);
	if (CubeMesh.Succeeded())
	{
		MeshComponent->SetStaticMesh(CubeMesh.Object);
	}

	// ---------- 移动组件 ----------
	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionComponent;
	ProjectileMovement->bRotationFollowsVelocity = false;
	ProjectileMovement->bSweepCollision = true;
	ProjectileMovement->bAutoActivate = false;
	ProjectileMovement->Velocity = FVector::ZeroVector;

	// 速度完全由 Velocity 控制。
	// InitialSpeed > 0 会让组件用 InitialSpeed 重算速度，覆盖我们设的值。
	ProjectileMovement->InitialSpeed = 0.f;
	ProjectileMovement->MaxSpeed = InitialSpeed;

	// 开启 Bounce 但弹性 0：bShouldBounce=false 时碰撞后引擎会 StopSimulating()
	// 并把 UpdatedComponent 置 NULL，移动组件会彻底失效。
	ProjectileMovement->bShouldBounce = true;
	ProjectileMovement->Bounciness = 0.f;
	ProjectileMovement->Friction = 0.f;
	ProjectileMovement->ProjectileGravityScale = 0.f;
}


void ACS_CubeProjectile::SetMeshRelativeScale(const FVector& NewScale)
{
	if (MeshComponent)
	{
		MeshComponent->SetRelativeScale3D(NewScale);
	}

	// 碰撞球半径跟随网格缩放：
	// 引擎内置 Cube 边长 100，缩放 S 后视觉边长 = 100 * S，
	// 碰撞球半径取视觉边长的一半，让球正好内切方块。
	// 之前写成 100 * S（= CubeSize）导致判定球是方块的两倍大，
	// 飞行时很容易在出生保护期内就压到地面，Hit 被忽略后表现成“穿墙不回收”。
	if (CollisionComponent)
	{
		const float MaxScale = FMath::Max3(NewScale.X, NewScale.Y, NewScale.Z);
		CollisionComponent->SetSphereRadius(50.f * MaxScale);
	}
}


void ACS_CubeProjectile::BeginPlay()
{
	Super::BeginPlay();

	UE_LOG(LogCSCube, Log, TEXT("[方块] %s（%s）BeginPlay：碰撞=%d 球半径=%.1f 任何碰撞回收=%d"),
		*GetNameSafe(this), *GetClass()->GetName(),
		bEnableCollisionDetection ? 1 : 0,
		CollisionComponent ? CollisionComponent->GetScaledSphereRadius() : -1.f,
		bRecallOnAnyImpact ? 1 : 0);

	// 米 → 厘米
	MaxTravelDistance = MaxTravelDistanceMeters * 100.f;

	// 音效：发射音 + 飞行循环音（火焰/自然会在蓝图里配 LoopSound）
	PlayLaunchSound();
	StartLoopSound();

	// 记录发射时刻，供 MaxFlightTime 判定
	if (UWorld* World = GetWorld())
	{
		FlightStartTime = World->GetTimeSeconds();
	}

	// 保险：确保组件是 Movable（蓝图可能把 Mobility 改回 Static）
	if (CollisionComponent)
	{
		CollisionComponent->SetMobility(EComponentMobility::Movable);
	}
	if (MeshComponent)
	{
		MeshComponent->SetMobility(EComponentMobility::Movable);
	}

	// ---------- 尺寸由 CubeSize 控制 ----------
	// 引擎内置 Cube 边长 100cm，缩放 = CubeSize/100 时视觉边长等于 CubeSize。
	// 会覆盖蓝图里设置的网格缩放。
	SetMeshRelativeScale(FVector(CubeSize / 100.f));

	// ---------- 应用颜色 ----------
	// 用引擎自带的 BasicShapeMaterial（带 Color 参数），
	// 不用为每种方块单独创建材质资产。
	if (bUseCubeColor && MeshComponent)
	{
		UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
			nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

		if (BaseMat)
		{
			// 创建动态材质实例，这样可以按方块改颜色而不影响其他方块
			UMaterialInstanceDynamic* DynMat = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (DynMat)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), CubeColor);
				MeshComponent->SetMaterial(0, DynMat);
			}
		}
	}

	// 碰撞球大小已在 SetMeshRelativeScale 中随网格同步设置

	ProjectileMovement->MaxSpeed = InitialSpeed + 1.f;
	ProjectileMovement->ProjectileGravityScale = GravityScale;

	// 忽略发射者身上的所有碰撞组件（含胶囊、相机、弹簧臂）
	if (bIgnoreOwner && GetOwner())
	{
		AActor* OwnerActor = GetOwner();
		CollisionComponent->IgnoreActorWhenMoving(OwnerActor, true);

		TArray<UPrimitiveComponent*> OwnerPrims;
		OwnerActor->GetComponents<UPrimitiveComponent>(OwnerPrims);
		for (UPrimitiveComponent* Comp : OwnerPrims)
		{
			if (Comp && Comp != CollisionComponent)
			{
				CollisionComponent->IgnoreComponentWhenMoving(Comp, true);
			}
		}

		if (APawn* OwnerPawn = Cast<APawn>(OwnerActor))
		{
			if (AController* Ctrl = OwnerPawn->GetController())
			{
				TArray<UPrimitiveComponent*> CtrlPrims;
				Ctrl->GetComponents<UPrimitiveComponent>(CtrlPrims);
				for (UPrimitiveComponent* C : CtrlPrims)
				{
					if (C)
					{
						CollisionComponent->IgnoreComponentWhenMoving(C, true);
					}
				}
			}
		}
	}

	CollisionComponent->OnComponentHit.AddDynamic(this, &ACS_CubeProjectile::OnProjectileHit);

	// 出生保护：方块生成时可能与玩家重叠，先忽略碰撞一小段时间
	bCollisionArmed = (SpawnCollisionGraceTime <= 0.f);
	if (!bCollisionArmed)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				SpawnGraceTimerHandle, this,
				&ACS_CubeProjectile::ArmCollision,
				SpawnCollisionGraceTime, false);
		}
		else
		{
			bCollisionArmed = true;
		}
	}

	if (bHasPendingLaunch)
	{
		ApplyLaunchVelocity();
	}
}


void ACS_CubeProjectile::ArmCollision()
{
	bCollisionArmed = true;
}


void ACS_CubeProjectile::LaunchInDirection(const FVector& Direction)
{
	if (Direction.IsNearlyZero())
	{
		return;
	}

	PendingLaunchDirection = Direction.GetSafeNormal();
	bHasPendingLaunch = true;
	ApplyLaunchVelocity();
}


void ACS_CubeProjectile::RestartMovement(const FVector& NewVelocity)
{
	if (!ProjectileMovement)
	{
		return;
	}

	// InitialSpeed 必须为 0，否则组件会用重算速度覆盖我们设的值
	ProjectileMovement->InitialSpeed = 0.f;

	// 重绑 UpdatedComponent：碰撞后它会被置 NULL，不重绑就动不了
	ProjectileMovement->SetUpdatedComponent(CollisionComponent);
	ProjectileMovement->bSimulationEnabled = true;
	ProjectileMovement->SetComponentTickEnabled(true);
	ProjectileMovement->Activate(true);

	ProjectileMovement->Velocity = NewVelocity;
	ProjectileMovement->UpdateComponentVelocity();
	ProjectileMovement->Velocity = NewVelocity;
}


void ACS_CubeProjectile::ApplyLaunchVelocity()
{
	if (!ProjectileMovement || !bHasPendingLaunch)
	{
		return;
	}

	bSwitchedToPhysics = false;
	AlreadyHitEnemies.Reset();

	// 应用「是否可以有碰撞」开关
	if (CollisionComponent)
	{
		if (bEnableCollisionDetection)
		{
			// 正常：物理碰撞 + 查询
			CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			CollisionComponent->SetCollisionResponseToAllChannels(ECR_Block);
			CollisionComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			CollisionComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		}
		else
		{
			// 穿透模式：
			//   用 QueryOnly + 全部 Overlap —— 扫掠时不再阻挡（能穿过去），
			//   但 Overlap 查询仍然有效（球形检测敌人依然生效）。
			//
			// 注意：不能只改成 QueryOnly 而不改响应，
			// 因为 Block 响应在 QueryOnly 下仍会让移动组件被挡住。
			CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			CollisionComponent->SetCollisionResponseToAllChannels(ECR_Overlap);
			CollisionComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			CollisionComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		}
	}

	const FVector LaunchVel = PendingLaunchDirection * InitialSpeed;

	UE_LOG(LogCSCube, Log, TEXT("[发射] %s（%s）碰撞开关=%d 组件状态=%d 初速=%.0f"),
		*GetNameSafe(this), *GetClass()->GetName(),
		bEnableCollisionDetection ? 1 : 0,
		CollisionComponent ? (int32)CollisionComponent->GetCollisionEnabled() : -1,
		InitialSpeed);

	ProjectileMovement->MaxSpeed = InitialSpeed + 1.f;
	ProjectileMovement->ProjectileGravityScale = GravityScale;

	RestartMovement(LaunchVel);

	bIsFlying = true;
	bHasCollided = false;
	bIsReturning = false;
	SetState(ECSProjectileState::Flying);

	LaunchOrigin = GetActorLocation();
	bLaunchOriginValid = true;
	LaunchStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 距离检测（低频）
	World->GetTimerManager().SetTimer(
		DistanceCheckTimerHandle, this,
		&ACS_CubeProjectile::CheckTravelDistance,
		DistanceCheckInterval, true);

	// 敌人范围检测（球形 Overlap，不依赖物理碰撞）
	World->GetTimerManager().SetTimer(
		EnemyDetectTimerHandle, this,
		&ACS_CubeProjectile::CheckNearbyEnemies,
		EnemyDetectInterval, true);

	// 立刻检测一次：贴脸发射时方块一出生就在敌人旁边
	CheckNearbyEnemies();
}


void ACS_CubeProjectile::DrawDetectDebugSphere(const FVector& Center, float Radius, const FColor& DrawColor,
	float LifeTime, TConstArrayView<TWeakObjectPtr<ACS_EnemyCharacter>> HitEnemies) const
{
#if ENABLE_DRAW_DEBUG
	if (!bShowDebugDraw)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// bPersistentLines=false + LifeTime：靠"下一帧把上一帧顶掉"实现单球刷新，
	// 不用每帧手动清理，也不会因为 30Hz 检测而堆积成一片。
	DrawDebugSphere(World, Center, Radius, /*Segments=*/16, DrawColor,
		/*bPersistentLines=*/false, LifeTime, /*DepthPriority=*/0, /*Thickness=*/1.2f);

	// 在扫到的敌人位置打点 + 连线：能一眼看出"这次扫描到底锁定了谁"
	for (const TWeakObjectPtr<ACS_EnemyCharacter>& WeakEnemy : HitEnemies)
	{
		if (const ACS_EnemyCharacter* Enemy = WeakEnemy.Get())
		{
			const FVector EnemyLoc = Enemy->GetActorLocation();
			DrawDebugLine(World, Center, EnemyLoc, DrawColor, false, LifeTime, 0, 1.5f);
			DrawDebugPoint(World, EnemyLoc, /*Size=*/12.f, DrawColor, false, LifeTime);
		}
	}
#endif // ENABLE_DRAW_DEBUG
}


FGameplayTag ACS_CubeProjectile::GetCubeTag() const
{
	// 基类无元素概念；子类（雷电/自然/火焰）各自覆盖。
	return FGameplayTag();
}


void ACS_CubeProjectile::GetEnemyDetectSpheres(TArray<FDetectSphere>& OutSpheres) const
{
	// 默认形态：以方块为中心的一个球。
	// 子类想要"多面攻击"就覆盖这个函数，返回自己的球。
	OutSpheres.Add(FDetectSphere(GetActorLocation(), EnemyDetectRadius));
}


void ACS_CubeProjectile::CheckNearbyEnemies()
{
	// 火焰方块关闭基类检测：它的判定完全由火舌负责，
	// 否则方块飞过敌人就会挂火，和火舌重复。
	if (!bEnableBaseEnemyDetection)
	{
		return;
	}

	// 已销毁/已回收完毕就彻底停掉
	if (State == ECSProjectileState::Recalled)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(EnemyDetectTimerHandle);
		}
		return;
	}

	// 回收飞行途中：默认停止检测，但 bDetectEnemiesWhileReturning 开启时继续检测
	if (bIsReturning && !bDetectEnemiesWhileReturning)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(EnemyDetectTimerHandle);
		}
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_EnemyDetect), false, this);
	if (GetOwner())
	{
		QueryParams.AddIgnoredActor(GetOwner());
	}

	// 本帧要检测的所有球形范围：默认只有中心一个球，
	// 子类（如自然方块）可覆盖成"左右两面各一个球"。
	TArray<FDetectSphere> DetectSpheres;
	GetEnemyDetectSpheres(DetectSpheres);

	if (DetectSpheres.Num() == 0)
	{
		return;
	}

	TArray<FOverlapResult> Overlaps;

	// Overlap 对同一个敌人会返回多条结果（敌人有多个碰撞体），
	// 多个检测球之间也会重复扫到同一个敌人，必须统一去重，
	// 否则一次检测会对同一敌人重复命中 N 次
	// （表现为"敌人一直受攻击 + 特效刷屏"）。
	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	// 敌方物体类型 + 轨迹点类型。轨迹点必须设成 ECC_WorldDynamic 才会被这里扫到。
	//
	// 注意必须同时查 Enemy 通道（ECC_GameTraceChannel1）：
	// 敌人胶囊的 Object Type 已经改成这个自定义通道了
	// （为了支持"只挡敌人不挡玩家"的物件），
	// 只查 ECC_Pawn 会完全扫不到敌人——表现为"方块穿过去没伤害、雷电也不锁定"。
	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_GameTraceChannel1);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	for (const FDetectSphere& Sphere : DetectSpheres)
	{
		if (Sphere.Radius <= 0.f)
		{
			continue;
		}

		Overlaps.Reset();

		if (!World->OverlapMultiByObjectType(
			Overlaps, Sphere.Center, FQuat::Identity,
			ObjectParams,
			FCollisionShape::MakeSphere(Sphere.Radius), QueryParams))
		{
			continue;
		}

		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Other = Overlap.GetActor();
			if (!Other || Other == this)
			{
				continue;
			}

			// 敌人：正常结算
			if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Other))
			{
				UniqueEnemies.Add(Found);
				continue;
			}

			// 轨迹点：用接口判断（不 Cast 具体类，方便以后扩展新轨迹类型）。
			// 只有"激活性"元素才触发轨迹（雷电/火焰），
			// 自然方块是轨迹的制造者，它飞过自己的或其他自然轨迹时不应触发，
			// 否则新轨迹一生成就会把之前留下的轨迹染成紫色。
			if (Other->Implements<UCS_TrailReactive>() && CanTriggerTrails())
			{
				ICS_TrailReactive::Execute_OnCubeOverlap(Other, this, GetCubeTag());
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	// 调试绘制放在"是否找到敌人"判断之前：
	// 没扫到敌人时同样要画出空球，否则最该排查的"范围根本没覆盖到"反而看不见。
	// 每个检测球都画（自然方块是左右两面共两个）。
	if (bShowDebugDraw)
	{
		TArray<TWeakObjectPtr<ACS_EnemyCharacter>> DebugHits;
		DebugHits.Reserve(UniqueEnemies.Num());
		for (ACS_EnemyCharacter* Found : UniqueEnemies)
		{
			DebugHits.Add(Found);
		}

		// 扫到敌人画青色，空球画红色，一眼区分"覆盖到了"和"没覆盖到"
		const FColor DebugColor = UniqueEnemies.Num() > 0 ? FColor::Cyan : FColor::Red;
		for (const FDetectSphere& Sphere : DetectSpheres)
		{
			DrawDetectDebugSphere(Sphere.Center, Sphere.Radius, DebugColor,
				EnemyDetectInterval, DebugHits);
		}
	}
#endif

	if (UniqueEnemies.Num() == 0)
	{
		return;
	}

	UE_LOG(LogCSCube, Log, TEXT("[扫描] %s 扫到 %d 个敌人（半径=%.0f）"),
		*GetName(), UniqueEnemies.Num(), EnemyDetectRadius);

	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy)
		{
			continue;
		}

		// 去重：默认同一敌人只命中一次；
		// bAllowRepeatEnemyHit 开启后，每轮检测都会重新命中（但每轮只命中一次）。
		if (!bAllowRepeatEnemyHit && AlreadyHitEnemies.Contains(Enemy))
		{
			continue;
		}

		// 推力方向 = 方块飞行方向
		FVector PushDir = ProjectileMovement
			? ProjectileMovement->Velocity.GetSafeNormal()
			: PendingLaunchDirection;
		if (PushDir.IsNearlyZero())
		{
			PushDir = PendingLaunchDirection;
		}

		AlreadyHitEnemies.Add(Enemy);
		ProcessEnemyHit(Enemy, PushDir);

		// 允许重复命中时不再 break，一轮处理范围内全部敌人
		if (!bAllowRepeatEnemyHit)
		{
			break;
		}
	}
}


void ACS_CubeProjectile::CheckTravelDistance()
{
	if (bIsReturning || State == ECSProjectileState::Recalled)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);
		}
		return;
	}

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);
		}
		SetState(ECSProjectileState::Recalled);
		Destroy();
		return;
	}

	// 飞行时间上限：和距离上限互为保险，谁先到谁回收
	if (MaxFlightTime > 0.f)
	{
		if (UWorld* World = GetWorld())
		{
			if (World->GetTimeSeconds() - FlightStartTime >= MaxFlightTime)
			{
				World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);
				StartRecall();
				return;
			}
		}
	}

	// 兜底：飞行中但速度几乎为 0（碰撞事件没触发 / 被卡住）
	// 注意放在超距判定之前，避免撞墙后飞不回来却一直等到超距。
	if (!bHasCollided && !bIsReturning && bIsFlying && ProjectileMovement)
	{
		const float Speed = ProjectileMovement->Velocity.Size();
		const float Elapsed = GetWorld()->GetTimeSeconds() - LaunchStartTime;
		if (Elapsed > 0.3f && Speed < 20.f)
		{
			UE_LOG(LogCSCube, Warning,
				TEXT("[命中] %s 飞行中速度异常（%.1f cm/s），判定被挡住 → 兜底回收"),
				*GetNameSafe(this), Speed);
			bHasCollided = true;
			SetState(ECSProjectileState::Blocked);
			StartRecall();
			return;
		}
	}

	const float DistToOwner = FVector::Dist(GetActorLocation(), OwnerActor->GetActorLocation());

	// 超距回收（无论是否碰撞过、是否已转物理，都要生效）
	if (DistToOwner >= MaxTravelDistance)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);
			World->GetTimerManager().ClearTimer(RecallDelayTimerHandle);
		}
		StartRecall();
		return;
	}

	// 卡死兜底：贴墙/贴地/墙角时方块可能嵌在障碍里，碰撞检测不到，
	// 若离玩家很近且几乎不动，判定卡死直接回收。
	if (!bHasCollided && !bSwitchedToPhysics)
	{
		const float Speed = ProjectileMovement ? ProjectileMovement->Velocity.Size() : 0.f;

		if (DistToOwner <= StuckTeleportRecoverDistance && Speed <= StuckSpeedThreshold)
		{
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);
				World->GetTimerManager().ClearTimer(EnemyDetectTimerHandle);
				World->GetTimerManager().ClearTimer(RecallDelayTimerHandle);
			}

			SetState(ECSProjectileState::Recalled);
			Destroy();
		}
	}
}


void ACS_CubeProjectile::ProcessEnemyHit(ACS_EnemyCharacter* Enemy, const FVector& PushDir, bool bPhysicalContact)
{
	if (!Enemy)
	{
		return;
	}

	UE_LOG(LogCSCube, Log, TEXT("[敌人命中] %s 命中 %s（物理接触=%d）"),
		*GetName(), *Enemy->GetName(), bPhysicalContact ? 1 : 0);

	// 推力方向严格投影到水平面，敌人只沿此方向后退
	LockedPushDirection = FVector(PushDir.X, PushDir.Y, 0.f).GetSafeNormal();

	// 记录撞击时的飞行速度，用于穿透后恢复
	const FVector PreservedVelocity = ProjectileMovement
		? ProjectileMovement->Velocity
		: PendingLaunchDirection * InitialSpeed;

	// 「是否可以弹开敌人」关闭时，跳过推敌部分
	const bool bShouldPush = bEnableEnemyKnockback && !LockedPushDirection.IsNearlyZero();

	// 子类扩展点：施加各自的特殊效果（灼烧 / 感电 / 减速等）
	// 必须放在推敌逻辑之外 —— 雷电方块关闭了击退，
	// 若放在 if 块内会导致范围伤害与命中特效完全不触发。
	OnEnemyHitEffect(Enemy);

	if (bShouldPush)
	{
		if (bIsPushingEnemy)
		{
			StopEnemyPush();
		}

		if (UCharacterMovementComponent* EnemyMove = Enemy->GetCharacterMovement())
		{
			SavedEnemyMaxWalkSpeed = EnemyMove->MaxWalkSpeed;
			SavedEnemyBrakingDeceleration = EnemyMove->BrakingDecelerationWalking;
		}

		// 锁 AI，不要求落地解除（水平推时敌人全程贴地）
		Enemy->StartKnockback(EnemyKnockbackLockTime, /*bRequireLandingToEnd=*/false);

		bIsPushingEnemy = true;
		PushedEnemy = Enemy;

		// ---------- 让方块穿透这个敌人 ----------
		// 注意：IgnoreActorWhenMoving 在 OnHit 回调里调用已经太晚，
		// 物理扫掠在回调之前就完成了碰撞判定，方块这一帧已被挡住。
		// 但下一帧开始生效，配合下面的"恢复速度"就能穿过去。
		CollisionComponent->IgnoreActorWhenMoving(Enemy, true);

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				PushTimerHandle, this,
				&ACS_CubeProjectile::ApplyEnemyPush,
				CS_ENEMY_PUSH_INTERVAL, true);

			ApplyEnemyPush();

			World->GetTimerManager().SetTimer(
				PushStopTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [this]() { StopEnemyPush(); }),
				EnemyPushDuration, false);
		}
	}

	// ---------- 方块继续向前飞行（穿透）----------
	//
	// 撞到敌人不转物理、不停住、不回收，
	// 只把速度恢复成撞击前的值，让方块继续沿原方向飞。
	// 配合上面的 IgnoreActorWhenMoving，下一帧起就不会再被该敌人挡住。
	if (ProjectileMovement)
	{
		// 若方块已经因为碰撞被清速，这里恢复
		if (PreservedVelocity.SizeSquared() > 1.f)
		{
			RestartMovement(PreservedVelocity);
		}
	}

	// 只把敌人记为"已命中"，方块本身保持 Flying 状态
	// 不设置 bHasCollided，不切换状态，不启动回收
	// （除非开了「撞任何物体立刻收回」且这次是本体真的撞上，而不是范围检测）
	if (bRecallOnAnyImpact && bPhysicalContact)
	{
		StartRecall();
	}
}


void ACS_CubeProjectile::HitEnemyImmediately(ACS_EnemyCharacter* Enemy, const FVector& Direction)
{
	ProcessEnemyHit(Enemy, Direction, /*bPhysicalContact=*/true);
}


void ACS_CubeProjectile::ApplyEnemyPush()
{
	ACS_EnemyCharacter* Enemy = PushedEnemy.Get();
	if (!Enemy)
	{
		StopEnemyPush();
		return;
	}

	// 通过敌人的接口，让它在自己的 Tick 里每帧压速度
	Enemy->SetKnockbackVelocityOverride(LockedPushDirection * EnemyPushSpeed, true);
}


void ACS_CubeProjectile::StopEnemyPush()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PushTimerHandle);
		World->GetTimerManager().ClearTimer(PushStopTimerHandle);
	}

	if (ACS_EnemyCharacter* Enemy = PushedEnemy.Get())
	{
		Enemy->SetKnockbackVelocityOverride(FVector::ZeroVector, false);

		if (UCharacterMovementComponent* MoveComp = Enemy->GetCharacterMovement())
		{
			MoveComp->MaxWalkSpeed = SavedEnemyMaxWalkSpeed;
			MoveComp->BrakingDecelerationWalking = SavedEnemyBrakingDeceleration;
		}
	}

	bIsPushingEnemy = false;
	PushedEnemy = nullptr;
}


void ACS_CubeProjectile::OnProjectileHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	UE_LOG(LogCSCube, Log, TEXT("[命中] %s（%s）撞到 %s（armed=%d collided=%d returning=%d）"),
		*GetNameSafe(this), *GetClass()->GetName(), *GetNameSafe(OtherActor),
		bCollisionArmed ? 1 : 0, bHasCollided ? 1 : 0, bIsReturning ? 1 : 0);

	// 出生保护期内只忽略“发射者自己”，墙 / 地面 / 敌人照常处理。
	// 旧逻辑会忽略保护期内的一切碰撞：方块出生时若已经蹭到地面或敌人，
	// 这次 Hit 被丢掉后再也不会重新触发，表现就是“撞了不回收、继续飞”。
	if (!bCollisionArmed)
	{
		if (bIgnoreOwner && OtherActor == GetOwner())
		{
			return;
		}
	}

	if (!OtherActor || OtherActor == this)
	{
		return;
	}

	// 命中音效。循环音是否停止交给子类：
	// 火焰方块的喷火声要一直响到回收到手上，
	// 撞到东西只是进入回收，声音不该断。
	PlayImpactSound();

	// 撞到拥有者：正常忽略；但若已转物理并弹回来撞到玩家，说明碰撞流程走完，需开始回收。
	if (bIgnoreOwner && OtherActor == GetOwner())
	{
		if (bSwitchedToPhysics && !bHasCollided)
		{
			bHasCollided = true;
			bIsFlying = false;
			SetState(ECSProjectileState::Blocked);

			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(
					RecallDelayTimerHandle, this,
					&ACS_CubeProjectile::HandleRecallDelayFinished,
					RecallDelayAfterHit, false);
			}
			else
			{
				HandleRecallDelayFinished();
			}
		}
		return;
	}

	// 撞到敌人：交给 ProcessEnemyHit（Overlap 检测已覆盖，这里兜底）
	if (IsEnemyActor(OtherActor))
	{
		if (ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(OtherActor))
		{
			if (!AlreadyHitEnemies.Contains(Enemy))
			{
				FVector PushDir = ProjectileMovement
					? ProjectileMovement->Velocity.GetSafeNormal()
					: PendingLaunchDirection;
				if (PushDir.IsNearlyZero())
				{
					PushDir = PendingLaunchDirection;
				}

				AlreadyHitEnemies.Add(Enemy);
				ProcessEnemyHit(Enemy, PushDir, /*bPhysicalContact=*/true);
			}
			else if (bRecallOnAnyImpact)
			{
				// 范围检测已经命中过这个敌人，但现在是本体真的撞上了：
				// 只触发回收，不重复结算伤害。
				UE_LOG(LogCSCube, Log, TEXT("[命中] %s 本体撞到已检测敌人 %s → 立刻回收"),
					*GetNameSafe(this), *GetNameSafe(Enemy));
				StartRecall();
			}
		}
		return;
	}

	// 撞到墙/地面/道具
	if (bHasCollided || bIsReturning)
	{
		return;
	}

	bHasCollided = true;
	bIsFlying = false;

	// 转刚体（必须先停移动组件，再开物理）
	if (bEnablePhysicsOnImpact)
	{
		SwitchToPhysicsOnImpact(Hit);
	}
	else if (ProjectileMovement)
	{
		ProjectileMovement->Velocity = FVector::ZeroVector;
		ProjectileMovement->UpdateComponentVelocity();
	}

	SetState(ECSProjectileState::Blocked);

	// 「撞任何物体立刻收回」：跳过延迟，直接进入回收
	if (bRecallOnAnyImpact)
	{
		UE_LOG(LogCSCube, Log, TEXT("[命中] %s 墙体命中 → 立刻回收"), *GetNameSafe(this));
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(RecallDelayTimerHandle);
		}
		StartRecall();
		return;
	}

	UE_LOG(LogCSCube, Log, TEXT("[命中] %s 墙体命中 → 延迟 %.2f 秒回收"),
		*GetNameSafe(this), RecallDelayAfterHit);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			RecallDelayTimerHandle, this,
			&ACS_CubeProjectile::HandleRecallDelayFinished,
			RecallDelayAfterHit, false);
	}
	else
	{
		HandleRecallDelayFinished();
	}
}


void ACS_CubeProjectile::SwitchToPhysicsOnImpact(const FHitResult& Hit, bool bIsEnemyImpact)
{
	if (!CollisionComponent)
	{
		return;
	}

	const FVector ImpactVelocity = ProjectileMovement ? ProjectileMovement->Velocity : FVector::ZeroVector;
	const float ImpactSpeed = ImpactVelocity.Size();

	// 第 1 步：停掉并解绑移动组件（必须先做，否则和物理打架）
	if (ProjectileMovement)
	{
		ProjectileMovement->StopMovementImmediately();
		ProjectileMovement->Deactivate();
		ProjectileMovement->SetComponentTickEnabled(false);
		ProjectileMovement->bSimulationEnabled = false;
		ProjectileMovement->SetUpdatedComponent(nullptr);
	}

	// 第 2 步：开启刚体
	CollisionComponent->SetSimulatePhysics(true);
	CollisionComponent->SetMassOverrideInKg(NAME_None, ImpactPhysicsMass, true);
	CollisionComponent->SetLinearDamping(ImpactLinearDamping);
	CollisionComponent->SetAngularDamping(ImpactAngularDamping);
	CollisionComponent->SetEnableGravity(true);

	// 第 3 步：反弹系数（若没有物理材质则跳过，默认行为仍然可用）
	if (UPhysicalMaterial* PhysMat = CollisionComponent->BodyInstance.GetSimplePhysicalMaterial())
	{
		PhysMat->Restitution = ImpactRestitution;
	}

	// 第 4 步：按法线反弹 V' = -V - 2(-V·N)N
	if (ImpactSpeed > 1.f && !Hit.ImpactNormal.IsNearlyZero())
	{
		const FVector N = Hit.ImpactNormal.GetSafeNormal();
		const FVector Reflected = -ImpactVelocity - 2.f * FVector::DotProduct(-ImpactVelocity, N) * N;
		CollisionComponent->SetPhysicsLinearVelocity(Reflected * ImpactRestitution);
	}

	// 第 5 步：随机旋转，让方块翻滚
	// 撞墙与撞敌人分别由蓝图开关控制是否旋转，以及翻转力度
	const bool bAllowRotation = bIsEnemyImpact ? bEnableRotationOnEnemyImpact : bEnableRotationOnSurfaceImpact;
	const float AngularAmount = bIsEnemyImpact ? EnemyImpactAngularImpulse : SurfaceImpactAngularImpulse;

	if (bAllowRotation && AngularAmount > 0.f)
	{
		CollisionComponent->AddAngularImpulseInDegrees(
			FMath::VRand() * AngularAmount, NAME_None, /*bVelChange=*/true);
	}

	bSwitchedToPhysics = true;
}


void ACS_CubeProjectile::RestoreFromPhysics()
{
	if (!bSwitchedToPhysics)
	{
		return;
	}

	if (CollisionComponent)
	{
		CollisionComponent->SetSimulatePhysics(false);
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}

	if (ProjectileMovement)
	{
		ProjectileMovement->bSimulationEnabled = true;
		ProjectileMovement->SetComponentTickEnabled(true);
		ProjectileMovement->SetUpdatedComponent(CollisionComponent);
		ProjectileMovement->Activate(true);
	}

	bSwitchedToPhysics = false;
}


void ACS_CubeProjectile::HandleRecallDelayFinished()
{
	StartRecall();
}


void ACS_CubeProjectile::StartRecall(float ReturnSpeed)
{
	if (bIsReturning || State == ECSProjectileState::Recalled)
	{
		UE_LOG(LogCSCube, Log, TEXT("[回收] %s 忽略：already=%d state=%d"),
			*GetNameSafe(this), bIsReturning ? 1 : 0, (int32)State);
		return;
	}

	UE_LOG(LogCSCube, Log, TEXT("[回收] %s 开始回收（state=%d）"),
		*GetNameSafe(this), (int32)State);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RecallDelayTimerHandle);
		World->GetTimerManager().ClearTimer(DistanceCheckTimerHandle);

		// 敌人检测定时器：只有不开回收检测时才清掉，
		// 否则回收途中会失去检测能力（bDetectEnemiesWhileReturning 开启时保留）。
		if (!bDetectEnemiesWhileReturning)
		{
			World->GetTimerManager().ClearTimer(EnemyDetectTimerHandle);
		}
	}

	StopEnemyPush();

	// 刚体模式切回移动组件（回收要用 Homing）
	RestoreFromPhysics();

	AActor* Target = GetOwner();
	RecallTarget = Target;

	if (!Target)
	{
		SetState(ECSProjectileState::Recalled);
		Destroy();
		return;
	}

	if (ReturnSpeed > 0.f)
	{
		RecallSpeed = ReturnSpeed;
	}

	bIsReturning = true;
	bIsFlying = false;

	if (!ProjectileMovement)
	{
		SetState(ECSProjectileState::Recalled);
		Destroy();
		return;
	}

	ProjectileMovement->ProjectileGravityScale = 0.f;
	ProjectileMovement->MaxSpeed = RecallSpeed + 1.f;

	// 开启引擎内置 Homing 追踪玩家（会自动子步进，不穿模）
	ProjectileMovement->bIsHomingProjectile = true;
	ProjectileMovement->HomingAccelerationMagnitude = RecallHomingAcceleration;
	if (USceneComponent* TargetRoot = Target->GetRootComponent())
	{
		ProjectileMovement->HomingTargetComponent = TargetRoot;
	}

	// ---------- 回收阶段碰撞设置 ----------
	if (bEnableCollisionDetection)
	{
		// 正常模式：保持阻挡，方块会被墙挡住，
		// 但 Homing 每帧朝玩家加速，所以会贴着墙滑动绕回来。
		CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		CollisionComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		CollisionComponent->SetCollisionResponseToChannel(ECC_Destructible, ECR_Block);
	}
	else
	{
		// 穿透模式：回收也保持穿透，直接穿墙飞回玩家，避免卡在墙里。
		CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Overlap);
		CollisionComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
		CollisionComponent->SetCollisionResponseToChannel(ECC_Destructible, ECR_Overlap);
	}

	SetState(ECSProjectileState::Returning);

	// 回收超时：防止被彻底卡死（例如被夹在两堵墙之间）永远飞不回来
	RecallElapsed = 0.f;
	RecallStartTime = 0.f;

	const FVector Dir = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal();
	RestartMovement(Dir.IsNearlyZero() ? FVector::ZeroVector : Dir * RecallSpeed);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			RecallCheckTimerHandle, this,
			&ACS_CubeProjectile::CheckRecallArrival,
			CS_RECALL_CHECK_INTERVAL, true);
	}

	CheckRecallArrival();
}


void ACS_CubeProjectile::CheckRecallArrival()
{
	if (!bIsReturning)
	{
		return;
	}

	AActor* Target = RecallTarget.Get();
	if (!Target)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(RecallCheckTimerHandle);
		}
		bIsReturning = false;
		SetState(ECSProjectileState::Recalled);
		Destroy();
		return;
	}

	const FVector ToTarget = Target->GetActorLocation() - GetActorLocation();

	// 用水平距离判定：贴墙时有高度差，3D 距离可能永远判定不到
	const float Dist2D = FVector(ToTarget.X, ToTarget.Y, 0.f).Size();

	if (Dist2D <= RecallAcceptRadius)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(RecallCheckTimerHandle);
		}
		bIsReturning = false;
		SetState(ECSProjectileState::Recalled);
		Destroy();
		return;
	}

	// 回收超时兜底：方块被夹死时强制销毁
	if (UWorld* World = GetWorld())
	{
		const float Now = World->GetTimeSeconds();
		if (RecallStartTime <= 0.f)
		{
			RecallStartTime = Now;
		}
		else if (Now - RecallStartTime > RecallTimeout)
		{
			World->GetTimerManager().ClearTimer(RecallCheckTimerHandle);
			bIsReturning = false;
			SetState(ECSProjectileState::Recalled);
			Destroy();
			return;
		}
	}

	// 每帧刷新朝玩家的速度，让方块能沿墙滑行
	if (ProjectileMovement)
	{
		const FVector Dir = ToTarget.GetSafeNormal();
		if (!Dir.IsNearlyZero())
		{
			ProjectileMovement->Velocity = Dir * RecallSpeed;
		}
	}
}


bool ACS_CubeProjectile::IsEnemyActor(const AActor* Actor)
{
	return Actor && Actor->IsA<ACS_EnemyCharacter>();
}

void ACS_CubeProjectile::ScheduleDestroyNiagara(UWorld* World, UNiagaraComponent* Comp, float Delay)
{
	if (!World || !Comp)
	{
		return;
	}

	TWeakObjectPtr<UNiagaraComponent> WeakComp(Comp);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(
		Handle,
		FTimerDelegate::CreateWeakLambda(World, [WeakComp]()
		{
			if (UNiagaraComponent* C = WeakComp.Get())
			{
				C->Deactivate();
				C->DestroyComponent();
			}
		}),
		Delay,
		false);
}


FVector ACS_CubeProjectile::GetFlightVelocity() const
{
	return ProjectileMovement ? ProjectileMovement->Velocity : FVector::ZeroVector;
}


void ACS_CubeProjectile::SetState(ECSProjectileState NewState)
{
	if (State == NewState)
	{
		return;
	}

	State = NewState;
	OnStateChanged.Broadcast();
}


ACS_CubeProjectile* ACS_CubeProjectile::SpawnAndLaunch(
	UObject* WorldContextObject,
	const FTransform& SpawnTransform,
	const FVector& Direction,
	AActor* InOwner,
	APawn* InInstigator,
	TSubclassOf<ACS_CubeProjectile> ProjectileClass)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: nullptr;
	if (!World)
	{
		return nullptr;
	}

	FVector FinalDirection = Direction;
	if (FinalDirection.IsNearlyZero())
	{
		FinalDirection = SpawnTransform.GetRotation().GetForwardVector();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = InOwner;
	SpawnParams.Instigator = InInstigator;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	UClass* UseClass = ProjectileClass ? ProjectileClass.Get() : ACS_CubeProjectile::StaticClass();
	ACS_CubeProjectile* Projectile = World->SpawnActor<ACS_CubeProjectile>(
		UseClass, SpawnTransform, SpawnParams);

	if (Projectile)
	{
		Projectile->LaunchInDirection(FinalDirection);
	}

	return Projectile;
}


FCSElementHitContext ACS_CubeProjectile::MakeElementHit(ACS_EnemyCharacter* Target, float Damage,
	const FGameplayTag& ElementTag) const
{
	FCSElementHitContext Context;
	Context.Target = Target;
	Context.Damage = Damage;
	Context.ElementTag = ElementTag;
	Context.DamageSource = const_cast<ACS_CubeProjectile*>(this);
	Context.InstigatorPawn = GetInstigator();
	Context.InstigatorController = GetInstigatorController();
	Context.bApplyPayload = true;
	Context.ChainDepth = 0;
	return Context;
}


void ACS_CubeProjectile::ApplyElementalDamage(const FCSElementHitContext& Context)
{
	if (!Context.Target)
	{
		return;
	}

	// 统一结算：伤害 + 属性/反应
	UCS_ElementComponent::ApplyElementalHit(Context);

	// 表现层挂特效用；C++ 不硬依赖具体 Niagara
	OnElementHit.Broadcast(Context.Target, Context.ElementTag, Context.Damage);
}

// ==================== 音效 ====================

void ACS_CubeProjectile::PlayLaunchSound()
{
	if (!LaunchSound)
	{
		return;
	}

	// 2D 播放：发射音是"玩家自己听到的动作反馈"，
	// 用 AtLocation 会受距离衰减，贴脸发射反而听不清。
	UGameplayStatics::PlaySound2D(this, LaunchSound);
}


void ACS_CubeProjectile::PlayImpactSound()
{
	if (!ImpactSound)
	{
		return;
	}

	// 一次投掷只响一声：雷电子类会在 OnEnemyHitEffect 里手动调用本函数，
	// 一次扫描可能命中多个敌人，不去重会叠成爆音。
	if (bImpactSoundPlayed)
	{
		return;
	}
	bImpactSoundPlayed = true;

	// 命中音改用 2D 播放：
	// 之前用 PlaySoundAtLocation，若音效资源自带的衰减半径很小，
	// 站在敌人旁边也可能完全听不到，排查时很误导。
	// 这是"打中了"的操作反馈，用 2D 保证一定能听到。
	UGameplayStatics::PlaySound2D(this, ImpactSound, ImpactSoundVolume);
}


void ACS_CubeProjectile::StartLoopSound()
{
	if (!LoopSound || !GetWorld())
	{
		return;
	}

	// 用 NewObject + RegisterComponent 自己建组件，而不是 SpawnSoundAttached。
	//
	// SpawnSoundAttached 每次都要现场解析/加载音频资源，
	// 首次播放会有明显延迟（实测半秒以上），听起来就是"声音比画面晚很多"。
	// 自己建组件并提前 SetSound，Play() 时资源已经在内存里，延迟几乎为零。
	if (!LoopSoundComp)
	{
		LoopSoundComp = NewObject<UAudioComponent>(this);
		if (LoopSoundComp)
		{
			LoopSoundComp->SetupAttachment(GetRootComponent());
			LoopSoundComp->RegisterComponent();
			LoopSoundComp->bAutoActivate = false;
			LoopSoundComp->bIsUISound = false;
			LoopSoundComp->bAllowSpatialization = false;
		}
	}

	if (LoopSoundComp)
	{
		LoopSoundComp->SetSound(LoopSound);
		LoopSoundComp->SetVolumeMultiplier(LoopSoundVolume);
		LoopSoundComp->Play();

		UE_LOG(LogCSCube, Log, TEXT("[方块音效] %s 开始循环音：%s"),
			*GetName(), *LoopSound->GetName());
	}
}


void ACS_CubeProjectile::StopLoopSound()
{
	if (LoopSoundComp)
	{
		// Stop 之后必须把 Sound 清掉，否则下一次 SetSound(LoopSound) 会被
		// 判定为"同一个资源"而跳过，导致声音再也播不出来。
		LoopSoundComp->Stop();
		LoopSoundComp->SetSound(nullptr);
		LoopSoundComp->DestroyComponent();
		LoopSoundComp = nullptr;

		UE_LOG(LogCSCube, Log, TEXT("[方块音效] %s 停止循环音"), *GetName());
	}
}


void ACS_CubeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 销毁也走一遍停止：方块可能因为各种原因被直接 Destroy
	// （飞出范围、超时、关卡切换），不在这里收尾循环音会一直响。
	StopLoopSound();

	Super::EndPlay(EndPlayReason);
}