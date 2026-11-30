// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_NatureCubeProjectile.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/SkeletalMeshComponent.h"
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
	/** 轨迹标记特效（发射神秘气液体），绿色 */
	const TCHAR* const DefaultTrailFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Green.NS_Absorption_Green");

	/** 中毒标记特效，紫绿色系 */
	const TCHAR* const DefaultPoisonMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Teal.NS_Absorption_Teal");

	/** 减速标记特效 */
	const TCHAR* const DefaultSlowMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Blue.NS_Absorption_Blue");

	/** 自然属性标记特效 */
	const TCHAR* const DefaultNatureMarkFXPath = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Orange.NS_Absorption_Orange");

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
}


void ACS_NatureCubeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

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


void ACS_NatureCubeProjectile::SpawnTrailMark()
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

	// 特效与减速点共用同一个坐标，保证"看到的雾"和"生效的减速区"严格重合
	const FVector MarkLocation = GetActorLocation();

	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World,
		FX,
		MarkLocation,
		FRotator::ZeroRotator,
		FVector(TrailFXScale),
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	// 轨迹存活 TrailLifetime 秒后自动清理
	CSANatureCubeLocals::ScheduleDestroyNiagara(World, Comp, TrailLifetime);

	// 在这个位置生成一个真正的路径点 Actor。
	// 它带碰撞体与 ICS_TrailReactive 接口，并归属于 ACS_TrailGroup，
	// 由轨迹组统一负责减速、被雷电激活、以及激活后的僵直。
	SpawnTrailMarkActor(MarkLocation, FX);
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
		return;
	}

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_TrailMark* Mark = World->SpawnActor<ACS_TrailMark>(
		ACS_TrailMark::StaticClass(), Location, FRotator::ZeroRotator, Params);

	if (!Mark)
	{
		return;
	}

	Mark->SetMarkLifetime(TrailLifetime);
	Mark->SetTrailFX(FX, TrailFXScale);

	// 登记到组里，建立"我属于这条轨迹"的关系
	Group->RegisterMark(Mark);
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
