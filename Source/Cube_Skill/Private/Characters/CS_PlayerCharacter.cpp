// Fill out your copyright notice in the Description page of Project Settings.


#include "Characters/CS_PlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** 这个名字看起来像"发光颜色"参数吗 */
	bool LooksLikeGlowColor(const FName& ParamName)
	{
		const FString Lower = ParamName.ToString().ToLower();
		return Lower.Contains(TEXT("glow"))
			|| Lower.Contains(TEXT("color"))
			|| Lower.Contains(TEXT("emis"))
			|| Lower.Contains(TEXT("light"));
	}

	/** 这个名字看起来像"亮度"参数吗 */
	bool LooksLikeBrightness(const FName& ParamName)
	{
		const FString Lower = ParamName.ToString().ToLower();
		return Lower.Contains(TEXT("bright"))
			|| Lower.Contains(TEXT("glow"))
			|| Lower.Contains(TEXT("intens"))
			|| Lower.Contains(TEXT("power"))
			|| Lower.Contains(TEXT("light"));
	}

	/**
	 * 收集一个网格体【所有材质槽】里暴露的参数名
	 *
	 * 这样就不需要知道发光材质在第几号槽：材料里有什么参数一目了然。
	 */
	void CollectMaterialParameterNames(UMeshComponent* MeshComp, bool bVector, TArray<FName>& OutNames)
	{
		if (!IsValid(MeshComp))
		{
			return;
		}

		const int32 NumMaterials = MeshComp->GetNumMaterials();
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			UMaterialInterface* Material = MeshComp->GetMaterial(Index);
			if (!IsValid(Material))
			{
				continue;
			}

			TArray<FMaterialParameterInfo> ParameterInfos;
			TArray<FGuid> ParameterIds;
			if (bVector)
			{
				Material->GetAllVectorParameterInfo(ParameterInfos, ParameterIds);
			}
			else
			{
				Material->GetAllScalarParameterInfo(ParameterInfos, ParameterIds);
			}

			for (const FMaterialParameterInfo& Info : ParameterInfos)
			{
				OutNames.AddUnique(Info.Name);
			}
		}
	}

	/**
	 * 把配置的参数名解析成材质里真正存在的名字
	 *
	 * 顺序：精确匹配 → 关键词模糊匹配 → 只有一个参数时直接用它。
	 * 都失败就原样返回（设置时会被静默忽略，调用方会打日志提醒）。
	 */
	FName ResolveParameterName(const TArray<FName>& Available, const FName& Preferred, bool bColorLike)
	{
		if (Available.Contains(Preferred))
		{
			return Preferred;
		}

		for (const FName& Name : Available)
		{
			if (bColorLike ? LooksLikeGlowColor(Name) : LooksLikeBrightness(Name))
			{
				return Name;
			}
		}

		if (Available.Num() == 1)
		{
			return Available[0];
		}

		return Preferred;
	}

	/** 把一组参数名拼成一行，便于看日志 */
	FString JoinParameterNames(const TArray<FName>& Names)
	{
		if (Names.Num() == 0)
		{
			return TEXT("<无>");
		}

		FString Out;
		for (const FName& Name : Names)
		{
			if (!Out.IsEmpty())
			{
				Out += TEXT(", ");
			}
			Out += Name.ToString();
		}
		return Out;
	}
}


