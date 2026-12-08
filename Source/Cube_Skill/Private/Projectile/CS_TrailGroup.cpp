// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailGroup.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CS_ElementComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraTypes.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_CubeProjectile.h"
#include "Projectile/CS_TrailFXUtility.h"
#include "Projectile/CS_TrailMark.h"
#include "Status/CS_StatusTypes.h"
#include "TimerManager.h"

ACS_TrailGroup::ACS_TrailGroup()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 纯逻辑管理器，不参与碰撞与渲染
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
}


void ACS_TrailGroup::BeginPlay()
{
	Super::BeginPlay();

	RemainingLifetime = GroupLifetime;
}


void ACS_TrailGroup::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 附加特效组件挂在样条 Actor 上，如果 Actor 还活着就顺手收掉，
	// 避免"路径没了、附加电弧还挂在天上"。
	for (const TWeakObjectPtr<UNiagaraComponent>& WeakComp : PathExtraFXComps)
	{
		if (UNiagaraComponent* Comp = WeakComp.Get())
		{
			Comp->DestroyComponent();
		}
	}
	PathExtraFXComps.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_TrailGroup::SetLifetime(float InLifetime)
{
	GroupLifetime = FMath::Max(InLifetime, 0.1f);
	RemainingLifetime = GroupLifetime;
}


void ACS_TrailGroup::RegisterMark(ACS_TrailMark* Mark)
{
	if (!Mark)
	{
		return;
	}

	Marks.AddUnique(Mark);
	Mark->SetOwningGroup(this);

	// 组必须比最后一个点活得久：每登记一个新点就把组寿命刷回 GroupLifetime。
	// 否则先创建的组会先到期，把飞行后段生成的点一起销毁，
	// 与“点按各自出生时间到期”冲突。
	RemainingLifetime = FMath::Max(RemainingLifetime, GroupLifetime);
}


void ACS_TrailGroup::UnregisterMark(ACS_TrailMark* Mark)
{
	Marks.RemoveAll([Mark](const TWeakObjectPtr<ACS_TrailMark>& Weak)
	{
		// 同时清掉已失效的弱引用，避免数组无限增长
		ACS_TrailMark* Existing = Weak.Get();
		return Existing == nullptr || Existing == Mark;
	});
}


void ACS_TrailGroup::SetTrailSplineVFXActor(AActor* InActor)
{
	TrailSplineVFXActor = InActor;
}


void ACS_TrailGroup::SetPathTriggeredVisual(
	UNiagaraSystem* InFX,
	float InFXScale,
	bool bInOverrideTint,
	const FLinearColor& InTint,
	float InTransitionDuration)
{
	PathTriggeredFX = InFX;
	PathTriggeredFXScale = FMath::Max(InFXScale, 0.01f);
	bPathOverrideTint = bInOverrideTint;
	PathTriggeredTint = InTint;
	PathTransitionDuration = FMath::Max(InTransitionDuration, 0.f);
}


void ACS_TrailGroup::SetPathExtraVisual(
	UNiagaraSystem* InFX,
	float InFXScale,
	float InSideOffset,
	bool bInOverrideTint,
	const FLinearColor& InTint)
{
	PathExtraFX = InFX;
	PathExtraFXScale = FMath::Max(InFXScale, 0.01f);
	PathExtraFXSideOffset = FMath::Max(InSideOffset, 0.f);
	bPathExtraOverrideTint = bInOverrideTint;
	PathExtraTint = InTint;
}


