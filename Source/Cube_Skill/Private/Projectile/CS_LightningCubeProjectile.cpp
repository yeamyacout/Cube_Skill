// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_LightningCubeProjectile.h"

#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSLightningFX, Log, All);

namespace
{
	/** 蓝图未配置时兜底加载的默认特效资源路径 */
	const TCHAR* const DefaultAuraFXPath     = TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Yellow.NS_Absorption_Yellow");
	const TCHAR* const DefaultPathFXPath     = TEXT("/Game/GrimzaFX_simple_lightning/Particles/NS_Lightning_01b.NS_Lightning_01b");

	/** 样条路径特效蓝图（Free Spline VFX 包） */
	const TCHAR* const DefaultSplineVFXClassPath =
		TEXT("/Game/_SplineVFX/_GenericSource/BP/BP_SplineVFX_ElectricLightning.BP_SplineVFX_ElectricLightning_C");
	const TCHAR* const DefaultEnemyHitFXPath = TEXT("/Game/VFX/NS_EnemyHit_Lightning.NS_EnemyHit_Lightning");

	/** 距离小于该值（cm）视为同一点，避免除零和退化扫掠 */
	constexpr float MinValidDistance = 1.f;
}

ACS_LightningCubeProjectile::ACS_LightningCubeProjectile()
{
	CubeColor = FLinearColor(0.55f, 0.15f, 1.f, 1.f);   // 紫色，代表雷电

	// 雷电方块穿过一切物体，也不做物理弹跳
	bEnableCollisionDetection = false;
	bEnablePhysicsOnImpact = false;
	bEnableEnemyKnockback = false;

	// 攻击判定：每 0.5 秒扫描一次 EnemyDetectRadius 范围内的敌人，
	// 扫描到的每个敌人都触发 OnEnemyHitEffect（伤害 + 特效）。
	// 回收途中继续保持扫描，让方块"电着回来"。
	EnemyDetectInterval = 0.5f;
	EnemyDetectRadius = 300.f;
	bDetectEnemiesWhileReturning = true;
	bAllowRepeatEnemyHit = true;

	// 默认特效资源，蓝图里可随时替换
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> AuraFinder(DefaultAuraFXPath);
	if (AuraFinder.Succeeded())
	{
		FlightAuraFX = AuraFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> PathFinder(DefaultPathFXPath);
	if (PathFinder.Succeeded())
	{
		TeleportPathFX = PathFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> HitFinder(DefaultEnemyHitFXPath);
	if (HitFinder.Succeeded())
	{
		EnemyHitFX = HitFinder.Object;
	}

	// 冲刺路径样条蓝图同样只被字符串路径引用：不进包时 SpawnDashSplineVFX 会
	// 退化成"在起点放一发 NS_Lightning_01b"，看起来就是冲刺特效不对。
	// 在 CDO 上显式引用一次，让 cook 把它带进包。
	static ConstructorHelpers::FClassFinder<AActor> SplineVFXFinder(DefaultSplineVFXClassPath);
	if (SplineVFXFinder.Succeeded())
	{
		TeleportSplineVFXClass = SplineVFXFinder.Class;
	}
}


FGameplayTag ACS_LightningCubeProjectile::GetCubeTag() const
{
	// 与 Config/DefaultGameplayTags.ini 中声明的标签对应。
	// Tag 必须在 ini 里显式声明，否则 RequestGameplayTag 会返回空标签，
	// 轨迹点就无法区分是哪种能力触发的（日志里会显示 Tag=None）。
	return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Cube.Lightning"), /*ErrorIfNotFound=*/false);
}


void ACS_LightningCubeProjectile::BeginPlay()
{
	Super::BeginPlay();

	// 飞行光环：挂在方块根组件上跟随移动，方块销毁时自动清理（见 EndPlay）
	UNiagaraSystem* Aura = FlightAuraFX;
	if (!Aura)
	{
		Aura = LoadObject<UNiagaraSystem>(nullptr, DefaultAuraFXPath);
	}

	if (Aura && !FlightAuraComponent && GetRootComponent())
	{
		FlightAuraComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(
			Aura,
			GetRootComponent(),
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/false,
			/*bAutoActivate=*/true);
	}

	// 方块进入回收时给光环续命，保证回收全程都有特效（见 HandleStateChanged）
	OnStateChanged.AddDynamic(this, &ACS_LightningCubeProjectile::HandleStateChanged);
}


void ACS_LightningCubeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 销毁前解绑，避免委托里残留已失效的 this
	OnStateChanged.RemoveDynamic(this, &ACS_LightningCubeProjectile::HandleStateChanged);

	if (FlightAuraComponent)
	{
		FlightAuraComponent->Deactivate();
		FlightAuraComponent->DestroyComponent();
		FlightAuraComponent = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_LightningCubeProjectile::HandleStateChanged()
{
	// 只在实际进入回收时续命：
	//   飞到最大距离 → Returning；撞墙/撞物 → Blocked → Returning。
	// 不在 Blocked 里处理，避免撞墙时连续重置两次造成闪烁。
	const ECSProjectileState CurrentState = GetProjectileState();
	if (CurrentState != ECSProjectileState::Returning)
	{
		return;
	}

	if (!FlightAuraComponent)
	{
		return;
	}

	// 重新开始播放：回收要飞几秒，一次性/有限时长的系统只播一遍的话
	// 半路就空了，这里从回收入口强制重播，覆盖到方块销毁。
	FlightAuraComponent->Activate(/*bReset=*/true);

	UE_LOG(LogCSLightningFX, Log,
		TEXT("[雷电] %s 进入回收，飞行光环重新激活以覆盖回收全程"),
		*GetNameSafe(this));
}


void ACS_LightningCubeProjectile::OnEnemyHitEffect(ACS_EnemyCharacter* Enemy)
{
	if (!Enemy)
	{
		return;
	}

	// 基类已完成范围扫描，这里只需处理「被扫到的这一个敌人」
	ApplyElementalDamage(MakeElementHit(Enemy, LightningDamage, CSElementTags::Lightning()));
	SpawnEnemyHitEffects(Enemy);

	// 命中音：
	// 雷电方块不靠物理 OnProjectileHit，而是自己扫描范围内的敌人，
	// 所以基类里那条 PlayImpactSound 永远不会走到。
	// 在这里补一次——PlayImpactSound 内部已经有 bImpactSoundPlayed 去重，
	// 这里不要再手动设标记，否则会把它自己挡在门外（踩过这个坑）。
	PlayImpactSound();

	// 雷 + 自然 = 导电僵直：由属性组件的反应表处理，这里不再单独判断标记
}


void ACS_LightningCubeProjectile::SpawnSplinePathEffect(
	const FVector& FromLocation, const FVector& FinalLocation, const FVector& DashDirection)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// ---------- 1. 加载样条特效蓝图 ----------
	// 这套资源是「蓝图 + 样条组件 + Niagara」的结构：
	//   User.Extent 只是粒子发射半径，不是路径长度，
	//   单纯 SpawnSystemAtLocation 一个 Niagara 组件是看不到路径效果的。
	//   必须生成蓝图 Actor，再设置它的 SplineComponent 才能出完整路径。
	UClass* SplineVFXClass = TeleportSplineVFXClass;
	if (!SplineVFXClass)
	{
		SplineVFXClass = LoadClass<AActor>(nullptr, DefaultSplineVFXClassPath);
	}

	if (!SplineVFXClass)
	{
		// 蓝图缺失时退回旧的纯 Niagara 方案，至少保证有反馈
		UNiagaraSystem* FallbackFX = TeleportPathFX;
		if (!FallbackFX)
		{
			FallbackFX = LoadObject<UNiagaraSystem>(nullptr, DefaultPathFXPath);
		}
		if (FallbackFX)
		{
			UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				World, FallbackFX, FromLocation, DashDirection.Rotation(),
				FVector(1.f), false, true);
			ScheduleDestroyNiagara(World, Comp, TeleportPathFXDuration);
		}
		return;
	}

	// ---------- 2. 生成样条特效 Actor ----------
	const FRotator SpawnRotation = DashDirection.Rotation();
	const FVector SpawnLocation = FromLocation - DashDirection * TeleportPathFXEndPadding;

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* SplineActor = World->SpawnActor<AActor>(
		SplineVFXClass, SpawnLocation, SpawnRotation, Params);

	if (!SplineActor)
	{
		UE_LOG(LogTemp, Warning, TEXT("[冲刺样条] SpawnActor 失败"));
		return;
	}

	// ---------- 3. 把冲刺路径写进样条 ----------
	USplineComponent* SplineComp = SplineActor->FindComponentByClass<USplineComponent>();
	UNiagaraComponent* NiagaraComp = SplineActor->FindComponentByClass<UNiagaraComponent>();

	UE_LOG(LogTemp, Warning, TEXT("[冲刺样条] Actor=%s 样条=%s Niagara=%s 距离=%.1f"),
		*SplineActor->GetName(),
		SplineComp ? TEXT("有") : TEXT("无"),
		NiagaraComp ? TEXT("有") : TEXT("无"),
		FVector::Dist(FromLocation, FinalLocation));

	if (!SplineComp)
	{
		// 蓝图不是预期的样条结构，直接销毁避免留下空 Actor
		SplineActor->Destroy();
		return;
	}

	const FVector SplineStart = FromLocation - DashDirection * TeleportPathFXEndPadding;
	const FVector SplineEnd = FinalLocation + DashDirection * TeleportPathFXEndPadding;

	// 用世界坐标重建样条：只保留起止两点，直线连接
	SplineComp->ClearSplinePoints(/*bUpdateSpline=*/false);
	SplineComp->AddSplinePoint(SplineStart, ESplineCoordinateSpace::World, /*bUpdateSpline=*/false);
	SplineComp->AddSplinePoint(SplineEnd, ESplineCoordinateSpace::World, /*bUpdateSpline=*/false);

	// 强制线性插值：直线冲刺不需要曲线，避免首尾出现弧度
	const int32 LastPointIndex = SplineComp->GetNumberOfSplinePoints() - 1;
	SplineComp->SetSplinePointType(0, ESplinePointType::Linear, /*bUpdateSpline=*/false);
	if (LastPointIndex > 0)
	{
		SplineComp->SetSplinePointType(LastPointIndex, ESplinePointType::Linear, /*bUpdateSpline=*/false);
	}

	// 必须调用：样条数据变了要让 Niagara 那边的样条数据接口重新采样
	SplineComp->UpdateSpline();

	// 关键修复：显式把样条组件绑定到 Niagara 的样条数据接口。
	// 蓝图里这个绑定是构造期完成的，但代码 Spawn 后若绑定未生效，
	// Niagara 采样到的样条为空 → 粒子位置为 (0,0,0) → 表现为"黑色闪电"。
	// 这里主动把 SplineComp 塞给所有名为 MySpline/Spline 的数据接口参数。
	if (NiagaraComp)
	{
		const TArray<FName> SplineBindNames = {
			TEXT("User.MySpline"), TEXT("User.Spline"),
			TEXT("MySpline"), TEXT("Spline")
		};
		for (const FName& BindName : SplineBindNames)
		{
			NiagaraComp->SetNiagaraVariableObject(BindName.ToString(), SplineComp);
		}
	}

	UE_LOG(LogTemp, Warning, TEXT("[冲刺样条] 已设置 %d 个点，长度=%.1f，终点=(%.0f,%.0f,%.0f)"),
		SplineComp->GetNumberOfSplinePoints(),
		SplineComp->GetSplineLength(),
		SplineComp->GetLocationAtSplinePoint(LastPointIndex, ESplineCoordinateSpace::World).X,
		SplineComp->GetLocationAtSplinePoint(LastPointIndex, ESplineCoordinateSpace::World).Y,
		SplineComp->GetLocationAtSplinePoint(LastPointIndex, ESplineCoordinateSpace::World).Z);

	// ---------- 4. 外观参数 ----------
	if (NiagaraComp)
	{
		// 顺序很重要：
		//   ① 先停掉模拟，避免用默认样条跑出畸形粒子
		//   ② 设置外观参数
		//   ③ Reinitialize 重新初始化（会重新读取样条数据接口）
		//   ④ 再激活
		NiagaraComp->Deactivate();
		NiagaraComp->SetPaused(true);

		// 整体缩放：影响特效 Actor 的世界尺寸
		if (!FMath::IsNearlyEqual(TeleportSplineVFXScale, 1.f, 0.001f))
		{
			SplineActor->SetActorScale3D(FVector(TeleportSplineVFXScale));
		}

		NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Brightness"), TeleportSplineVFXBrightness);

		// 0 表示不覆盖资产默认值
		if (TeleportSplineVFXWidth > 0.f)
		{
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User._Width"), TeleportSplineVFXWidth);
		}
		if (TeleportSplineVFXCount > 0.f)
		{
			NiagaraComp->SetNiagaraVariableFloat(TEXT("User.Count"), TeleportSplineVFXCount);
		}

		// 重新初始化：让所有发射器按当前样条重新采样
		NiagaraComp->ReinitializeSystem();

		// Reinitialize 会把 pause 状态一起重置，这里再明确恢复
		NiagaraComp->SetPaused(false);
		NiagaraComp->Activate(true);
	}

	// ---------- 5. 定时销毁 ----------
	// 用 World 作 owner：方块先回收也不影响这个 Actor 的清理
	TWeakObjectPtr<AActor> WeakSplineActor(SplineActor);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(
		Handle,
		FTimerDelegate::CreateWeakLambda(World, [WeakSplineActor]()
		{
			if (AActor* Actor = WeakSplineActor.Get())
			{
				Actor->Destroy();
			}
		}),
		TeleportPathFXDuration,
		false);
}


void ACS_LightningCubeProjectile::SpawnEnemyHitEffects(ACS_EnemyCharacter* Enemy)
{
	UWorld* World = GetWorld();
	if (!Enemy || !World)
	{
		return;
	}

	// 蓝图未配置时从默认路径兜底加载，保证一定有特效
	UNiagaraSystem* FX = EnemyHitFX;
	if (!FX)
	{
		FX = LoadObject<UNiagaraSystem>(nullptr, DefaultEnemyHitFXPath);
	}
	if (!FX)
	{
		return;
	}

	// 优先挂到骨骼网格，敌人移动/转身时特效跟着走
	ACharacter* EnemyChar = Cast<ACharacter>(Enemy);
	USceneComponent* AttachTarget = EnemyChar && EnemyChar->GetMesh()
		? EnemyChar->GetMesh()
		: Enemy->GetRootComponent();

	if (!AttachTarget)
	{
		return;
	}

	// 挂载点：默认在敌人身体中心，可再按胶囊高度上抬一半，避免埋进模型
	FVector AttachOffset = EnemyHitFXOffset;
	if (bEnemyHitFXAutoHeight && EnemyChar)
	{
		if (const UCapsuleComponent* Capsule = EnemyChar->GetCapsuleComponent())
		{
			AttachOffset.Z += Capsule->GetScaledCapsuleHalfHeight() * 0.5f;
		}
	}

	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		FX,
		AttachTarget,
		NAME_None,
		AttachOffset,
		FRotator(EnemyHitFXPitch, EnemyHitFXYaw, EnemyHitFXRoll),
		EAttachLocation::KeepRelativeOffset,
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	if (!Comp)
	{
		return;
	}

	// 先重启模拟再设缩放：ReinitializeSystem 会重置组件状态，
	// 顺序反了会导致刚设好的缩放被清掉。
	Comp->ReinitializeSystem();
	Comp->Activate(true);

	// 统一缩放或 XYZ 分轴缩放
	const FVector EffectScale = bEnemyHitFXUniformScale
		? FVector(EnemyHitFXScale)
		: FVector(EnemyHitFXScaleX, EnemyHitFXScaleY, EnemyHitFXScaleZ);

	// 两条路径同时设置：组件缩放（Mesh 渲染器）+ Niagara 内部 User 参数。
	// 资产里不存在的 User 参数会被安全忽略。
	Comp->SetWorldScale3D(EffectScale);
	Comp->SetNiagaraVariableFloat(TEXT("ScaleX"), EffectScale.X);
	Comp->SetNiagaraVariableFloat(TEXT("ScaleY"), EffectScale.Y);
	Comp->SetNiagaraVariableFloat(TEXT("ScaleZ"), EffectScale.Z);

	// 骨骼网格没开 CPU Access 时，Niagara 的三角面/顶点采样函数会被直接解绑，
	// 采样位置全为 0，表现就是电弧缩在敌人脚底。这里提前点破，省得再去翻 Niagara 日志。
	if (USkeletalMesh* MeshAsset = (EnemyChar && EnemyChar->GetMesh())
		? EnemyChar->GetMesh()->GetSkeletalMeshAsset()
		: nullptr)
	{
		static TSet<const USkeletalMesh*> WarnedNoCPUAccess;
		if (!WarnedNoCPUAccess.Contains(MeshAsset))
		{
			bool bAnyLODAllowsCPUAccess = false;
			for (int32 LODIndex = 0; LODIndex < MeshAsset->GetLODNum(); ++LODIndex)
			{
				const FSkeletalMeshLODInfo* LODInfo = MeshAsset->GetLODInfo(LODIndex);
				if (LODInfo && LODInfo->bAllowCPUAccess)
				{
					bAnyLODAllowsCPUAccess = true;
					break;
				}
			}

			if (!bAnyLODAllowsCPUAccess)
			{
				WarnedNoCPUAccess.Add(MeshAsset);
				UE_LOG(LogCSLightningFX, Warning,
					TEXT("[雷电] 敌人骨骼网格 %s 的所有 LOD 都没开 Allow CPU Access，"
						 "Niagara 骨骼采样拿不到三角形数据，电弧会全部塌在脚底。请在 LOD Settings 里勾上。"),
					*MeshAsset->GetName());
			}
		}
	}

	// 新特效用 Sample Skeletal Mesh 采样敌人身体。该数据接口只认
	// SkeletalMeshComponent / SkeletalMeshActor / Actor，所以直接把敌人的网格组件喂进去。
	// 只有资产里真存在这个用户参数才写值；没有就直接跳过，老特效不受影响。
	if (!EnemyHitFXMeshParam.IsNone() && EnemyChar && EnemyChar->GetMesh())
	{
		TArray<FNiagaraVariable> UserParams;
		FX->GetExposedParameters().GetParameters(UserParams);

		const bool bHasMeshParam = UserParams.ContainsByPredicate(
			[this](const FNiagaraVariable& Param) { return Param.GetName() == EnemyHitFXMeshParam; });

		if (bHasMeshParam)
		{
			Comp->SetVariableObject(EnemyHitFXMeshParam, EnemyChar->GetMesh());
		}
	}

	ScheduleDestroyNiagara(World, Comp, EnemyHitFXDuration);
}


bool ACS_LightningCubeProjectile::ExecuteTeleport()
{
	UE_LOG(LogTemp, Warning, TEXT("[瞬移诊断] ExecuteTeleport 被调用：%s（已用过=%d）"),
		*GetName(), bTeleportUsed ? 1 : 0);

	if (bTeleportUsed)
	{
		return false;
	}

	UWorld* World = GetWorld();
	ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
	if (!World || !OwnerChar)
	{
		return false;
	}

	bTeleportUsed = true;

	// 音效放到真正位移之后再播，见函数末尾。
	// 之前放在这里，只要走进本函数就响，即使后面因为撞墙/距离太近
	// 导致玩家实际没动，也会误响一声。
	// ---------- 1. 锁定方块当前位置作为冲刺目标 ----------
	// 冲刺开始后即使方块继续飞，目标也不再变化
	const FVector FromLocation = OwnerChar->GetActorLocation();
	const FVector TargetLocation = GetActorLocation();

	FVector DashDirection = TargetLocation - FromLocation;
	const float FullDistance = DashDirection.Size();
	DashDirection = DashDirection.GetSafeNormal();

	// ---------- 2. 胶囊扫掠求最远可达点（撞墙截断）----------
	// 即使目标在墙后，玩家也只会停在墙前，不会穿墙或飞出地图
	FVector FinalLocation = TargetLocation;

	if (FullDistance > MinValidDistance)
	{
		FHitResult SweepHit;
		FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(CS_DashSweep), false, OwnerChar);
		SweepParams.AddIgnoredActor(OwnerChar);

		const UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent();
		const float CapsuleRadius = Capsule ? Capsule->GetScaledCapsuleRadius() : DashProbeRadius;
		const float CapsuleHalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : CapsuleRadius;

		const bool bBlocked = World->SweepSingleByChannel(
			SweepHit,
			FromLocation,
			TargetLocation,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight),
			SweepParams);

		if (bBlocked)
		{
			// 停在障碍之前，并留出胶囊半径的余量
			const float SafeDistance = FMath::Max(SweepHit.Distance - CapsuleRadius, 0.f);
			FinalLocation = FromLocation + DashDirection * SafeDistance;
		}
	}

	const float ActualDistance = FVector::Dist(FromLocation, FinalLocation);

	// ---------- 3. 路径闪电特效（沿样条生成）----------
	if (ActualDistance > MinValidDistance)
	{
		SpawnSplinePathEffect(FromLocation, FinalLocation, DashDirection);
	}

	// ---------- 4. 路径上的敌人受伤 ----------
	{
		TArray<FOverlapResult> Overlaps;

		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_TeleportPath), false, OwnerChar);
		QueryParams.AddIgnoredActor(OwnerChar);

		// 沿路径按间距做多个球形检测，而不是一个大胶囊。
		// 原因：胶囊的长轴方向与实际感受不符（斜向冲刺时会感到判定歪了），
		// 而且和自然轨迹"一串球"的视觉语言保持一致。
		const float PathSpacing = FMath::Max(TeleportPathCheckSpacing, 10.f);
		const FCollisionShape PathShape = FCollisionShape::MakeSphere(TeleportPathRadius);

		// 至少有一个球落在起点，避免极短距离时漏判
		const int32 SegmentCount = FMath::Max(1, FMath::CeilToInt(ActualDistance / PathSpacing));

		// Overlap 对同一敌人会返回多条结果，多个球之间也会重复扫到同一敌人，
		// 必须统一去重，否则重复伤害 + 特效刷屏
		TSet<ACS_EnemyCharacter*> PathEnemies;

		for (int32 Index = 0; Index <= SegmentCount; ++Index)
		{
			const float AlongDist = ActualDistance * (static_cast<float>(Index) / SegmentCount);
			const FVector CheckLocation = FromLocation + DashDirection * AlongDist;

			Overlaps.Reset();

	// 同时查 Pawn 与 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams EnemyQueryTypes;
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);
			const bool bFound = World->OverlapMultiByObjectType(
				Overlaps,
				CheckLocation,
				FQuat::Identity,
				FCollisionObjectQueryParams(EnemyQueryTypes),
				PathShape,
				QueryParams);

			if (bFound)
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
					{
						PathEnemies.Add(Found);
					}
				}
			}

