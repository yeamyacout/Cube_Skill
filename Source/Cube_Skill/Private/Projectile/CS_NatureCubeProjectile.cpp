// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_NatureCubeProjectile.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_ElementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_TrailGroup.h"
#include "Projectile/CS_TrailMark.h"
#include "Projectile/CS_TrailFXUtility.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace CSANatureCubeLocals
{
	/** 轨迹标记特效（发射神秘气液体），使用瘴气特效更贴合"毒雾"观感 */
	const TCHAR* const DefaultTrailFXPath = TEXT("/Game/_SplineVFX/NS/NS_Spline_MiasmaBoil.NS_Spline_MiasmaBoil");

	/** 轨迹样条特效蓝图（瘴气），整条路径共用一个 */
	const TCHAR* const DefaultTrailSplineClassPath =
		TEXT("/Game/_SplineVFX/_GenericSource/BP/BP_SplineVFX_MiasmaBoil.BP_SplineVFX_MiasmaBoil_C");

	/** 左右两侧喷毒特效（FlameThrower 资源包里的毒液喷射） */
	const TCHAR* const DefaultSideSprayFXPath = TEXT("/Game/___FlameThrowerDragonBreath/NS/NS_Sprayer_Poison.NS_Sprayer_Poison");

	/**
	 * 延时后自动销毁特效
	 *
	 * 用【世界】作定时器 owner：方块回收后会 Destroy()，
	 * 以方块为 owner 的定时器会一起失效，特效就再也删不掉了。
	 */
	void ScheduleDestroyNiagara(UWorld* World, UNiagaraComponent* Comp, float Delay)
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
			/*bLoop=*/false);
	}

}


ACS_NatureCubeProjectile::ACS_NatureCubeProjectile()
{
	CubeColor = FLinearColor(0.15f, 0.9f, 0.2f, 1.f);   // 绿色，代表自然

	// 碰到任何物体（墙 / 道具 / 敌人身体）立刻收回，不再把敌人弹开
	bEnableCollisionDetection = true;
	bEnablePhysicsOnImpact = false;
	bEnableEnemyKnockback = false;
	bRecallOnAnyImpact = true;
	RecallDelayAfterHit = 0.f;

	// 需要 Tick 来逐帧留下飞行轨迹
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> TrailFinder(CSANatureCubeLocals::DefaultTrailFXPath);
	if (TrailFinder.Succeeded())
	{
		TrailFX = TrailFinder.Object;
	}

	// 轨迹样条蓝图是"整条雾路"的载体，原先只有 EnsureTrailSplineActor 里的字符串
	// LoadClass 引用它 —— 打包后那个类不在包里，自然方块的路径就整条消失。
	// 在 CDO 上显式引用，cook 才会把 _SplineVFX 里这条 BP 一起带进包。
	static ConstructorHelpers::FClassFinder<AActor> TrailSplineFinder(
		CSANatureCubeLocals::DefaultTrailSplineClassPath);
	if (TrailSplineFinder.Succeeded())
	{
		TrailSplineVFXClass = TrailSplineFinder.Class;
	}
}


void ACS_NatureCubeProjectile::BeginPlay()
{
	Super::BeginPlay();

	// 蓝图里可能残留旧值，运行时再强制一次：
	// 本体撞到任何物体立刻收回，不推敌、不转物理。
	bEnableCollisionDetection = true;
	bEnablePhysicsOnImpact = false;
	bEnableEnemyKnockback = false;
	bRecallOnAnyImpact = true;
	RecallDelayAfterHit = 0.f;

	LastTrailLocation = GetActorLocation();
	bTrailStarted = false;
	bTrailActive = true;

	// 状态回调：回收/被阻挡时停掉飞行循环音。
	// 自然方块的飞行音效只需要覆盖"正在飞"这段时间。
	OnStateChanged.AddDynamic(this, &ACS_NatureCubeProjectile::HandleStateChanged);

	// 只有【真的】依赖样条数据接口的特效才必须走整条样条模式。
	// 原因：这类系统的粒子位置由样条采样决定，而样条只能从"所属 Actor 的
	// SplineComponent"取到，直接 SpawnSystemAtLocation 会让粒子全部落到世界原点。
	if (!bUseSplineTrail && CS_TrailFXUtility::IsSplineDependent(TrailFX))
	{
		bUseSplineTrail = true;

		UE_LOG(LogTemp, Warning,
			TEXT("[自然轨迹] TrailFX(%s) 依赖样条数据接口，已切换为整条样条模式（否则粒子会在世界原点）"),
			*GetNameSafe(TrailFX));
	}

	// 生成左右两侧的喷毒特效
	SpawnSideSpray();

	// 启动时打一行模式日志，方便排查"特效在哪出现"这类问题
	UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 模式=%s 特效=%s 间距=%.0f 寿命=%.1f 偏移=(%.0f,%.0f,%.0f)"),
		bUseSplineTrail ? TEXT("整条样条") : TEXT("逐点生成"),
		*GetNameSafe(TrailFX), TrailSpacing, TrailLifetime,
		TrailFXOffset.X, TrailFXOffset.Y, TrailFXOffset.Z);
}