ACS_PlayerCharacter::ACS_PlayerCharacter()
{
	// 仅在毒气渐恢时开 Tick，平时关掉。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);
	
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;
	
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	GetCharacterMovement()->JumpZVelocity = 500.0f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = 500.0f;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.0f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.0f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;
	
	FollowCamera = CreateDefaultSubobject<UCameraComponent>("FollowCamera");
	FollowCamera->SetupAttachment(GetCapsuleComponent());
	
	FollowCamera->SetRelativeLocation(FVector(0.f, 0.f, 64.f)); 
	
	FollowCamera->bUsePawnControlRotation = true; 

	// 视口里只放一颗，用来拖满血位置和大小。空血在它正下方 HealthCubeDrop 处。
	static ConstructorHelpers::FObjectFinder<UStaticMesh> HealthCubeMarkerMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	HealthCubeFull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HealthCubeFull"));
	HealthCubeFull->SetupAttachment(FollowCamera);
	HealthCubeFull->SetRelativeLocation(FVector(120.f, -55.f, 55.f));
	HealthCubeFull->SetRelativeScale3D(FVector(0.16f));
	HealthCubeFull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HealthCubeFull->SetCastShadow(false);
	if (HealthCubeMarkerMesh.Succeeded())
	{
		HealthCubeFull->SetStaticMesh(HealthCubeMarkerMesh.Object);
	}

	// 引擎自发光材质没有 Color 参数，动态材质改不了色，条会一直是白的。
	// 和方块投射物一样用 BasicShapeMaterial，它的 Color 能被动态材质改掉。
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> HealthBarMaterial(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// Finder 是函数内 static，lambda 不能捕获。先抄到普通指针上。
	UStaticMesh* BarMesh = HealthCubeMarkerMesh.Succeeded() ? HealthCubeMarkerMesh.Object : nullptr;
	UMaterialInterface* BarMaterial = HealthBarMaterial.Succeeded() ? HealthBarMaterial.Object : nullptr;
	auto SetupHealthBarMesh = [this, BarMesh, BarMaterial](UStaticMeshComponent* BarComponent, const FVector& BarLocation, const FVector& BarScale)
	{
		BarComponent->SetupAttachment(FollowCamera);
		BarComponent->SetMobility(EComponentMobility::Movable);
		BarComponent->SetRelativeLocation(BarLocation);
		BarComponent->SetRelativeScale3D(BarScale);
		BarComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BarComponent->SetCastShadow(false);
		if (BarMesh)
		{
			BarComponent->SetStaticMesh(BarMesh);
		}
		if (BarMaterial)
		{
			BarComponent->SetMaterial(0, BarMaterial);
		}
	};

	// 默认贴在方块左侧，高度等于掉血下移。蓝图里可以再拖。
	// 立方体高 100，缩放 0.8 就是 80 厘米，中心放在满血和空血的中点。
	HealthBarFill = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HealthBarFill"));
	SetupHealthBarMesh(HealthBarFill, FVector(120.f, -70.f, 15.f), FVector(0.04f, 0.04f, 0.8f));

	HealthComponent = CreateDefaultSubobject<UCS_HealthComponent>(TEXT("HealthComponent"));

	// 元素受击效果：默认在相机前挂 Niagara 火焰。特效资产、偏移、缩放都在 BP_PlayerCharacter 里配。
	ScreenEffectComponent = CreateDefaultSubobject<UCS_ScreenEffectComponent>(TEXT("ScreenEffectComponent"));
}


void ACS_PlayerCharacter::CacheHealthBarFillBase()
{
	if (bHealthBarFillCached || !IsValid(HealthBarFill))
	{
		return;
	}

	HealthBarFillBaseLocation = HealthBarFill->GetRelativeLocation();
	HealthBarFillBaseScale = HealthBarFill->GetRelativeScale3D();
	HealthBarFillBaseRotation = HealthBarFill->GetRelativeRotation().Quaternion();
	HealthBarFillMeshMinZ = -50.f;
	if (const UStaticMesh* FillMesh = HealthBarFill->GetStaticMesh())
	{
		HealthBarFillMeshMinZ = FillMesh->GetBoundingBox().Min.Z;
	}
	bHealthBarFillCached = true;
}

void ACS_PlayerCharacter::ApplyHealthBarColor(UStaticMeshComponent* BarComponent, const FLinearColor& Color) const
{
	if (!IsValid(BarComponent))
	{
		return;
	}

	// 蓝图里可能还留着上一版的自发光材质。这里强制换成带 Color 参数的材质，填充色才会生效。
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (UMaterialInstanceDynamic* Mid = BarComponent->CreateDynamicMaterialInstance(0, BaseMat))
	{
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
	}
}

void ACS_PlayerCharacter::SetHealthBarPercent(float Percent)
{
	if (!IsValid(HealthBarFill))
	{
		return;
	}

	CacheHealthBarFillBase();
	const float Clamped = FMath::Clamp(Percent, 0.f, 1.f);
	if (Clamped <= KINDA_SMALL_NUMBER)
	{
		HealthBarFill->SetHiddenInGame(true);
		return;
	}

	HealthBarFill->SetHiddenInGame(false);
	FVector Scale = HealthBarFillBaseScale;
	Scale.Z *= Clamped;

	// 枢轴在立方体中心。按比例缩短后把底面送回满血时的底面，血条才是从下往上长。
	const FVector MeshBottom(0.f, 0.f, HealthBarFillMeshMinZ);
	const FVector BaseBottom = HealthBarFillBaseLocation
		+ HealthBarFillBaseRotation.RotateVector(HealthBarFillBaseScale * MeshBottom);
	const FVector NewBottomOffset = HealthBarFillBaseRotation.RotateVector(Scale * MeshBottom);
	HealthBarFill->SetRelativeScale3D(Scale);
	HealthBarFill->SetRelativeLocation(BaseBottom - NewBottomOffset);
}

void ACS_PlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	
	// 视口里用来拖的灰方块不进游戏画面。变换留给血条上的真网格。
	if (IsValid(HealthCubeFull))
	{
		HealthCubeFull->SetHiddenInGame(true);
	}

	ApplyHealthBarColor(HealthBarFill, HealthBarFillColor);
	CacheHealthBarFillBase();
	if (HealthComponent)
	{
		SetHealthBarPercent(HealthComponent->GetHealthPercent());
	}

	// 第一人称看不到自己的头部：只藏本人视角，手臂和方块都不受影响
	ApplyFirstPersonHeadHide();

	// 翻转组件是在蓝图里 Add Component 加的，C++ 侧按类型取一次并缓存。
	// 取不到不报错：说明这个角色没有方块翻转功能。
	CubeRotation = FindComponentByClass<UCS_CubeRotationComponent>();
	if (IsValid(CubeRotation))
	{
		CubeRotation->OnOrientationChanged.AddDynamic(this, &ACS_PlayerCharacter::HandleFlipStarted);
	}
	else
	{
		// 组件不在角色身上时，控制器按 Pawn 找组件会拿不到，E/Q 会静默失效
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerCharacter] 角色上没有 UCS_CubeRotationComponent：E/Q 翻转不会生效，"
				 "请确认组件是加在这个角色蓝图里的。"));
	}

	// 显示部件优先用蓝图里指定的；没指定就自动找（见 ResolveDisplayTarget）
	ResolveDisplayTarget();
	ApplyDisplayRotation();
	DebugPrintFlip(TEXT("BeginPlay"));

	// ---------- 属性 UI ----------
	// 先把枢轴（蓝图里的 Pan）解析好，再订阅能力选中变化。
	ResolveAbilityVisualPivot();

	// 同一个组件既被翻转显示写、又被属性选择写，两者会互相覆盖：旋转表现会打架。
	if (IsValid(AbilityVisualPivot) && CubeDisplayMesh.Get() == AbilityVisualPivot.Get())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerCharacter] CubeDisplayMesh 与 AbilityVisualPivot 指向同一个组件："
				 "E/Q 翻转会覆盖属性旋转。请把属性枢轴（Pan）放到翻转显示件之外。"));
	}

	if (UCS_AbilityCollectionComponent* Collection = FindComponentByClass<UCS_AbilityCollectionComponent>())
	{
		// ---------- 跨关卡保留：先把能力恢复回来，再做视觉初始化 ----------
		// 顺序很关键：ApplyAbilityVisualSlot / RefreshAbilityGems 都直接读组件状态，
		// 先恢复才能让"刚进关卡就带着上次的能力"一次到位，
		// 不需要等下一帧再刷新（那会出现一帧的白色方块闪烁）。
		// 新档（GameInstance 里没有快照）时它会返回 false，保持三格全锁。
		Collection->RestoreAbilityStateFromGameInstance();

		// 最终试炼关：直接给满三个能力。
		// 试炼是纯挑战关卡，不该逼玩家先在前面的关卡里刷能力。
		if (bUnlockAllAbilitiesOnStart)
		{
			UnlockAllAbilities(Collection);
		}

		Collection->OnSelectionChanged.AddDynamic(this, &ACS_PlayerCharacter::HandleAbilitySelectionChanged);
		Collection->OnAbilityGranted.AddDynamic(this, &ACS_PlayerCharacter::HandleAbilityGranted);

		// 兜底：如果组件在 BeginPlay 之前就已经选中了某个能力，直接摆正。
		ApplyAbilityVisualSlot(Collection->GetSelectedSlotIndex(), /*bInstant=*/true);
	}
	else
	{
		// 没有组件时 1/2/3 走控制器里的旧数组，不会广播选中事件，属性 UI 也就不会转。
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerCharacter] 角色上没有 UCS_AbilityCollectionComponent："
				 "属性 UI 不会随 1/2/3 旋转。"));
	}

	// Gem：未解锁的先关掉，解锁的打开；发光部件也先解析好
	ResolveAbilityGems();
	ResolveAbilityGlowMesh();
	DebugPrintMaterialComponents();
	RefreshAbilityGems();

	// RefreshAbilityGems 在"没有能力组件"时会提前返回，这里单独补一次发光颜色
	RefreshAbilityVisualColors();

	if (const UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		NatureGasBaseWalkSpeed = MoveComp->MaxWalkSpeed;
	}
}

void ACS_PlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bNatureGasRecovering)
	{
		return;
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || NatureGasRecoveryDuration <= KINDA_SMALL_NUMBER)
	{
		StopNatureGasRecovery();
		if (MoveComp)
		{
			MoveComp->MaxWalkSpeed = NatureGasBaseWalkSpeed;
		}
		UpdateActorTickForNatureGas();
		return;
	}

	NatureGasRecoveryElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(NatureGasRecoveryElapsed / NatureGasRecoveryDuration, 0.f, 1.f);
	MoveComp->MaxWalkSpeed = FMath::Lerp(NatureGasRecoveryStartSpeed, NatureGasBaseWalkSpeed, Alpha);

	if (Alpha >= 1.f)
	{
		StopNatureGasRecovery();
		MoveComp->MaxWalkSpeed = NatureGasBaseWalkSpeed;
		UpdateActorTickForNatureGas();
	}
}

