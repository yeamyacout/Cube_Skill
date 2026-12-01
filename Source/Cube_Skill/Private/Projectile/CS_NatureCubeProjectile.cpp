// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_NatureCubeProjectile.h"

#include "Characters/CS_EnemyCharacter.h"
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
#include "Projectile/CS_TrailGroup.h"
#include "Projectile/CS_TrailMark.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace CSANatureCubeLocals
{
	/** 轨迹标记特效（发射神秘气液体），使用瘴气特效更贴合"毒雾"观感 */
	const TCHAR* const DefaultTrailFXPath = TEXT("/Game/_SplineVFX/NS/NS_Spline_MiasmaBoil.NS_Spline_MiasmaBoil");

	/** 轨迹样条特效蓝图（瘴气），整条路径共用一个 */
	const TCHAR* const DefaultTrailSplineClassPath =
		TEXT("/Game/_SplineVFX/_GenericSource/BP/BP_SplineVFX_MiasmaBoil.BP_SplineVFX_MiasmaBoil_C");

	/** 中毒标记特效，紫绿色系 */
	const TCHAR* const DefaultPoisonMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Teal.NS_Absorption_Teal");

	/** 减速标记特效 */
	const TCHAR* const DefaultSlowMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Blue.NS_Absorption_Blue");

	/** 自然属性标记特效 */
	const TCHAR* const DefaultNatureMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Orange.NS_Absorption_Orange");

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

	// 需要 Tick 来逐帧留下飞行轨迹
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> TrailFinder(CSANatureCubeLocals::DefaultTrailFXPath);
	if (TrailFinder.Succeeded())
	{
		TrailFX = TrailFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> PoisonFinder(CSANatureCubeLocals::DefaultPoisonMarkFXPath);
	if (PoisonFinder.Succeeded())
	{
		PoisonMarkFX = PoisonFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SlowFinder(CSANatureCubeLocals::DefaultSlowMarkFXPath);
	if (SlowFinder.Succeeded())
	{
		SlowMarkFX = SlowFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> NatureFinder(CSANatureCubeLocals::DefaultNatureMarkFXPath);
	if (NatureFinder.Succeeded())
	{
		NatureMarkFX = NatureFinder.Object;
	}
}


void ACS_NatureCubeProjectile::BeginPlay()
{
	Super::BeginPlay();

	LastTrailLocation = GetActorLocation();
	bTrailStarted = false;
	bTrailActive = true;

	// 生成左右两侧的喷毒特效
	SpawnSideSpray();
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

	const FRotator BaseRot = GetActorRotation();
	const FRotator RightRot(0.f, BaseRot.Yaw + 90.f, 0.f);
	const FRotator LeftRot(0.f, BaseRot.Yaw - 90.f, 0.f);

	if (SideSprayRightComp)
	{
		SideSprayRightComp->SetWorldLocationAndRotation(RightFace, RightRot);
	}
	if (SideSprayLeftComp)
	{
		SideSprayLeftComp->SetWorldLocationAndRotation(LeftFace, LeftRot);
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
		SpawnPointFX(MarkLocation);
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
	const FVector SpawnLocation = TrailSplinePoints.Num() > 0
		? TrailSplinePoints[0]
		: GetActorLocation();

	AActor* SplineActor = World->SpawnActor<AActor>(
		SplineClass, SpawnLocation, GetActorRotation(), Params);

	if (SplineActor)
	{
		TrailSplineActor = SplineActor;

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
	SplineComp->ClearSplinePoints(/*bUpdateSpline=*/false);
	for (const FVector& Point : TrailSplinePoints)
	{
		SplineComp->AddSplinePoint(Point, ESplineCoordinateSpace::World, /*bUpdateSpline=*/false);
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
		// 只有第一次需要初始化。
		// 之后每次新增路径点只更新样条（UpdateSpline），绝不能再调 ReinitializeSystem ——
		// 那个会清空所有已生成的粒子，而飞行中每秒会调用几十次，
		// 结果就是粒子永远来不及积累，什么都看不到。
		NiagaraComp->SetNiagaraVariableObject(TEXT("User.MySpline"), SplineComp);
		NiagaraComp->SetNiagaraVariableObject(TEXT("MySpline"), SplineComp);

		NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Brightness"), TrailFXBrightness);
		NiagaraComp->SetNiagaraVariableFloat(TEXT("User.Extent"), TrailFXExtent);
		NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Size"), TrailFXScale);

		// 轨迹雾在空气中，关掉地面贴花避免大片黑斑
		NiagaraComp->SetNiagaraVariableFloat(TEXT("User.DecalON"), 0.f);

		NiagaraComp->ReinitializeSystem();
		NiagaraComp->Activate(true);

		bTrailSplineInitialized = true;
	}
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

	// 命中敌人：中毒 + 减速 + 留下自然标记 + 状态记录
	ApplyPoison(Enemy);
	ApplySlow(Enemy, SlowDuration);

	// 先建立状态，再生成特效并把它绑定到敌人身上。
	// 顺序很重要：若敌人已被雷电清过标记，这里能正确覆盖；
	// 绑定之后，敌人清除标记时会同步销毁这个特效，不会残留。
	UNiagaraComponent* MarkComp = AttachMarkEffect(Enemy, NatureMarkFX, NatureMarkDuration);
	Enemy->ApplyNatureMark(NatureMarkDuration);
	Enemy->BindNatureMarkFX(MarkComp);
}


void ACS_NatureCubeProjectile::ApplyPoison(ACS_EnemyCharacter* Enemy)
{
	UWorld* World = GetWorld();
	if (!Enemy || !World)
	{
		return;
	}

	// 中毒在敌人身上挂一个持续 PoisonDuration 的标记特效
	AttachMarkEffect(Enemy, PoisonMarkFX, PoisonDuration);

	// 拆成多段跳伤，总伤害均分
	const int32 TickCount = FMath::Max(1, FMath::RoundToInt(PoisonDuration / PoisonTickInterval));
	const float DamagePerTick = PoisonTotalDamage / TickCount;

	TWeakObjectPtr<ACS_EnemyCharacter> WeakEnemy(Enemy);
	TWeakObjectPtr<ACS_NatureCubeProjectile> WeakSelf(this);

	for (int32 i = 1; i <= TickCount; ++i)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(
			Handle,
			FTimerDelegate::CreateWeakLambda(World, [WeakEnemy, WeakSelf, DamagePerTick]()
			{
				ACS_EnemyCharacter* Target = WeakEnemy.Get();
				if (!Target)
				{
					return;
				}

				// 方块可能已销毁，此时把敌人自己当作伤害来源
				AActor* Causer = WeakSelf.IsValid() ? static_cast<AActor*>(WeakSelf.Get()) : static_cast<AActor*>(Target);
				Target->TakeDamage(DamagePerTick, FDamageEvent(), nullptr, Causer);
			}),
			PoisonTickInterval * i,
			false);
	}
}


void ACS_NatureCubeProjectile::ApplySlow(ACS_EnemyCharacter* Enemy, float Duration)
{
	if (!Enemy || Duration <= 0.f)
	{
		return;
	}

	// 减速状态由敌人统一管理：重复施加只会刷新计时，不会重复乘算。
	// 这里只负责"告诉敌人要减速多久"，以及挂一个视觉标记。
	Enemy->ApplySlowEffect(SlowRatio, Duration);

	AttachMarkEffect(Enemy, SlowMarkFX, Duration);
}


UNiagaraComponent* ACS_NatureCubeProjectile::AttachMarkEffect(ACS_EnemyCharacter* Enemy, UNiagaraSystem* Effect, float Duration)
{
	UWorld* World = GetWorld();
	if (!Enemy || !World || !Effect || Duration <= 0.f)
	{
		return nullptr;
	}

	// 优先挂骨骼网格，敌人移动时标记跟着走
	ACharacter* EnemyChar = Cast<ACharacter>(Enemy);
	USceneComponent* AttachTarget = EnemyChar && EnemyChar->GetMesh()
		? EnemyChar->GetMesh()
		: Enemy->GetRootComponent();

	if (!AttachTarget)
	{
		return nullptr;
	}

	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		Effect,
		AttachTarget,
		NAME_None,
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset,
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	// 应用统一缩放（蓝图可调）
	if (Comp)
	{
		Comp->SetWorldScale3D(FVector(MarkFXScale));
	}

	CSANatureCubeLocals::ScheduleDestroyNiagara(World, Comp, Duration);

	// 返回组件，调用方可以把它绑定到敌人身上，
	// 这样敌人清除标记时能同步销毁这个特效。
	return Comp;
}
