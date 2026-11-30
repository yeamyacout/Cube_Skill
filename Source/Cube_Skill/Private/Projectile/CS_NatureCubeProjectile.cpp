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
#include "Projectile/CS_TrailSlowField.h"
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

	// 轨迹标记老化：每帧推进寿命，到期的雾从减速源里摘掉。
	// 粒子特效的销毁由各自的定时器负责，这里只管减速判定用的数据。
	for (FTrailSlowPoint& Point : TrailSlowPoints)
	{
		Point.RemainingLife -= DeltaSeconds;
	}

	// 周期检测：即使方块已经回收（bTrailActive=false），
	// 地面上还活着的雾仍要继续减速，所以这里不判断 bTrailActive。
	TrailSlowElapsed += DeltaSeconds;
	if (TrailSlowElapsed >= TrailSlowCheckInterval)
	{
		TrailSlowElapsed = 0.f;
		RemoveExpiredTrailMarks();
		ApplyTrailSlow();
	}
}


void ACS_NatureCubeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bTrailActive = false;

	// 方块即将销毁，但地面上的绿雾还要继续减速 ——
	// 交给独立的减速场接管剩余未到期的雾点，否则雾会"看得见但不生效"。
	HandOffTrailToSlowField();

	Super::EndPlay(EndPlayReason);
}


void ACS_NatureCubeProjectile::HandOffTrailToSlowField()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 只交接还没到期的点
	TArray<FVector> RemainingPoints;
	float LongestLife = 0.f;
	for (const FTrailSlowPoint& Point : TrailSlowPoints)
	{
		if (Point.RemainingLife > 0.f)
		{
			RemainingPoints.Add(Point.Location);
			LongestLife = FMath::Max(LongestLife, Point.RemainingLife);
		}
	}

	// 交接后由减速场全权负责，本地列表清空避免重复生效
	TrailSlowPoints.Reset();

	if (RemainingPoints.Num() == 0)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();          // 归属玩家，便于后续判定伤害来源
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_TrailSlowField* Field = World->SpawnActor<ACS_TrailSlowField>(
		ACS_TrailSlowField::StaticClass(), FTransform::Identity, Params);

	if (!Field)
	{
		return;
	}

	// 寿命取最长剩余值：减速场活到最后一点雾也消失为止
	Field->InitField(RemainingPoints, TrailSlowRadius, SlowRatio, SlowDuration,
		TrailSlowCheckInterval, LongestLife, GetOwner());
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

	// 关键：把这一团绿雾登记为减速源。
	// 记录的是【生成时的世界坐标】，方块之后飞走也不影响它继续生效，
	// 这样才符合"路径留雾、雾会减速"的设计。
	FTrailSlowPoint& NewPoint = TrailSlowPoints.AddDefaulted_GetRef();
	NewPoint.Location = MarkLocation;
	NewPoint.RemainingLife = TrailLifetime;

	// 同时在这个位置生成一个真正的路径点 Actor。
	// 它带碰撞体与 ICS_TrailReactive 接口，雷电方块飞过时能检测到并触发整条轨迹。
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


void ACS_NatureCubeProjectile::RemoveExpiredTrailMarks()
{
	// 倒序遍历删除：删除元素不会影响尚未处理的下标。
	// 标记按生成顺序追加，越靠前越老，但这里不依赖该假设，
	// 完整扫一遍更稳妥。
	for (int32 Index = TrailSlowPoints.Num() - 1; Index >= 0; --Index)
	{
		if (TrailSlowPoints[Index].RemainingLife <= 0.f)
		{
			// UE5.8 的 RemoveAt 第三参是 EAllowShrinking 枚举，不能直接传 bool，
			// 这里只传下标与数量，用默认值。
			TrailSlowPoints.RemoveAt(Index, /*Count=*/1);
		}
	}
}