void ACS_PlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DisplayTimerHandle);
		World->GetTimerManager().ClearTimer(NatureRootTimerHandle);
		World->GetTimerManager().ClearTimer(AbilityTurnTimerHandle);
	}

	if (bIsNatureRooted)
	{
		ClearNatureRoot();
	}

	StopNatureGasRecovery();
	NatureGasSlowOverlapCount = 0;
	NatureGasActiveSlowRatio = 0.f;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = NatureGasBaseWalkSpeed;
	}

	Super::EndPlay(EndPlayReason);
}

bool ACS_PlayerCharacter::ApplyNatureRoot(float Duration)
{
	if (bIsNatureRooted || Duration <= 0.f)
	{
		return false;
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return false;
	}

	bIsNatureRooted = true;
	SavedMovementMode = static_cast<uint8>(MoveComp->MovementMode);
	MoveComp->StopMovementImmediately();
	MoveComp->DisableMovement();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NatureRootTimerHandle);
		// 区 Actor 也会在结束时 Clear；这里做超时兜底，防止区被异常销毁后玩家永久锁住。
		World->GetTimerManager().SetTimer(
			NatureRootTimerHandle,
			this,
			&ACS_PlayerCharacter::ClearNatureRoot,
			Duration + 0.05f,
			false);
	}

	return true;
}

void ACS_PlayerCharacter::ClearNatureRoot()
{
	if (!bIsNatureRooted)
	{
		return;
	}

	bIsNatureRooted = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NatureRootTimerHandle);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->SetMovementMode(static_cast<EMovementMode>(SavedMovementMode));
	}
}

void ACS_PlayerCharacter::ForceNatureRootHold()
{
	if (!bIsNatureRooted)
	{
		return;
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->Velocity = FVector::ZeroVector;
		if (MoveComp->MovementMode != MOVE_None)
		{
			MoveComp->DisableMovement();
		}
	}
}

void ACS_PlayerCharacter::EnterNatureGasSlow(float Ratio)
{
	StopNatureGasRecovery();

	const float ClampedRatio = FMath::Clamp(Ratio, 0.f, 1.f);
	++NatureGasSlowOverlapCount;

	// 多块毒区只保留更强减速，避免叠乘。
	if (NatureGasSlowOverlapCount == 1 || ClampedRatio > NatureGasActiveSlowRatio)
	{
		NatureGasActiveSlowRatio = ClampedRatio;
		ApplyNatureGasWalkSpeed(NatureGasActiveSlowRatio);
	}

	UpdateActorTickForNatureGas();
}

void ACS_PlayerCharacter::ExitNatureGasSlow(float RecoverySeconds)
{
	if (NatureGasSlowOverlapCount <= 0)
	{
		return;
	}

	--NatureGasSlowOverlapCount;
	if (NatureGasSlowOverlapCount > 0)
	{
		return;
	}

	NatureGasActiveSlowRatio = 0.f;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	if (RecoverySeconds <= KINDA_SMALL_NUMBER)
	{
		StopNatureGasRecovery();
		MoveComp->MaxWalkSpeed = NatureGasBaseWalkSpeed;
		UpdateActorTickForNatureGas();
		return;
	}

	bNatureGasRecovering = true;
	NatureGasRecoveryElapsed = 0.f;
	NatureGasRecoveryDuration = RecoverySeconds;
	NatureGasRecoveryStartSpeed = MoveComp->MaxWalkSpeed;
	UpdateActorTickForNatureGas();
}

void ACS_PlayerCharacter::StopNatureGasRecovery()
{
	bNatureGasRecovering = false;
	NatureGasRecoveryElapsed = 0.f;
	NatureGasRecoveryDuration = 0.f;
	NatureGasRecoveryStartSpeed = 0.f;
}

void ACS_PlayerCharacter::ApplyNatureGasWalkSpeed(float Ratio)
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// 与敌人 ApplySlowEffect 同一约定：Ratio 0.5 → 半速。
		MoveComp->MaxWalkSpeed = NatureGasBaseWalkSpeed * (1.f - FMath::Clamp(Ratio, 0.f, 1.f));
	}
}

void ACS_PlayerCharacter::UpdateActorTickForNatureGas()
{
	SetActorTickEnabled(bNatureGasRecovering);
}

void ACS_PlayerCharacter::HandleFlipStarted()
{
	// 先立刻写一次：bAnimate 关掉时这里就是最终结果，后面不会再有任何一帧
	ApplyDisplayRotation();

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 这里无脑开表：组件是先广播、后把增量放进队列的，此刻 IsAnimating() 可能还是 false。
	// 停表的判断放到回调里做，既不漏帧也不用依赖广播时机。
	World->GetTimerManager().SetTimer(
		DisplayTimerHandle,
		this,
		&ACS_PlayerCharacter::UpdateDisplayFromTimer,
		DisplayUpdateInterval,
		true);

	DebugPrintFlip(TEXT("按键"));
}

void ACS_PlayerCharacter::UpdateDisplayFromTimer()
{
	ApplyDisplayRotation();

	
	if (++FlipDebugTickCount % 5 == 0)
	{
		DebugPrintFlip(TEXT("动画中"));
	}

	// 动画播完就停表，回到"没有 Tick、也没有定时器"的状态
	if (!IsValid(CubeRotation) || !CubeRotation->IsAnimating())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(DisplayTimerHandle);
		}

		DebugPrintFlip(TEXT("结束"));
	}
}

void ACS_PlayerCharacter::ApplyDisplayRotation()
{
	if (IsValid(CubeRotation) && IsValid(CubeDisplayMesh))
	{
		CubeDisplayMesh->SetRelativeRotation(CubeRotation->GetDisplayQuat());
	}
}

void ACS_PlayerCharacter::CollectHeldCubeVisuals(USceneComponent* Component, TArray<USceneComponent*>& OutComponents) const
{
	if (!IsValid(Component) || OutComponents.Contains(Component))
	{
		return;
	}

	OutComponents.Add(Component);
	for (USceneComponent* Child : Component->GetAttachChildren())
	{
		CollectHeldCubeVisuals(Child, OutComponents);
	}
}