#if ENABLE_DRAW_DEBUG
			// 在真实检测点画球：与上面的 Overlap 用同一坐标、同一半径，
			// 所以看到的每个球就是实际生效的判定范围。
			if (bShowDebugDraw)
			{
				const FColor SphereColor = bFound ? FColor::Red : FColor(90, 90, 90);
				DrawDebugSphere(World, CheckLocation, TeleportPathRadius,
					/*Segments=*/12, SphereColor, /*bPersistentLines=*/false,
					/*LifeTime=*/2.f, /*DepthPriority=*/0, /*Thickness=*/1.f);
			}
#endif
		}

#if ENABLE_DRAW_DEBUG
		// 起止位置各标一个点，方便确认冲刺的真实起止（撞墙会被截断）
		if (bShowDebugDraw)
		{
			DrawDebugPoint(World, FromLocation, 16.f, FColor::Cyan, false, 2.f);
			DrawDebugPoint(World, FinalLocation, 16.f, FColor::Yellow, false, 2.f);

			// 连到被命中的敌人
			for (const ACS_EnemyCharacter* HitEnemy : PathEnemies)
			{
				if (HitEnemy)
				{
					DrawDebugLine(World, FromLocation, HitEnemy->GetActorLocation(),
						FColor::Orange, false, 2.f, 0, 1.5f);
				}
			}
		}