void ACS_NatureCubeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 两侧喷毒跟随方块的两个面
	UpdateSideSprayTransforms();

	// 回收开始后不再生成新轨迹，已生成的轨迹按各自寿命自然消失
	if (bIsReturning || State == ECSProjectileState::Recalled)
	{
		bTrailActive = false;
	}

	if (bTrailActive)
	{
		// 按间距生成轨迹标记，避免每帧都刷组件
		const FVector CurrentLocation = GetActorLocation();
		if (!bTrailStarted || FVector::Dist(CurrentLocation, LastTrailLocation) >= TrailSpacing)
		{
			SpawnTrailMark();
			LastTrailLocation = CurrentLocation;
			bTrailStarted = true;
		}
	}

	// 轨迹的减速/伤害/僵直统一由 ACS_TrailGroup 处理，
	// 方块本身不再维护轨迹点数据。
}


void ACS_NatureCubeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bTrailActive = false;

	// 轨迹的减速/伤害/僵直已全部由 ACS_TrailGroup 接管，
	// 它独立于方块存活，所以这里不需要再做任何交接。
	Super::EndPlay(EndPlayReason);
}


void ACS_NatureCubeProjectile::ApplyHandCubeRotation(const FQuat& ModelRotation)
{
	// 把手上方块的【模型旋转】叠加到方块自身的世界朝向上。
	// 这样方块飞出去后，"左右面" = 它自己模型坐标系的 ±Y，
	// 无论朝世界哪个方向飞，两个球永远贴在它自己的两个面上，
	// 不会像之前那样"换了飞行方向球就飘到方块外面"。
	//
	// 保留原有世界朝向（来自相机）再左乘模型旋转：
	// 既保持方块"朝向飞行方向"的视觉，又把翻转信息带了进去。
	const FQuat NewRotation = GetActorQuat() * ModelRotation.GetNormalized();

	SetActorRotation(NewRotation, ETeleportType::TeleportPhysics);
}


void ACS_NatureCubeProjectile::GetEnemyDetectSpheres(TArray<FDetectSphere>& OutSpheres) const
{
	// 左右两面的世界方向 = 方块自身模型坐标系的右向量。
	// 这样方块朝任何方向飞，两个球都严格贴在它自己的左右两个面上。
	const FVector SideDir = GetActorRightVector();

	// 球心落在【面外侧】，让判定区域从方块表面往外延伸，而不是从中心算起。
	// 方块半边长以方块实际包围盒为准（蓝图里改缩放了也能正确跟随）。
	const FVector Center = GetActorLocation();
	const float HalfSize = GetCubeHalfExtent();
	const float CenterOffset = HalfSize + SideSphereRadius;

	OutSpheres.Add(FDetectSphere(Center + SideDir * CenterOffset, SideSphereRadius));
	OutSpheres.Add(FDetectSphere(Center - SideDir * CenterOffset, SideSphereRadius));
}


float ACS_NatureCubeProjectile::GetCubeHalfExtent() const
{
	// 优先用方块网格的真实包围盒，蓝图里改了缩放也能正确跟随；
	// 拿不到网格时退回 HalfSizeFallback（引擎默认 Cube 是 100cm，半边长 50）。
	float HalfSize = HalfSizeFallback;

	if (MeshComponent && MeshComponent->GetStaticMesh())
	{
		const FBoxSphereBounds Bounds = MeshComponent->Bounds;
		// 取水平面两轴较大者：非等比缩放时保证球不会陷进方块里
		HalfSize = FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y);
	}

	return FMath::Max(HalfSize, 1.f) + SideSphereSurfaceGap;
}