void ACS_PlayerCharacter::SetHeldCubeVisualSuppressed(bool bSuppressed)
{
	if (bHeldCubeVisualSuppressed == bSuppressed)
	{
		return;
	}

	// 丢出可能发生在自动查找之前（例如蓝图没填），这里再解析一次
	ResolveDisplayTarget();

	int32 AffectedCount = 0;

	if (bSuppressed)
	{
		if (IsValid(CubeRotation))
		{
			// 只拒绝新的 E/Q。已经入队的那次翻转是丢出前按下去的，让它播完，
			// 收回来看到的就是丢出时已经决定的那一面，不会和数据层错位。
			CubeRotation->SetFlipEnabled(false);
		}

		HeldCubeHiddenStates.Reset();
		if (IsValid(CubeDisplayMesh))
		{
			// Cube 自己的 StaticMesh 是空的，看得见的立方体和发光挂在子组件上。
			// 父组件的隐藏标记不会自动作用到子组件，必须逐个写。
			// 先记下每个组件自己的标记：未解锁宝石本来就是藏着的，收回时不能被打开。
			TArray<USceneComponent*> Visuals;
			CollectHeldCubeVisuals(CubeDisplayMesh, Visuals);
			HeldCubeHiddenStates.Reserve(Visuals.Num());
			for (USceneComponent* Visual : Visuals)
			{
				FCSHeldCubeHiddenState& State = HeldCubeHiddenStates.AddDefaulted_GetRef();
				State.Component = Visual;
				State.bWasHiddenInGame = Visual->bHiddenInGame;
				Visual->SetHiddenInGame(true, /*bPropagateToChildren=*/false);
			}
			AffectedCount = HeldCubeHiddenStates.Num();
		}
	}
	else
	{
		AffectedCount = HeldCubeHiddenStates.Num();
		for (const FCSHeldCubeHiddenState& State : HeldCubeHiddenStates)
		{
			if (USceneComponent* Visual = State.Component.Get())
			{
				Visual->SetHiddenInGame(State.bWasHiddenInGame, /*bPropagateToChildren=*/false);
			}
		}
		HeldCubeHiddenStates.Reset();

		if (IsValid(CubeDisplayMesh))
		{
			ApplyDisplayRotation();
		}

		if (IsValid(CubeRotation))
		{
			CubeRotation->SetFlipEnabled(true);
		}
	}

	bHeldCubeVisualSuppressed = bSuppressed;

	UE_LOG(LogTemp, Log, TEXT("[方块显示] %s 手上展示网格 %s（共 %d 个组件）"),
		bSuppressed ? TEXT("隐藏") : TEXT("恢复"),
		IsValid(CubeDisplayMesh) ? *CubeDisplayMesh->GetName() : TEXT("<未找到>"),
		AffectedCount);
}


void ACS_PlayerCharacter::DebugPrintFlip(const TCHAR* Where)
{
	if (!bDebugFlipDisplay || !GEngine)
	{
		return;
	}

	const FQuat Target = IsValid(CubeRotation) ? CubeRotation->GetDisplayQuat() : FQuat::Identity;
	const bool bHasMesh = IsValid(CubeDisplayMesh);
	const FQuat Actual = bHasMesh ? CubeDisplayMesh->GetRelativeRotation().Quaternion() : FQuat::Identity;

	// 目标与实际差多少度：0 说明已经写到位，问题在别处覆盖了相对旋转
	const float Diff = bHasMesh ? FMath::RadiansToDegrees(Actual.AngularDistance(Target)) : -1.f;
	const FRotator TargetRot = Target.Rotator();
	const FRotator ActualRot = Actual.Rotator();

	// 固定 key：屏幕上只保留最新一条，不会刷屏
	GEngine->AddOnScreenDebugMessage(0x5157, 5.f, FColor::Orange, FString::Printf(
		TEXT("[FlipDisplay|%s] Mesh=%s Anim=%d 组件Tick=%d\n  目标 P%.0f Y%.0f R%.0f / 实际 P%.0f Y%.0f R%.0f / 差 %.1f"),
		Where,
		bHasMesh ? *CubeDisplayMesh->GetName() : TEXT("<null>"),
		(IsValid(CubeRotation) && CubeRotation->IsAnimating()) ? 1 : 0,
		IsValid(CubeRotation) ? (CubeRotation->IsComponentTickEnabled() ? 1 : 0) : -1,
		TargetRot.Pitch, TargetRot.Yaw, TargetRot.Roll,
		ActualRot.Pitch, ActualRot.Yaw, ActualRot.Roll,
		Diff));
}

void ACS_PlayerCharacter::ResolveDisplayTarget()
{
	if (IsValid(CubeDisplayMesh))
	{
		return;
	}

	// 退路 1：带 CubeDisplay 标签的场景组件
	TArray<USceneComponent*> SceneComponents;
	GetComponents<USceneComponent>(SceneComponents);
	for (USceneComponent* Component : SceneComponents)
	{
		if (Component && Component->ComponentHasTag(TEXT("CubeDisplay")))
		{
			CubeDisplayMesh = Component;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 朝向写入带标签组件：%s"), *Component->GetName());
			return;
		}
	}

	// 退路 2：角色上恰好只有一个 StaticMesh 时直接用它
	TArray<UStaticMeshComponent*> MeshComponents;
	GetComponents<UStaticMeshComponent>(MeshComponents);
	if (MeshComponents.Num() == 1)
	{
		CubeDisplayMesh = MeshComponents[0];
		UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 朝向写入唯一网格：%s"), *MeshComponents[0]->GetName());
		return;
	}

	// 到这里说明没配上，且自动找也不唯一——直接说清楚，免得又变成"没反应"
	UE_LOG(LogTemp, Warning,
		TEXT("[CS_PlayerCharacter] 找不到显示朝向的部件：请在蓝图里指定 CubeDisplayMesh，"
			 "或给目标组件加 Tag \"CubeDisplay\"。"));
}


// ==================== 第一人称显示 ====================

namespace
{
	/**
	 * 骨骼名里是否含这个关键字
	 *
	 * 必须卡在词首（名字开头，或前一个字符不是字母）：
	 * 之前直接用 Contains("ear")，结果把 LeftForeArm 也匹配上了，小臂被一起藏掉。
	 */
	bool BoneNameHasKeyword(const FString& LowerBoneName, const TCHAR* Keyword)
	{
		const int32 KeywordLen = FCString::Strlen(Keyword);
		int32 Pos = LowerBoneName.Find(Keyword, ESearchCase::IgnoreCase, ESearchDir::FromStart);
		while (Pos != INDEX_NONE)
		{
			if (Pos == 0 || !FChar::IsAlpha(LowerBoneName[Pos - 1]))
			{
				return true;
			}
			Pos = LowerBoneName.Find(Keyword, ESearchCase::IgnoreCase, ESearchDir::FromStart, Pos + KeywordLen);
		}
		return false;
	}
}