void ACS_NatureCubeProjectile::ApplyTrailSlow()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 传感器：所有存活绿雾共同决定"这一帧谁在雾里"
	TSet<ACS_EnemyCharacter*> UniqueEnemies;
	TArray<FOverlapResult> Overlaps;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_NatureTrail), false, this);
	if (GetOwner())
	{
		QueryParams.AddIgnoredActor(GetOwner());
	}

	const FCollisionShape TrailShape = FCollisionShape::MakeSphere(TrailSlowRadius);

	// 逐个绿雾做球形检测。
	// 关键：判定球心是【每个绿雾自己的坐标】，不是方块位置 ——
	// 方块飞走后，留在原地的雾依然能减速走进来的敌人。
	for (const FTrailSlowPoint& Point : TrailSlowPoints)
	{
		Overlaps.Reset();

		const bool bFound = World->OverlapMultiByObjectType(
			Overlaps,
			Point.Location,
			FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn),
			TrailShape,
			QueryParams);

		if (!bFound)
		{
			continue;
		}

		// 同一敌人可能同时落在多团雾的重叠区，用 TSet 收敛；
		// 否则会对同一敌人重复调用 ApplySlow，减速被反复乘算成近乎静止。
		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
			{
				UniqueEnemies.Add(Found);
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	// 为每团绿雾都画一个减速球（绿=这团雾里有敌人，暗绿=空雾），
	// 这样能直观看出"路径上到底哪一段在生效"。
	if (bShowDebugDraw)
	{
		TArray<FOverlapResult> DebugOverlaps;
		TArray<TWeakObjectPtr<ACS_EnemyCharacter>> DebugHits;

		for (const FTrailSlowPoint& Point : TrailSlowPoints)
		{
			// 单独再查一次，仅用于判断"这团雾自己有没有敌人"，
			// 好让每团雾独立变色；上面那次查询结果已合并进 UniqueEnemies，无法区分归属。
			DebugOverlaps.Reset();
			DebugHits.Reset();

			if (World->OverlapMultiByObjectType(
				DebugOverlaps, Point.Location, FQuat::Identity,
				FCollisionObjectQueryParams(ECC_Pawn), TrailShape, QueryParams))
			{
				for (const FOverlapResult& Overlap : DebugOverlaps)
				{
					if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						DebugHits.AddUnique(Found);
					}
				}
			}

			const FColor TrailColor = DebugHits.Num() > 0 ? FColor::Green : FColor(0, 90, 0);
			DrawDetectDebugSphere(Point.Location, TrailSlowRadius, TrailColor,
				TrailDebugDrawDuration, DebugHits);
		}
	}
#endif

	// 一次检测内每个敌人只施加一次减速（已在上面去重）
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (Enemy)
		{
			ApplySlow(Enemy, SlowDuration);
		}
	}
}


void ACS_NatureCubeProjectile::OnEnemyHitEffect(ACS_EnemyCharacter* Enemy)
{
	if (!Enemy)
	{
		return;
	}

	// 命中敌人：中毒 + 减速 + 留下自然标记
	ApplyPoison(Enemy);
	ApplySlow(Enemy, SlowDuration);
	AttachMarkEffect(Enemy, NatureMarkFX, NatureMarkDuration);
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
	UWorld* World = GetWorld();
	if (!Enemy || !World || Duration <= 0.f)
	{
		return;
	}

	UCharacterMovementComponent* MoveComp = Enemy->GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	// 记录减速前的原始速度，到期后恢复
	const float OriginalSpeed = MoveComp->MaxWalkSpeed;
	const float SlowedSpeed = OriginalSpeed * (1.f - SlowRatio);
	MoveComp->MaxWalkSpeed = SlowedSpeed;

	AttachMarkEffect(Enemy, SlowMarkFX, Duration);

	TWeakObjectPtr<ACS_EnemyCharacter> WeakEnemy(Enemy);
	TWeakObjectPtr<UCharacterMovementComponent> WeakMove(MoveComp);

	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(
		Handle,
		FTimerDelegate::CreateWeakLambda(World, [WeakMove, OriginalSpeed, SlowedSpeed]()
		{
			UCharacterMovementComponent* MC = WeakMove.Get();
			if (!MC)
			{
				return;
			}

			// 只有当前值仍是本次设置的减速值时才恢复，
			// 避免覆盖掉后来施加的其他减速/加速效果
			if (FMath::IsNearlyEqual(MC->MaxWalkSpeed, SlowedSpeed, 1.f))
			{
				MC->MaxWalkSpeed = OriginalSpeed;
			}
		}),
		Duration,
		false);
}


void ACS_NatureCubeProjectile::AttachMarkEffect(ACS_EnemyCharacter* Enemy, UNiagaraSystem* Effect, float Duration)
{
	UWorld* World = GetWorld();
	if (!Enemy || !World || !Effect || Duration <= 0.f)
	{
		return;
	}

	// 优先挂骨骼网格，敌人移动时标记跟着走
	ACharacter* EnemyChar = Cast<ACharacter>(Enemy);
	USceneComponent* AttachTarget = EnemyChar && EnemyChar->GetMesh()
		? EnemyChar->GetMesh()
		: Enemy->GetRootComponent();

	if (!AttachTarget)
	{
		return;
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
}