void ACS_NatureCubeProjectile::SpawnSideSpray()
{
	if (!bEnableSideSpray)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UNiagaraSystem* FX = SideSprayFX;
	if (!FX)
	{
		FX = LoadObject<UNiagaraSystem>(nullptr, CSANatureCubeLocals::DefaultSideSprayFXPath);
	}
	if (!FX)
	{
		UE_LOG(LogTemp, Warning, TEXT("[自然方块] 两侧喷毒特效加载失败"));
		return;
	}

	// 挂在方块根组件上：跟随方块移动与旋转，无需每帧手动同步位置。
	// 用 KeepRelativeOffset + 相对旋转，左右两面各一个。
	USceneComponent* Root = GetRootComponent();
	if (!Root)
	{
		return;
	}

	// 右面：+Y 方向朝外喷（FRotator(0, 0, 0) 表示朝本地 +X，这里转 90° 朝 +Y）
	SideSprayRightComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		FX, Root, NAME_None,
		FVector::ZeroVector,
		FRotator(0.f, 90.f, 0.f),
		EAttachLocation::KeepRelativeOffset,
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	// 左面：-Y 方向
	SideSprayLeftComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		FX, Root, NAME_None,
		FVector::ZeroVector,
		FRotator(0.f, -90.f, 0.f),
		EAttachLocation::KeepRelativeOffset,
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	for (UNiagaraComponent* Comp : { SideSprayRightComp.Get(), SideSprayLeftComp.Get() })
	{
		if (!Comp)
		{
			continue;
		}

		// 喷射距离：该特效用 User.Distance 控制火柱/毒柱长度
		Comp->SetNiagaraVariableFloat(TEXT("User.Distance"), SideSprayDistance);

		// 扩散角：越大喷得越散
		Comp->SetNiagaraVariableFloat(TEXT("User._SpreadAngleScale"), SideSpraySpread);

		// 碰撞检测：喷到墙就截断，避免穿墙
		Comp->SetNiagaraVariableFloat(TEXT("User.BlockDistance"), SideSprayDistance);
		Comp->SetNiagaraVariableBool(TEXT("User.isBlock"), false);

		// 关闭自带音效：这个资源包的特效默认带喷射音，
		// 方块飞行时同时响两个会很吵，也容易与别的音效打架。
		Comp->SetNiagaraVariableBool(TEXT("User.AudioON"), bSideSprayAudioEnabled);

		Comp->SetWorldScale3D(FVector(SideSprayScale));

		Comp->ReinitializeSystem();
		Comp->Activate(true);
	}

	// 立刻摆到两个面上
	UpdateSideSprayTransforms();

	UE_LOG(LogTemp, Warning, TEXT("[自然方块] 两侧喷毒已生成: 距离=%.0f 扩散=%.2f"), SideSprayDistance, SideSpraySpread);
}


void ACS_NatureCubeProjectile::UpdateSideSprayTransforms()
{
	if (!SideSprayRightComp && !SideSprayLeftComp)
	{
		return;
	}

	// 两侧喷毒的位置 = 左右两个面中心，与侧向攻击判定球的位置一致，
	// 保证"看到的毒"和"生效的判定"严格重合。
	const FVector SideDir = GetActorRightVector();
	const FVector Center = GetActorLocation();
	const float HalfSize = GetCubeHalfExtent();

	// 沿方块右向量偏移半边长，落在左右表面上
	const FVector RightFace = Center + SideDir * HalfSize;
	const FVector LeftFace = Center - SideDir * HalfSize;

	// 朝向 = 方块的【完整旋转】× 面法线（本地 ±Y）。
	// 必须用 Quat 相乘：之前是拿 Yaw ± 90 重新组一个 Rotator，
	// Pitch / Roll 全被丢掉，于是方块翻滚后"喷口跟着面转到了新位置，
	// 毒柱却还是水平朝外喷"——位置对、朝向不对。
	const FQuat BaseQuat = GetActorQuat();
	const FQuat RightQuat = BaseQuat * FRotator(0.f, 90.f, 0.f).Quaternion();
	const FQuat LeftQuat = BaseQuat * FRotator(0.f, -90.f, 0.f).Quaternion();

	if (SideSprayRightComp)
	{
		SideSprayRightComp->SetWorldLocationAndRotation(RightFace, RightQuat);
	}
	if (SideSprayLeftComp)
	{
		SideSprayLeftComp->SetWorldLocationAndRotation(LeftFace, LeftQuat);
	}
}