void ACS_PlayerCharacter::ApplyFirstPersonHeadHide()
{
	if (!bHideOwnHeadInFirstPerson || !IsLocallyControlled())
	{
		return;
	}

	// 身体可能挂在 GetMesh() 上，也可能是蓝图里另加的骨骼网格组件，所以全都过一遍
	TArray<USkeletalMeshComponent*> MeshComps;
	GetComponents<USkeletalMeshComponent>(MeshComps);

	// 为什么只自动匹配到头 / 颈这一层：
	// UE 的隐藏骨骼是把骨骼缩放写成 0，子骨骼会跟着塌掉，
	// 填 spine 这类父骨骼会把两条手臂一起藏没，所以要保留手臂就只能藏到这里。
	static const TCHAR* const HeadBoneKeywords[] = {
		TEXT("head"), TEXT("neck"), TEXT("hair"), TEXT("eye"), TEXT("jaw"),
		TEXT("face"), TEXT("visor"), TEXT("helmet"), TEXT("beard"), TEXT("teeth"), TEXT("tongue")
	};

	int32 HiddenBoneCount = 0;
	TArray<FString> HiddenBoneNames;
	FString MeshSummary;
	USkeletalMeshComponent* FirstMeshWithAsset = nullptr;

	for (USkeletalMeshComponent* MeshComp : MeshComps)
	{
		if (!IsValid(MeshComp))
		{
			continue;
		}

		const USkeletalMesh* MeshAsset = MeshComp->GetSkeletalMeshAsset();
		MeshSummary += FString::Printf(TEXT("%s(%s) "),
			*MeshComp->GetName(),
			MeshAsset ? *MeshAsset->GetName() : TEXT("未挂网格"));

		if (!MeshAsset)
		{
			continue;
		}

		if (!FirstMeshWithAsset)
		{
			FirstMeshWithAsset = MeshComp;
		}

		// 蓝图里指定了骨骼就只藏这些，不再自动猜
		TArray<FName> BonesToHide = FirstPersonHiddenBones;

		if (BonesToHide.Num() == 0)
		{
			TArray<FName> AllBones;
			MeshComp->GetBoneNames(AllBones);

			for (const FName& Bone : AllBones)
			{
				const FString LowerName = Bone.ToString().ToLower();
				for (const TCHAR* Keyword : HeadBoneKeywords)
				{
					if (BoneNameHasKeyword(LowerName, Keyword))
					{
						BonesToHide.AddUnique(Bone);
						break;
					}
				}
			}
		}

		for (const FName& Bone : BonesToHide)
		{
			// 骨骼不存在时引擎内部会忽略，这里照样记下来，方便看出是不是名字填错了
			MeshComp->HideBoneByName(Bone, EPhysBodyOp::PBO_None);
			++HiddenBoneCount;
			HiddenBoneNames.AddUnique(Bone.ToString());
		}
	}

	if (HiddenBoneCount > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[第一人称] 已隐藏 %d 根头部骨骼：%s"),
			HiddenBoneCount, *FString::Join(HiddenBoneNames, TEXT(", ")));
		return;
	}

	// 一根都没匹配到：要么没挂骨骼网格，要么骨骼命名不带这些关键字
	UE_LOG(LogTemp, Warning,
		TEXT("[第一人称] 没有匹配到头 / 颈骨骼，未做隐藏。角色上的骨骼网格：%s"
			 "（可以在 FirstPersonHiddenBones 里手填骨骼名）"),
		MeshSummary.IsEmpty() ? TEXT("<无>") : *MeshSummary);

	if (bHideWholeMeshIfNoBoneMatched && FirstMeshWithAsset)
	{
		// Owner No See：只对本人不可见，影子和别人的视角都保留
		FirstMeshWithAsset->SetOwnerNoSee(true);
		UE_LOG(LogTemp, Log, TEXT("[第一人称] 没匹配到骨骼，改为 %s 整只网格对本人隐藏"),
			*FirstMeshWithAsset->GetName());
	}
}


// ==================== 属性 UI 旋转 ====================

void ACS_PlayerCharacter::ResolveAbilityVisualPivot()
{
	if (IsValid(AbilityVisualPivot))
	{
		return;
	}

	TArray<USceneComponent*> SceneComponents;
	GetComponents<USceneComponent>(SceneComponents);

	// 退路 1：带 AbilityVisual 标签的场景组件
	for (USceneComponent* Component : SceneComponents)
	{
		if (Component && Component->ComponentHasTag(TEXT("AbilityVisual")))
		{
			AbilityVisualPivot = Component;
			break;
		}
	}

	// 退路 2：蓝图里那个叫 Pan 的枢轴
	if (!IsValid(AbilityVisualPivot))
	{
		for (USceneComponent* Component : SceneComponents)
		{
			if (Component && Component->GetName().Equals(TEXT("Pan"), ESearchCase::IgnoreCase))
			{
				AbilityVisualPivot = Component;
				break;
			}
		}
	}

	if (!IsValid(AbilityVisualPivot))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerCharacter] 找不到属性 UI 枢轴：请在蓝图里指定 AbilityVisualPivot，"
				 "或给目标组件加 Tag \"AbilityVisual\"。"));
		return;
	}

	// 记住蓝图里摆好的姿态：之后只在这个基准的 Yaw 上叠加角度
	AbilityVisualBaseRotation = AbilityVisualPivot->GetRelativeRotation();
	AbilityVisualCurrentYaw = 0.f;

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 属性 UI 枢轴：%s"), *AbilityVisualPivot->GetName());
}


void ACS_PlayerCharacter::UnlockAllAbilities(UCS_AbilityCollectionComponent* Collection)
{
	if (!IsValid(Collection))
	{
		return;
	}

	// 三个能力都按内置默认定义生成（火 / 雷 / 自然），
	// 用组件的 Outer 持有，避免临时对象被 GC。
	for (int32 Number = 1; Number <= 3; ++Number)
	{
		UCS_CubeAbilityDataAsset* Ability = UCS_CubeAbilityDataAsset::CreateDefaultAbility(Collection, Number);
		if (IsValid(Ability))
		{
			Collection->GrantAbilityByNumber(Number, Ability);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 试炼关开局：已解锁全部能力"));
}


void ACS_PlayerCharacter::ApplyAbilityVisualSlot(int32 SlotIndex, bool bInstant)
{
	ResolveAbilityVisualPivot();
	if (!IsValid(AbilityVisualPivot))
	{
		return;
	}

	// 基础白方块没有属性面：保持当前朝向不动，避免按 T 时方块乱转
	if (SlotIndex < 0)
	{
		return;
	}

	if (!AbilitySlotYaws.IsValidIndex(SlotIndex))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerCharacter] AbilitySlotYaws 只有 %d 项，缺少槽位 %d 的角度。"),
			AbilitySlotYaws.Num(), SlotIndex);
		return;
	}

	StartAbilityTurn(AbilitySlotYaws[SlotIndex], bInstant);
}


void ACS_PlayerCharacter::HandleAbilitySelectionChanged(int32 SlotIndex, UCS_CubeAbilityDataAsset* /*Ability*/)
{
	// 解锁状态也可能在这一刻变化（例如按 L 重置后广播 -1），顺手把 Gem 刷一遍
	RefreshAbilityGems();

	// 不走 bInstant：切换能力要转过去，观感上才知道"换了"
	ApplyAbilityVisualSlot(SlotIndex, /*bInstant=*/false);
}


void ACS_PlayerCharacter::StartAbilityTurn(float TargetYaw, bool bInstant)
{
	// 从"当前实际角度"起步，所以转向途中再切能力也不会跳一下
	AbilityTurnStartYaw = AbilityVisualCurrentYaw;

	// 走最短路径：把差值折算到 [-180, 180]。
	// 直接拿 -240° 当目标的话，从 0° 过去会反向绕大半圈，观感就是"绕远路"。
	AbilityTurnTargetYaw = AbilityTurnStartYaw + FRotator::NormalizeAxis(TargetYaw - AbilityTurnStartYaw);
	AbilityTurnElapsed = 0.f;

	UWorld* World = GetWorld();

	// 瞬间到位的情况：bInstant、时长为 0、或本来就在目标角度
	if (bInstant || AbilityTurnDuration <= KINDA_SMALL_NUMBER
		|| FMath::IsNearlyEqual(AbilityTurnStartYaw, AbilityTurnTargetYaw))
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(AbilityTurnTimerHandle);
		}

		AbilityVisualCurrentYaw = AbilityTurnTargetYaw;
		CommitAbilityVisualYaw(AbilityVisualCurrentYaw);
		return;
	}

	if (World)
	{
		// 与翻转显示同一套做法：固定间隔推进、到位即停表。
		// 重复调用会重置计时，正好实现"连按切换"的连续转向。
		World->GetTimerManager().SetTimer(
			AbilityTurnTimerHandle,
			this,
			&ACS_PlayerCharacter::StepAbilityTurn,
			DisplayUpdateInterval,
			true);
	}
}