void ACS_TrailGroup::SpawnPathExtraFX()
{
	if (bPathExtraSpawned || !PathExtraFX)
	{
		return;
	}

	AActor* SplineActor = TrailSplineVFXActor.Get();
	if (!SplineActor)
	{
		// 样条 Actor 已被寿命定时器收掉，或这条轨迹不是样条模式
		return;
	}

	USceneComponent* AttachTarget = SplineActor->GetRootComponent();
	if (!AttachTarget)
	{
		return;
	}

	bPathExtraSpawned = true;

	// 左右对称：偏移在【相对空间】里做（局部 Y 轴 = Actor 的右方向），
	// 这样轨迹是斜的也不会错位。偏移为 0 时只生成居中一份。
	TArray<float, TInlineAllocator<2>> SideOffsets;
	if (PathExtraFXSideOffset <= KINDA_SMALL_NUMBER)
	{
		SideOffsets.Add(0.f);
	}
	else
	{
		SideOffsets.Add(-PathExtraFXSideOffset);
		SideOffsets.Add(PathExtraFXSideOffset);
	}

	for (const float SideOffset : SideOffsets)
	{
		// 必须挂到承载样条的那个 Actor 上：样条数据接口取的是
		// "所属 Actor 的第一个 USplineComponent"，换 Actor 生成会跑到世界原点。
		UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			PathExtraFX,
			AttachTarget,
			NAME_None,
			FVector(0.f, SideOffset, 0.f),
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/true,
			/*bAutoActivate=*/true);

		if (!Comp)
		{
			continue;
		}

		Comp->SetWorldScale3D(FVector(PathExtraFXScale));

		if (bPathExtraOverrideTint)
		{
			Comp->SetVariableLinearColor(FName("User.Tint"), PathExtraTint);
		}

		PathExtraFXComps.Add(Comp);
	}

	UE_LOG(LogTemp, Warning,
		TEXT("[轨迹触发] 附加路径特效已生成 %d 份（左右偏移=%.1fcm，缩放=%.2f）"),
		PathExtraFXComps.Num(), PathExtraFXSideOffset, PathExtraFXScale);
}


void ACS_TrailGroup::SwapTrailSplineVisual()
{
	// 附加层与"换色 / 换系统"完全独立：先处理，且自带去重守卫。
	// 这样即使没勾颜色覆盖、也没配触发系统，雷电照样会在路径上叠出这层。
	SpawnPathExtraFX();

	// 一条轨迹只换一次，重复换会反复建组件、反复清粒子
	if (bTrailVisualSwapped)
	{
		return;
	}

	AActor* SplineActor = TrailSplineVFXActor.Get();
	if (!SplineActor)
	{
		// 样条 Actor 已被寿命定时器收掉，或本条轨迹不是样条模式
		return;
	}

	UNiagaraComponent* OldComp = SplineActor->FindComponentByClass<UNiagaraComponent>();
	if (!OldComp || !OldComp->GetAsset())
	{
		return;
	}

	// ---------- 方案 A：只覆盖颜色参数（首选，粒子零中断） ----------
	//
	// 很多时候"换特效"其实只是换了个颜色（本项目 NS_Spline_MiasmaBoil 与
	// NS_Spline_MiasmaBoil1 的唯一差异就是 User.Tint），这种时候去换系统
	// 纯属自找空缺：旧粒子被清空、新系统要重新攒满整条路径。
	if (bPathOverrideTint)
	{
		bTrailVisualSwapped = true;

		OldComp->SetVariableLinearColor(FName("User.Tint"), PathTriggeredTint);

		// 校验参数是否存在：setter 遇到名字/类型不匹配是静默失败的，
		// 不校验的话表现为"触发了但颜色没变"，很难查。
		// 注意：无论校验结果如何都保留上面的设置，避免校验误判把功能挡掉。
		const FNiagaraVariable TintVar(FNiagaraTypeDefinition::GetColorDef(), FName("User.Tint"));
		const bool bHasTint = OldComp->GetAsset()->GetExposedParameters().IndexOf(TintVar) != INDEX_NONE;

		if (bHasTint)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[轨迹触发] 路径颜色已覆盖为 (%.2f,%.2f,%.2f)（不换系统，粒子不中断）"),
				PathTriggeredTint.R, PathTriggeredTint.G, PathTriggeredTint.B);
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[轨迹触发] %s 的参数表里没找到 User.Tint，颜色可能不生效；")
				TEXT("请改用交叉淡化，或在资产里加一个 User.Tint 变量。"),
				*GetNameSafe(OldComp->GetAsset()));
		}
		return;
	}

	// ---------- 方案 B：换成另一个系统，交叉淡化兜底 ----------
	if (!PathTriggeredFX || OldComp->GetAsset() == PathTriggeredFX)
	{
		// 没配新系统，或本来就是同一个系统：什么都不用做
		return;
	}

	// 不依赖样条的特效走逐点生成（由各 TrailMark 自己 SpawnSystemAtLocation），
	// 这里只负责"整条样条视觉"的替换，避免两套同时生成。
	if (!CS_TrailFXUtility::IsSplineDependent(PathTriggeredFX))
	{
		return;
	}

	bTrailVisualSwapped = true;
	CrossFadeTrailVisual(SplineActor, OldComp, PathTriggeredFX);
}