void ACS_NatureCubeProjectile::SpawnTrailMark()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 记录路径点，供样条方案使用
	const FVector MarkLocation = GetActorLocation();
	TrailSplinePoints.Add(MarkLocation);

	UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 生成路径点 #%d 位置=(%.0f,%.0f,%.0f)"),
		TrailSplinePoints.Num(), MarkLocation.X, MarkLocation.Y, MarkLocation.Z);

	// 两条视觉路线二选一：
	//   bUseSplineTrail=true  → 整条路径一个样条特效（瘴气等 Spline VFX 包特效）
	//   bUseSplineTrail=false → 每个路径点一个普通 Niagara（绿色雾、吸收特效等）
	// 之前改样条方案时把普通特效整段删掉了，导致 blueprint 里换什么特效都看不到，
	// 所以这里恢复成两条并存、由开关决定。
	if (bUseSplineTrail)
	{
		UpdateTrailSpline();
	}
	else
	{
		SpawnPointFX(MarkLocation + TrailFXOffset);
	}

	// 在这个位置生成一个路径点 Actor（碰撞 + 接口），
	// 负责被雷电激活与减速判定，与视觉特效是两套独立的东西。
	SpawnTrailMarkActor(MarkLocation, nullptr);
}


void ACS_NatureCubeProjectile::SpawnPointFX(const FVector& Location)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 蓝图未配置时从默认路径兜底加载
	UNiagaraSystem* FX = TrailFX;
	if (!FX)
	{
		FX = LoadObject<UNiagaraSystem>(nullptr, CSANatureCubeLocals::DefaultTrailFXPath);
	}
	if (!FX)
	{
		return;
	}

	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World,
		FX,
		Location,
		FRotator::ZeroRotator,
		FVector(TrailFXScale),
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	if (!Comp)
	{
		UE_LOG(LogTemp, Error, TEXT("[自然轨迹] 点特效生成失败: %s"), *FX->GetName());
		return;
	}

	// 轨迹存活 TrailLifetime 秒后自动清理
	CSANatureCubeLocals::ScheduleDestroyNiagara(World, Comp, TrailLifetime);
}


AActor* ACS_NatureCubeProjectile::EnsureTrailSplineActor()
{
	if (TrailSplineActor.IsValid())
	{
		return TrailSplineActor.Get();
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	UClass* SplineClass = TrailSplineVFXClass;
	if (!SplineClass)
	{
		SplineClass = LoadClass<AActor>(nullptr, CSANatureCubeLocals::DefaultTrailSplineClassPath);
	}

	UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 加载瘴气蓝图: %s"),
		SplineClass ? *SplineClass->GetName() : TEXT("失败"));

	if (!SplineClass)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 与雷电一致：用 位置 + 旋转 生成，不用 Identity 变换
	// 同样带上视觉偏移，让 Actor 的包围盒/枢轴落在雾实际出现的位置
	const FVector SpawnLocation = (TrailSplinePoints.Num() > 0
		? TrailSplinePoints[0]
		: GetActorLocation()) + TrailFXOffset;

	AActor* SplineActor = World->SpawnActor<AActor>(
		SplineClass, SpawnLocation, GetActorRotation(), Params);

	if (SplineActor)
	{
		TrailSplineActor = SplineActor;

		// 新 Actor 是全新的 Niagara 组件，样条还没绑定，
		// 必须让 UpdateTrailSpline 重新走一次初始化（否则粒子会堆在世界原点）。
		bTrailSplineInitialized = false;

		// 让轨迹组知道"整条视觉由这个 Actor 承载"，
		// 触发换特效时就换它身上的系统。
		if (ACS_TrailGroup* Group = ActiveTrailGroup.Get())
		{
			Group->SetTrailSplineVFXActor(SplineActor);
		}

		UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 生成瘴气 Actor: %s"),
			*SplineActor->GetName());
	}

	return SplineActor;
}