void ACS_PlayerCharacter::StepAbilityTurn()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AbilityTurnElapsed += DisplayUpdateInterval;

	const float Alpha = (AbilityTurnDuration > KINDA_SMALL_NUMBER)
		? FMath::Clamp(AbilityTurnElapsed / AbilityTurnDuration, 0.f, 1.f)
		: 1.f;

	AbilityVisualCurrentYaw = FMath::Lerp(AbilityTurnStartYaw, AbilityTurnTargetYaw, QuinticCurve(Alpha));
	CommitAbilityVisualYaw(AbilityVisualCurrentYaw);

	if (Alpha >= 1.f)
	{
		World->GetTimerManager().ClearTimer(AbilityTurnTimerHandle);
	}
}


void ACS_PlayerCharacter::CommitAbilityVisualYaw(float YawOffset)
{
	if (!IsValid(AbilityVisualPivot))
	{
		return;
	}

	// 绕 Pan【自己的本地 Z 轴】转：本地空间旋转要右乘在基准姿态上。
	// 用 FRotator 加 Yaw 是绕父级 Z 轴，Pan 一旦有俯仰/横滚就会转歪。
	const FQuat LocalSpin(FVector::UpVector, FMath::DegreesToRadians(YawOffset));
	const FQuat NewQuat = AbilityVisualBaseRotation.Quaternion() * LocalSpin;

	// 只写旋转，位置保持蓝图里摆好的值
	AbilityVisualPivot->SetRelativeRotation(NewQuat);
}


float ACS_PlayerCharacter::QuinticCurve(float U)
{
	// 与 CS_CubeRotationComponent 的同名曲线逐字一致，两处动画观感统一
	const float Clamped = FMath::Clamp(U, 0.f, 1.f);
	const float U2 = Clamped * Clamped;
	return U2 * Clamped * (Clamped * (6.f * Clamped - 15.f) + 10.f);
}


// ==================== Gem 显隐（未解锁隐藏） ====================

void ACS_PlayerCharacter::ResolveAbilityGems()
{
	// 数组固定三格，索引即槽位；蓝图里手动拖过的不再覆盖
	if (AbilitySlotGems.Num() != 3)
	{
		AbilitySlotGems.SetNum(3);
	}

	// 与 BP_PlayerCharacter 里的组件命名对应：火 / 雷 / 自然
	static const TCHAR* const DefaultGemNames[3] =
	{
		TEXT("FireGem"),
		TEXT("ThunderGem"),
		TEXT("NatureGem")
	};

	TArray<USceneComponent*> SceneComponents;
	GetComponents<USceneComponent>(SceneComponents);

	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (IsValid(AbilitySlotGems[Index].Get()))
		{
			continue;
		}

		for (USceneComponent* Component : SceneComponents)
		{
			// 局部变量不能叫 Mesh：ACharacter 有同名成员，会触发 C4458（当错误处理）
			UMeshComponent* MeshComp = Cast<UMeshComponent>(Component);
			if (MeshComp && MeshComp->GetName().Equals(DefaultGemNames[Index], ESearchCase::IgnoreCase))
			{
				AbilitySlotGems[Index] = MeshComp;
				break;
			}
		}

		if (!IsValid(AbilitySlotGems[Index].Get()))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[CS_PlayerCharacter] 槽位 %d 没有 Gem 组件：请在 AbilitySlotGems 里指定，"
					 "或把组件命名为 %s。"),
				Index, DefaultGemNames[Index]);
		}
	}
}


void ACS_PlayerCharacter::RefreshAbilityGems()
{
	const UCS_AbilityCollectionComponent* Collection = FindComponentByClass<UCS_AbilityCollectionComponent>();

	// 没有能力组件就不知道解锁状态：保持蓝图里摆的原样，不擅自全关
	if (!Collection)
	{
		return;
	}

	for (int32 Index = 0; Index < AbilitySlotGems.Num(); ++Index)
	{
		UMeshComponent* Gem = AbilitySlotGems[Index].Get();
		if (!IsValid(Gem))
		{
			continue;
		}

		// 只改可见性，不碰碰撞和 Tick：Gem 是纯展示件。
		// 同时改 SetHiddenInGame：如果蓝图里把 Gem 勾过 "Hidden in Game"，
		// 单靠 SetVisibility 是显示不出来的。
		Gem->SetVisibility(Collection->IsSlotUnlocked(Index), /*bPropagateToChildren=*/true);
		Gem->SetHiddenInGame(!Collection->IsSlotUnlocked(Index), /*bPropagateToChildren=*/true);
	}

	// 可见性定了，再把亮度按"选中 / 已解锁 / 未解锁"刷一遍
	RefreshAbilityVisualColors();

	// 选中变化 / 解锁 / 重置 / 读档恢复最终都会走到这里，
	// 所以特效开关只挂这一个调用点就能覆盖全部路径。
	RefreshAbilityGemFX();
}