void ACS_TrailGroup::CrossFadeTrailVisual(
	AActor* SplineActor,
	UNiagaraComponent* OldComp,
	UNiagaraSystem* NewSystem)
{
	UWorld* World = GetWorld();
	if (!World || !SplineActor || !OldComp || !NewSystem)
	{
		return;
	}

	// 新组件挂到旧组件同一个父节点上：
	// 这样引擎取样条时 GetAttachmentRootActor() 仍是这个 SplineActor，
	// 会找到同一个 USplineComponent，新特效才会沿原路径生成而不是回到世界原点。
	USceneComponent* AttachParent = OldComp->GetAttachParent();
	if (!AttachParent)
	{
		AttachParent = SplineActor->GetRootComponent();
	}

	UNiagaraComponent* NewComp = NewObject<UNiagaraComponent>(SplineActor);
	if (!NewComp)
	{
		return;
	}

	// 先挂接并注册，再 SetAsset：
	// SetAsset 会重建模拟实例，组件已注册时才会立刻创建渲染/模拟状态。
	NewComp->SetupAttachment(AttachParent);
	NewComp->SetAutoActivate(false);
	NewComp->RegisterComponent();

	NewComp->SetAsset(NewSystem);
	NewComp->SetWorldLocationAndRotation(
		OldComp->GetComponentLocation(), OldComp->GetComponentRotation());
	NewComp->SetRelativeScale3D(FVector(PathTriggeredFXScale));

	// Progress 默认是 1（整条铺满）：C++ 建的组件没有蓝图 Timeline 驱动，
	// 不会像蓝图那样从 0 再长一遍，切换瞬间就是满的。
	NewComp->Activate(/*bReset=*/true);

	// 旧组件只 Deactivate，绝不调 SetAsset / Destroy：
	// Deactivate 只是停止发射，已经在飞的粒子按各自寿命自然排空，
	// 正好盖住新特效长起来之前的这段时间 —— 这就是"没有空缺"的关键。
	OldComp->Deactivate();

	TWeakObjectPtr<UNiagaraComponent> WeakOld(OldComp);
	FTimerHandle TransitionHandle;
	World->GetTimerManager().SetTimer(
		TransitionHandle,
		FTimerDelegate::CreateWeakLambda(World, [WeakOld]()
		{
			if (UNiagaraComponent* StillThere = WeakOld.Get())
			{
				StillThere->DestroyComponent();
			}
		}),
		PathTransitionDuration,
		/*bLoop=*/false);

	UE_LOG(LogTemp, Warning,
		TEXT("[轨迹触发] 路径视觉交叉淡化到 %s（缩放=%.2f，过渡=%.2fs，旧粒子自然排空）"),
		*GetNameSafe(NewSystem), PathTriggeredFXScale, PathTransitionDuration);
}


void ACS_TrailGroup::TriggerWholeTrail(ACS_CubeProjectile* Cube, FGameplayTag CubeTag)
{
	// ★ 去重：同一颗方块只触发一次整条轨迹
	if (TriggeredBy.Contains(Cube))
	{
		return;
	}
	TriggeredBy.Add(Cube);
	TriggeringCube = Cube;

	// 广播给整条轨迹上的每个点。
	// 注意调用的是 ExecuteTrailEffect 而不是 OnCubeOverlap，
	// 否则点会把请求再转回 Group，造成无限递归。
	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		if (ACS_TrailMark* Mark = WeakMark.Get())
		{
			Mark->ExecuteTrailEffect(CubeTag, TriggeredLifetime);
		}
	}

	// 触发只换色：不再重置组寿命，轨迹按原本的出生时间到期。
	// （需要"激活后统一延长"时再在这里改。）

	// 雷碰到自然轨迹 = 组合触发：把整条路径的毒气换成配置的触发特效。
	// 只换系统不换 Actor，新特效沿原样条生长，位置不会跑偏。
	if (CubeTag.MatchesTag(CSElementTags::Lightning()))
	{
		SwapTrailSplineVisual();
	}

	// 进入"已激活"状态：之后经过这条轨迹的敌人都会被僵直
	bActivated = true;

	// 整条轨迹对范围内敌人统一结算一次效果（瞬时伤害）
	ApplyTrailEffectToEnemies(CubeTag);
}