void ACS_NatureCubeProjectile::UpdateTrailSpline()
{
	// 至少要有两个点才能构成一条线
	if (TrailSplinePoints.Num() < 2)
	{
		return;
	}

	AActor* SplineActor = EnsureTrailSplineActor();
	if (!SplineActor)
	{
		return;
	}

	USplineComponent* SplineComp = SplineActor->FindComponentByClass<USplineComponent>();
	if (!SplineComp)
	{
		UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 瘴气 Actor 里没有 SplineComponent"));
		return;
	}

	// 用飞行经过的所有点重建样条，瘴气带会随飞行逐渐延长
	// 每个点加上视觉偏移：这类特效原点在雾的底边，直接用路径当曲线会整体偏低
	SplineComp->ClearSplinePoints(/*bUpdateSpline=*/false);
	for (const FVector& Point : TrailSplinePoints)
	{
		SplineComp->AddSplinePoint(Point + TrailFXOffset, ESplineCoordinateSpace::World, /*bUpdateSpline=*/false);
	}
	SplineComp->UpdateSpline();

	// 第一次建好样条后配置外观并启动模拟
	UNiagaraComponent* NiagaraComp = SplineActor->FindComponentByClass<UNiagaraComponent>();

	UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 样条=%d个点 长度=%.1f Niagara=%s"),
		SplineComp->GetNumberOfSplinePoints(),
		SplineComp->GetSplineLength(),
		NiagaraComp ? TEXT("有") : TEXT("无"));

	if (NiagaraComp && !bTrailSplineInitialized)
	{
		// 只有第一次需要处理。
		// 之后每次新增路径点只更新样条（UpdateSpline），绝不能再调 ReinitializeSystem ——
		// 那个会清空所有已生成的粒子，而飞行中每秒会调用几十次，
		// 结果就是粒子永远来不及积累，什么都看不到。

		// 样条绑定不在这里做：这些系统的 MySpline 是【发射器内部】的数据接口，
		// 不是 User 参数，SetNiagaraVariableObject 拿不到它（是空操作）。
		// 引擎会按"所属 Actor 的第一个 USplineComponent"自动取作用样条
		// （NiagaraDataInterfaceSpline.cpp: PerInstanceTick 的兜底分支），
		// 所以只要 Actor 上有 SplineComponent，粒子就会沿曲线生成。

		// 外观参数默认【不覆盖】。
		// 这个系统的默认值是 Extent=0.05、_Size=100 这种归一化量纲，
		// 之前按 cm 写法硬塞（Extent=250、_Size=1）会把粒子放大范围打散、
		// 又缩到 1% 尺寸，画面上就是"什么都没出现"。
		if (bOverrideSplineFXParams)
		{
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Brightness"), TrailFXBrightness);
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User.Extent"), TrailFXExtent);
			// _Size 是百分比量纲：100 = 原始大小
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Size"), 100.f * TrailFXScale);

			// 轨迹雾在空气中，关掉地面贴花避免大片黑斑
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User.DecalON"), 0.f);

			NiagaraComp->ReinitializeSystem();
		}

		// 蓝图自己会在 BeginPlay 激活组件；这里只做"已激活就不要再重置"的处理，
		// bReset=false 不会打断它正在播的生长动画。
		NiagaraComp->Activate(/*bReset=*/false);

		bTrailSplineInitialized = true;
	}

	// 每加一个点就把雾迹的销毁时间往后推，
	// 否则整条样条特效会永久留在场上（它不像逐点特效那样有各自寿命）。
	RefreshTrailSplineLifetime();
}


void ACS_NatureCubeProjectile::RefreshTrailSplineLifetime()
{
	AActor* SplineActor = TrailSplineActor.Get();
	UWorld* World = GetWorld();
	if (!World || !SplineActor)
	{
		return;
	}

	World->GetTimerManager().ClearTimer(TrailSplineLifetimeHandle);

	// 同 ScheduleDestroyNiagara：用【世界】定时器，方块回收销毁后仍然生效
	TWeakObjectPtr<AActor> WeakSplineActor(SplineActor);
	World->GetTimerManager().SetTimer(
		TrailSplineLifetimeHandle,
		FTimerDelegate::CreateWeakLambda(World, [WeakSplineActor]()
		{
			if (AActor* Actor = WeakSplineActor.Get())
			{
				Actor->Destroy();
			}
		}),
		FMath::Max(TrailLifetime, 0.1f),
		/*bLoop=*/false);
}