void ACS_PlayerCharacter::ResolveAbilityGlowMesh()
{
	if (IsValid(AbilityGlowMesh))
	{
		return;
	}

	TArray<UMeshComponent*> Meshes;
	GetComponents<UMeshComponent>(Meshes);

	// 退路 1：带 AbilityGlow 标签的网格体
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (MeshComp && MeshComp->ComponentHasTag(TEXT("AbilityGlow")))
		{
			AbilityGlowMesh = MeshComp;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 发光网格体（按 Tag）：%s"), *MeshComp->GetName());
			return;
		}
	}

	// 退路 2：材质里真的暴露了 GlowColor 的网格体
	// 这是最可靠的判据——本项目的发光件是"立方体_002"，名字毫无规律，
	// 但它是唯一带 M_CubeLight / GlowColor 的组件。
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (!MeshComp)
		{
			continue;
		}

		TArray<FName> VectorParams;
		CollectMaterialParameterNames(MeshComp, /*bVector=*/true, VectorParams);
		if (VectorParams.Contains(GlowColorParam))
		{
			AbilityGlowMesh = MeshComp;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 发光网格体（按参数 %s）：%s"),
				*GlowColorParam.ToString(), *MeshComp->GetName());
			return;
		}
	}

	// 退路 3：名字叫 Cube 的方块本体
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (MeshComp && MeshComp->GetName().Equals(TEXT("Cube"), ESearchCase::IgnoreCase))
		{
			AbilityGlowMesh = MeshComp;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 发光网格体（名字 Cube）：%s"), *MeshComp->GetName());
			return;
		}
	}

	// 退路 4：名字里带 LightCube / Light / Glow
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (!MeshComp)
		{
			continue;
		}

		const FString Name = MeshComp->GetName().ToLower();
		if (Name.Contains(TEXT("lightcube")) || Name.Contains(TEXT("light")) || Name.Contains(TEXT("glow")))
		{
			AbilityGlowMesh = MeshComp;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 发光网格体（按名字关键字）：%s"), *MeshComp->GetName());
			return;
		}
	}

	// 退路 5：材质里有一个"像发光颜色"的向量参数
	// 排除骨骼网格，否则角色身体材质的 DiffuseColor / EmissiveColor 会被误选中
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (!MeshComp || MeshComp->IsA<USkeletalMeshComponent>())
		{
			continue;
		}

		TArray<FName> VectorParams;
		CollectMaterialParameterNames(MeshComp, /*bVector=*/true, VectorParams);
		for (const FName& ParamName : VectorParams)
		{
			if (LooksLikeGlowColor(ParamName))
			{
				AbilityGlowMesh = MeshComp;
				UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] 发光网格体（按参数关键字 %s）：%s"),
					*ParamName.ToString(), *MeshComp->GetName());
				return;
			}
		}
	}

	// 到这里说明没找到：把候选名字打出来，省得再去猜
	FString CandidateNames;
	for (UMeshComponent* MeshComp : Meshes)
	{
		if (IsValid(MeshComp))
		{
			CandidateNames += MeshComp->GetName() + TEXT(" ");
		}
	}

	UE_LOG(LogTemp, Warning,
		TEXT("[CS_PlayerCharacter] 找不到发光网格体（可在蓝图里指定 AbilityGlowMesh）。候选网格体：%s"),
		*CandidateNames);
}


void ACS_PlayerCharacter::RefreshAbilityVisualColors()
{
	const UCS_AbilityCollectionComponent* Collection = FindComponentByClass<UCS_AbilityCollectionComponent>();
	const int32 SelectedIndex = Collection ? Collection->GetSelectedSlotIndex() : -1;
	const UCS_CubeAbilityDataAsset* SelectedAbility = Collection ? Collection->GetSelectedAbility() : nullptr;

	// ---------- 1. 方块发光颜色：跟随当前选中的能力 ----------
	// 对网格体的所有材质槽写参数，材质里没有这个参数的槽会被自动忽略，
	// 所以不需要知道发光材质挂在第几号槽。
	if (IsValid(AbilityGlowMesh))
	{
		TArray<FName> VectorParams;
		CollectMaterialParameterNames(AbilityGlowMesh, /*bVector=*/true, VectorParams);

		// 配置的名字对不上时，自动挑一个像"颜色"的参数，避免零反馈
		const FName ResolvedParam = ResolveParameterName(VectorParams, GlowColorParam, /*bColorLike=*/true);
		const FLinearColor GlowColor = IsValid(SelectedAbility) ? SelectedAbility->Color : DefaultGlowColor;

		AbilityGlowMesh->SetColorParameterValueOnMaterials(ResolvedParam, GlowColor);

		UE_LOG(LogTemp, Log,
			TEXT("[CS_PlayerCharacter] 发光 Mesh=%s 实际参数=%s 配置=%s 候选=%d 颜色=(%.2f, %.2f, %.2f) 能力=%s"),
			*AbilityGlowMesh->GetName(), *ResolvedParam.ToString(), *GlowColorParam.ToString(),
			VectorParams.Num(), GlowColor.R, GlowColor.G, GlowColor.B, *GetNameSafe(SelectedAbility));

		if (VectorParams.Num() == 0)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[CS_PlayerCharacter] %s 的材质里没有任何向量参数：发光部件指错了，"
					 "或者材质参数没有暴露（Expose）。"),
				*AbilityGlowMesh->GetName());
		}
	}

	// ---------- 2. Gem 亮度：选中最亮、已解锁次之、未解锁给 0 ----------
	if (!Collection)
	{
		return;
	}

	for (int32 Index = 0; Index < AbilitySlotGems.Num(); ++Index)
	{
		UMeshComponent* Gem = AbilitySlotGems[Index].Get();
		if (!IsValid(Gem))
		{
			continue;
		}

		float Brightness = GemLockedBrightness;
		if (Collection->IsSlotUnlocked(Index))
		{
			Brightness = (SelectedIndex == Index) ? GemSelectedBrightness : GemUnlockedBrightness;
		}

		TArray<FName> ScalarParams;
		CollectMaterialParameterNames(Gem, /*bVector=*/false, ScalarParams);
		const FName ResolvedParam = ResolveParameterName(ScalarParams, GemBrightnessParam, /*bColorLike=*/false);

		Gem->SetScalarParameterValueOnMaterials(ResolvedParam, Brightness);

		// 只有在走了模糊匹配时才说一声，避免每次切换刷一屏
		if (ResolvedParam != GemBrightnessParam)
		{
			UE_LOG(LogTemp, Log,
				TEXT("[CS_PlayerCharacter] %s 亮度参数=%s（配置=%s 没找到，已自动匹配）"),
				*Gem->GetName(), *ResolvedParam.ToString(), *GemBrightnessParam.ToString());
		}
	}
}


// ==================== 宝石粒子特效开关（只有选中那颗才播） ====================