void ACS_TrailGroup::ApplyStunToEnemiesInTrail()
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupStun), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	// 同时查 Pawn 和 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams QueryTypes;
	QueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	QueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		if (!World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(QueryTypes), Shape, QueryParams))
		{
			continue;
		}

		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
			{
				UniqueEnemies.Add(Found);
			}
		}
	}

	// 已经在这条轨迹上被僵直过的敌人不再重复触发，
	// 否则每 0.25 秒重新计时会变成永久定身。
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy || StunnedEnemies.Contains(Enemy))
		{
			continue;
		}

		StunnedEnemies.Add(Enemy);

		// 走"导电"状态而不是直接调 ApplyStun：
		// 状态的到期由属性组件负责，直接调敌人只会锁住却没人解锁。
		if (UCS_ElementComponent* Comp = Enemy->FindComponentByClass<UCS_ElementComponent>())
		{
			Comp->ApplyStatus(CSElementTags::Conduct(), IgnoredActor.Get(), nullptr, true,
				TrailStunDuration);
		}
	}
}


void ACS_TrailGroup::ApplyTrailEffectToEnemies(FGameplayTag CubeTag)
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupEffect), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	// 同时查 Pawn 和 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams QueryTypes;
	QueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	QueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	// 多个点会重复扫到同一敌人，先去重
	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		const bool bFound = World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(QueryTypes), Shape, QueryParams);

		if (bFound)
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
				{
					UniqueEnemies.Add(Found);
				}
			}
		}

#if ENABLE_DRAW_DEBUG
		// 在真实检测点绘制判定范围，用的是同一份坐标与半径，
		// 所以"看到的球"就是"实际生效的范围"。
		if (bShowDebugDraw)
		{
			// 扫到敌人画红色（说明这里正在造成伤害），空的范围画灰色
			const FColor DebugColor = bFound ? FColor::Red : FColor(90, 90, 90);
			DrawDebugSphere(World, Mark->GetActorLocation(), TrailDetectRadius,
				/*Segments=*/12, DebugColor, /*bPersistentLines=*/false,
				/*LifeTime=*/1.f, /*DepthPriority=*/0, /*Thickness=*/1.f);

			// 有敌人时连线，能直接看出是哪几个敌人被结算
			if (bFound)
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					if (const ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						DrawDebugLine(World, Mark->GetActorLocation(),
							Found->GetActorLocation(), FColor::Orange,
							false, 1.f, 0, 1.5f);
					}
				}
			}
		}
#endif
	}

	// 只有"雷电"能力触发时才产生效果：轨迹是自然属性，
	// 雷碰到它 = 雷 + 自然 → 导电（整条轨迹上的敌人僵直）。
	if (!CubeTag.MatchesTag(CSElementTags::Lightning()))
	{
		return;
	}

	ACS_CubeProjectile* SourceCube = TriggeringCube.Get();
	AActor* SourceActor = SourceCube ? static_cast<AActor*>(SourceCube) : this;

	APawn* InstigatorPawn = SourceCube
		? SourceCube->GetInstigator()
		: Cast<APawn>(IgnoredActor.Get());
	AController* InstigatorController = SourceCube
		? SourceCube->GetInstigatorController()
		: (InstigatorPawn ? InstigatorPawn->GetController() : nullptr);

	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy)
		{
			continue;
		}

		// 先挂一份"仅用于反应"的自然：轨迹本身就是自然属性来源，
		// 不附带毒 / 减速载荷。
		if (UCS_ElementComponent* Comp = Enemy->FindComponentByClass<UCS_ElementComponent>())
		{
			Comp->ApplyStatus(CSElementTags::Nature(), SourceActor, InstigatorController, false);
		}

		FCSElementHitContext Context;
		Context.Target = Enemy;
		Context.Damage = TrailLightningDamage;
		Context.ElementTag = CSElementTags::Lightning();
		Context.DamageSource = SourceActor;
		Context.InstigatorPawn = InstigatorPawn;
		Context.InstigatorController = InstigatorController;
		Context.bApplyPayload = false;

		// 走统一管线：雷 + 自然 → 导电
		if (SourceCube)
		{
			SourceCube->ApplyElementalDamage(Context);
		}
		else
		{
			UCS_ElementComponent::ApplyElementalHit(Context);
		}
	}
}


void ACS_TrailGroup::SetTrailSlowParams(float InRatio, float InDuration, float InRadius)
{
	TrailSlowRatio = FMath::Clamp(InRatio, 0.f, 1.f);
	TrailSlowDuration = FMath::Max(InDuration, 0.f);

	// 轨迹点的判定半径与减速范围保持一致，
	// 这样"看到雾的地方"和"被减速的地方"不会错位。
	if (InRadius > 0.f)
	{
		TrailDetectRadius = InRadius;
	}
}