#endif

		for (ACS_EnemyCharacter* Target : PathEnemies)
		{
			if (!Target)
			{
				continue;
			}

			ApplyElementalDamage(MakeElementHit(Target, TeleportPathDamage, CSElementTags::Lightning()));
			SpawnEnemyHitEffects(Target);
		}
	}

	// ---------- 5. 玩家冲到方块位置 ----------
	// TeleportTo 位移速度等同于瞬移，但目标点已被上面的扫掠截断，
	// 所以撞墙时只会停在墙前。
	if (ActualDistance > MinValidDistance)
	{
		OwnerChar->TeleportTo(
			FinalLocation,
			OwnerChar->GetActorRotation(),
			/*bIsATest=*/false,
			/*bNoCheck=*/false);

		// 清掉残留速度，避免落地后继续滑行
		if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
		}

		// 瞬移音效放在真正位移之后：
		// 只有玩家确实被传送了才响。
		// 之前放在函数开头（bTeleportUsed 之后），走进函数就响，
		// 距离太近/被墙挡住时玩家其实没动，却会莫名响一声。
		if (TeleportSound)
		{
			UE_LOG(LogTemp, Warning, TEXT("[瞬移诊断] 播放瞬移音：%s（位移 %.0fcm）"),
				*TeleportSound->GetName(), ActualDistance);
			UGameplayStatics::PlaySound2D(this, TeleportSound, TeleportSoundVolume);
		}
	}

	return true;
}