void ACS_PlayerCharacter::ResolveAbilityGemFXComps()
{
	if (AbilitySlotGemFXComps.Num() != 3)
	{
		AbilitySlotGemFXComps.SetNum(3);
	}

	// 开关只由代码控制：先把自动激活关掉。
	// 否则组件会在注册时自己播起来，而 BeginPlay 比首次 Tick 早，
	// 这时 Deactivate 未必拦得住，就出现"还没获得能力却有粒子"。
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (UNiagaraComponent* FXComp = AbilitySlotGemFXComps[Index].Get())
		{
			FXComp->SetAutoActivate(false);
		}
	}

	// 三格都填好了就不用扫
	bool bNeedScan = false;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (!IsValid(AbilitySlotGemFXComps[Index]))
		{
			bNeedScan = true;
			break;
		}
	}

	if (!bNeedScan)
	{
		return;
	}

	// 三颗宝石的名字：优先用解析出来的，取不到就用默认名
	static const TCHAR* const DefaultGemNames[3] =
	{
		TEXT("FireGem"),
		TEXT("ThunderGem"),
		TEXT("NatureGem")
	};

	// 只有默认名还不够：蓝图里复制出来的组件会带 "1" 之类的后缀，
	// 所以再补一组关键词（Fire / Thunder / Nature）兜底。
	static const TCHAR* const AbilityKeywords[3] =
	{
		TEXT("Fire"),
		TEXT("Thunder"),
		TEXT("Nature")
	};

	TArray<FString> SlotNames;
	SlotNames.SetNum(3);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const UMeshComponent* Gem = AbilitySlotGems.IsValidIndex(Index) ? AbilitySlotGems[Index].Get() : nullptr;
		SlotNames[Index] = IsValid(Gem) ? Gem->GetName() : FString(DefaultGemNames[Index]);
	}

	// 「自己 + 所有祖先」拼成一条名字链：特效不一定直接挂在宝石下面，
	// 中间可能夹着 Pivot，也可能挂在子 Actor 上。
	auto BuildNameChain = [](const USceneComponent* InComp)
	{
		FString Chain;
		for (const USceneComponent* It = InComp; It; It = It->GetAttachParent())
		{
			Chain += It->GetName();
			Chain += TEXT("|");
		}
		return Chain;
	};

	// 候选：角色自身 + 挂着的子 Actor 上的 Niagara 组件
	TArray<UNiagaraComponent*> NiagaraComps;
	GetComponents<UNiagaraComponent>(NiagaraComps);

	TArray<AActor*> ChildActors;
	GetAttachedActors(ChildActors, /*bResetArray=*/true);
	for (AActor* ChildActor : ChildActors)
	{
		if (IsValid(ChildActor))
		{
			ChildActor->GetComponents<UNiagaraComponent>(NiagaraComps);
		}
	}

	for (UNiagaraComponent* FXComp : NiagaraComps)
	{
		if (!IsValid(FXComp))
		{
			continue;
		}

		// 已经归到某一格的组件别再被抢走
		bool bAlreadyOwned = false;
		for (const TObjectPtr<UNiagaraComponent>& Owned : AbilitySlotGemFXComps)
		{
			if (Owned.Get() == FXComp)
			{
				bAlreadyOwned = true;
				break;
			}
		}
		if (bAlreadyOwned)
		{
			continue;
		}

		const FString NameChain = BuildNameChain(FXComp);

		// 受击镜头特效也叫 Niagara（CS_CameraFX_*），别误伤
		if (NameChain.Contains(TEXT("CameraFX"), ESearchCase::IgnoreCase))
		{
			continue;
		}

		// 按名字链找归属：宝石名 → 默认名 → 关键词，命中就归到第一个空位
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (IsValid(AbilitySlotGemFXComps[Index]))
			{
				continue;
			}

			const bool bMatched =
				NameChain.Contains(SlotNames[Index], ESearchCase::IgnoreCase)
				|| NameChain.Contains(FString(DefaultGemNames[Index]), ESearchCase::IgnoreCase)
				|| (NameChain.Contains(TEXT("Gem"), ESearchCase::IgnoreCase)
					&& NameChain.Contains(FString(AbilityKeywords[Index]), ESearchCase::IgnoreCase));

			if (bMatched)
			{
				AbilitySlotGemFXComps[Index] = FXComp;
				FXComp->SetAutoActivate(false);
				break;
			}
		}
	}
}


void ACS_PlayerCharacter::RefreshAbilityGemFX()
{
	const UCS_AbilityCollectionComponent* Collection = FindComponentByClass<UCS_AbilityCollectionComponent>();

	// 没有能力组件就不知道选中态：保持原样，不擅自开关
	if (!Collection)
	{
		return;
	}

	ResolveAbilityGemFXComps();

	// 一次性诊断：确认三格都映射到了组件。排查完可以删掉这一段。
	static bool bLoggedGemFXMapping = false;
	if (!bLoggedGemFXMapping)
	{
		bLoggedGemFXMapping = true;

		TArray<UNiagaraComponent*> AllNiagara;
		GetComponents<UNiagaraComponent>(AllNiagara);

		UE_LOG(LogTemp, Warning, TEXT("[GemFX] 角色上 Niagara 组件 %d 个"), AllNiagara.Num());
		for (UNiagaraComponent* FXComp : AllNiagara)
		{
			if (IsValid(FXComp))
			{
				UE_LOG(LogTemp, Warning, TEXT("[GemFX]   %s ← 父级 %s"),
					*FXComp->GetName(), *GetNameSafe(FXComp->GetAttachParent()));
			}
		}

		TArray<UParticleSystemComponent*> AllCascade;
		GetComponents<UParticleSystemComponent>(AllCascade);
		UE_LOG(LogTemp, Warning, TEXT("[GemFX] 角色上 Cascade 组件 %d 个（若这里有、上面却是 0，说明挂的不是 Niagara）"),
			AllCascade.Num());

		UE_LOG(LogTemp, Warning, TEXT("[GemFX] 映射 0=%s 1=%s 2=%s"),
			*GetNameSafe(AbilitySlotGemFXComps[0].Get()),
			*GetNameSafe(AbilitySlotGemFXComps[1].Get()),
			*GetNameSafe(AbilitySlotGemFXComps[2].Get()));
	}

	const int32 SelectedIndex = Collection->GetSelectedSlotIndex();

	for (int32 Index = 0; Index < 3; ++Index)
	{
		UNiagaraComponent* FXComp = AbilitySlotGemFXComps.IsValidIndex(Index)
			? AbilitySlotGemFXComps[Index].Get()
			: nullptr;
		if (!IsValid(FXComp))
		{
			continue;
		}

		// 只开当前选中那一颗；选中态是 -1（基础白方块）时三颗全关
		const bool bShouldPlay = Collection->IsSlotUnlocked(Index) && SelectedIndex == Index;

		if (bShouldPlay)
		{
			// 无条件重播，不再用 IsActive() 当条件：
			// 组件可能正处在"被停过但还没真正停下"的中间态，
			// 这时 IsActive() 说 false/true 都可能，判断反而会漏掉激活。
			// 本函数只在切换 / 解锁 / 恢复时调用，不是每帧，重置的代价可以忽略。
			FXComp->Activate(/*bReset=*/ true);
		}
		else
		{
			// 无条件停，理由同上：只停"看起来在播"的组件会漏掉自动激活的那些
			FXComp->Deactivate();
		}
	}
}


void ACS_PlayerCharacter::HandleAbilityGranted(UCS_CubeAbilityDataAsset* /*Ability*/)
{
	// 只有 3 颗 Gem，全量刷一遍比按槽位算更省事，也不会有遗漏
	RefreshAbilityGems();
}


void ACS_PlayerCharacter::DebugPrintMaterialComponents()
{
	TArray<UMeshComponent*> Meshes;
	GetComponents<UMeshComponent>(Meshes);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerCharacter] ===== 网格体材质清单（%d 个） ====="), Meshes.Num());

	for (UMeshComponent* MeshComp : Meshes)
	{
		if (!IsValid(MeshComp))
		{
			continue;
		}

		// 材质槽：下标 + 材质资产名，方便看出发光材质是哪一个
		FString SlotList;
		const int32 NumMaterials = MeshComp->GetNumMaterials();
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			if (!SlotList.IsEmpty())
			{
				SlotList += TEXT(" ");
			}
			SlotList += FString::Printf(TEXT("[%d]%s"), Index, *GetNameSafe(MeshComp->GetMaterial(Index)));
		}

		TArray<FName> VectorNames;
		TArray<FName> ScalarNames;
		CollectMaterialParameterNames(MeshComp, /*bVector=*/true, VectorNames);
		CollectMaterialParameterNames(MeshComp, /*bVector=*/false, ScalarNames);

		UE_LOG(LogTemp, Log, TEXT("  组件 %s | 材质 %s | 向量参数: %s | 标量参数: %s"),
			*MeshComp->GetName(), *SlotList,
			*JoinParameterNames(VectorNames), *JoinParameterNames(ScalarNames));
	}
}