ACS_TrailGroup* ACS_NatureCubeProjectile::EnsureTrailGroup()
{
	if (ActiveTrailGroup.IsValid())
	{
		return ActiveTrailGroup.Get();
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_TrailGroup* Group = World->SpawnActor<ACS_TrailGroup>(
		ACS_TrailGroup::StaticClass(), FTransform::Identity, Params);

	if (Group)
	{
		Group->SetIgnoredActor(GetOwner());
		Group->SetLifetime(TrailLifetime);

		// 沿用方块自身的调试开关：在 BP_NatureCube 勾 bShowDebugDraw，
		// 轨迹的判定范围也会一起画出来，不用再去单独找轨迹组。
		Group->SetShowDebugDraw(bShowDebugDraw);

		// 轨迹的减速现在由轨迹组统一施加（旧的 ACS_TrailSlowField 已移除），
		// 所以减速参数也要传过去。
		Group->SetTrailSlowParams(SlowRatio, SlowDuration, TrailSlowRadius);

		ActiveTrailGroup = Group;
	}

	return Group;
}


void ACS_NatureCubeProjectile::SpawnTrailMarkActor(const FVector& Location, UNiagaraSystem* FX)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 没有轨迹组就创建一条：同一次飞行生成的所有点归同一组，
	// 这样"电一个点"才能导向整条路径。
	ACS_TrailGroup* Group = EnsureTrailGroup();
	if (!Group)
	{
		UE_LOG(LogTemp, Error, TEXT("[自然轨迹] EnsureTrailGroup 返回空，轨迹点无法生成"));
		return;
	}

	// 把"整条视觉的样条 Actor"和"触发后的表现"交给轨迹组。
	// 触发时由组去处理：优先只改颜色（粒子不中断），
	// 需要换系统时才走交叉淡化；直接 SetAsset 会清空粒子造成空缺。
	Group->SetTrailSplineVFXActor(TrailSplineActor.Get());
	Group->SetPathTriggeredVisual(
		PathTriggeredFX, PathTriggeredFXScale,
		bOverridePathTint, PathTriggeredTint,
		PathTransitionDuration);

	// 被雷电触发后【叠加】的那一层：与上面的改色 / 换系统并存，
	// 原来的自然路径不动，只在被雷碰过的轨迹上多生成一套（左右两侧各一份）。
	Group->SetPathExtraVisual(
		PathExtraFX, PathExtraFXScale, PathExtraFXSideOffset,
		bOverridePathExtraTint, PathExtraTint);

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_TrailMark* Mark = World->SpawnActor<ACS_TrailMark>(
		ACS_TrailMark::StaticClass(), Location, FRotator::ZeroRotator, Params);

	if (!Mark)
	{
		UE_LOG(LogTemp, Error, TEXT("[自然轨迹] ACS_TrailMark 生成失败"));
		return;
	}

	Mark->SetMarkLifetime(TrailLifetime);
	Mark->SetTrailFX(FX, TrailFXScale);

	// 整条路径被触发时要换用的特效。
	// 样条模式下 FX 是空（视觉由样条 Actor 负责），
	// 所以这里必须单独传，不能指望 SetTrailFX 带过来。
	//
	// 勾了"只改颜色"就不要再往下传：否则非样条特效会被每个点各生成一份，
	// 变成"改了色又额外冒一层"，与"只换颜色"的意图冲突。
	if (!bOverridePathTint)
	{
		Mark->SetTriggeredFX(PathTriggeredFX, PathTriggeredFXScale);
	}

	// 登记到组里，建立"我属于这条轨迹"的关系
	Group->RegisterMark(Mark);

	UE_LOG(LogTemp, Warning, TEXT("[自然轨迹] 轨迹点 Actor 已生成: %s（组内共 %d 个点）"),
		*Mark->GetName(), Group->GetMarkCount());
}



void ACS_NatureCubeProjectile::OnEnemyHitEffect(ACS_EnemyCharacter* Enemy)
{
	if (!Enemy)
	{
		return;
	}

	// 自然方块碰到东西就结束飞行音（需求：飞到尽头或碰到物体就停）。
	// 火焰不同——它的喷火声要一直响到回收到手，所以停的位置不一样。
	StopLoopSound();

	// 自然命中不直接掉血（伤害来自毒的周期伤害），
	// 这里只负责挂上自然属性；毒 / 减速是它的载荷。
	ApplyElementalDamage(MakeElementHit(Enemy, 0.f, CSElementTags::Nature()));
}

void ACS_NatureCubeProjectile::HandleStateChanged()
{
	// 自然方块的飞行音效只覆盖"正在飞"这段：
	// 一旦进入回收或撞停，就收掉，不要拖着尾巴。
	if (State == ECSProjectileState::Recalled || State == ECSProjectileState::Blocked)
	{
		StopLoopSound();
	}
}