void ACS_TrailGroup::ApplySlowToEnemiesInTrail()
{
	UWorld* World = GetWorld();
	if (!World || Marks.Num() == 0 || TrailSlowDuration <= 0.f)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TrailGroupSlow), false, this);
	if (IgnoredActor.IsValid())
	{
		QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}

	// 同时查 Pawn 和 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams QueryTypes;
	QueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	QueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	const FCollisionShape Shape = FCollisionShape::MakeSphere(TrailDetectRadius);
	TArray<FOverlapResult> Overlaps;

	TSet<ACS_EnemyCharacter*> UniqueEnemies;

	for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : Marks)
	{
		ACS_TrailMark* Mark = WeakMark.Get();
		if (!Mark)
		{
			continue;
		}

		Overlaps.Reset();
		const bool bFound = World->OverlapMultiByObjectType(
			Overlaps, Mark->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(QueryTypes), Shape, QueryParams);

		if (bFound)
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
				{
					UniqueEnemies.Add(Found);
				}
			}
		}

#if ENABLE_DRAW_DEBUG
		// 调试绘制放在这里而不是 ApplyTrailEffectToEnemies：
		// 那个函数只在轨迹被雷电激活时调用一次，
		// 而方块飞行时真正每 0.5 秒执行的是本函数。
		// 画在检测现场，看到的球就是实际生效的判定范围。
		if (bShowDebugDraw)
		{
			const FColor DebugColor = bFound ? FColor::Red : FColor(90, 90, 90);
			DrawDebugSphere(World, Mark->GetActorLocation(), TrailDetectRadius,
				/*Segments=*/12, DebugColor, /*bPersistentLines=*/false,
				/*LifeTime=*/TrailSlowCheckInterval * 2.f, /*DepthPriority=*/0, /*Thickness=*/1.5f);

			if (bFound)
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					if (const ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						DrawDebugLine(World, Mark->GetActorLocation(),
							Found->GetActorLocation(), FColor::Orange,
							false, TrailSlowCheckInterval * 2.f, 0, 1.5f);
					}
				}
			}
		}
#endif
	}

	// 减速走属性状态：同一敌人反复进入雾里只刷新时长，不会重复乘算倍率
	for (ACS_EnemyCharacter* Enemy : UniqueEnemies)
	{
		if (!Enemy)
		{
			continue;
		}

		if (UCS_ElementComponent* Comp = Enemy->FindComponentByClass<UCS_ElementComponent>())
		{
			// 减速倍率取自状态表（DA_CS_StatusSet 里的 Slow），
			// 轨迹只负责决定"作用多久"，避免两处各配一份倍率互相打架。
			Comp->ApplyStatus(CSElementTags::Slow(), IgnoredActor.Get(), nullptr, true,
				TrailSlowDuration);
		}
	}
}


void ACS_TrailGroup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 轨迹减速：独立于"是否被激活"，只要雾还在就持续生效
	if (RemainingLifetime > 0.f)
	{
		ElapsedSinceSlowCheck += DeltaSeconds;
		if (ElapsedSinceSlowCheck >= TrailSlowCheckInterval)
		{
			ElapsedSinceSlowCheck = 0.f;
			ApplySlowToEnemiesInTrail();
		}
	}

	// 激活后持续检测经过轨迹的敌人并僵直。
	// 用较高频率（0.25s）而不是逐帧，兼顾响应速度与开销。
	if (bActivated && RemainingLifetime > 0.f)
	{
		ElapsedSinceStunCheck += DeltaSeconds;
		if (ElapsedSinceStunCheck >= TrailStunCheckInterval)
		{
			ElapsedSinceStunCheck = 0.f;
			ApplyStunToEnemiesInTrail();
		}
	}

	RemainingLifetime -= DeltaSeconds;
	if (RemainingLifetime <= 0.f)
	{
		// 先断开关系再销毁点。
		// 不能直接遍历 Marks 调 Destroy()：Destroy 会同步触发 Mark::EndPlay，
		// 而 EndPlay 会回调 UnregisterMark() 去修改 Marks，
		// 等于在遍历中修改正在使用的数组，UE 会抛 Ensure（数组迭代器失效）。
		TArray<TWeakObjectPtr<ACS_TrailMark>> MarksToDestroy = Marks;

		// 先清空自己的列表，这样 EndPlay 回来注销时没有副作用
		Marks.Reset();

		for (const TWeakObjectPtr<ACS_TrailMark>& WeakMark : MarksToDestroy)
		{
			if (ACS_TrailMark* Mark = WeakMark.Get())
			{
				Mark->Destroy();
			}
		}

		Destroy();
	}
}
