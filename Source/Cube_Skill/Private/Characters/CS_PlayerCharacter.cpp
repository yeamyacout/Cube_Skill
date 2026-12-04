// Fill out your copyright notice in the Description page of Project Settings.


#include "Characters/CS_PlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"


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

	HealthComponent = CreateDefaultSubobject<UCS_HealthComponent>(TEXT("HealthComponent"));

	// 元素受击效果：默认在相机前挂 Niagara 火焰。特效资产、偏移、缩放都在 BP_PlayerCharacter 里配。
	ScreenEffectComponent = CreateDefaultSubobject<UCS_ScreenEffectComponent>(TEXT("ScreenEffectComponent"));
}


void ACS_PlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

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


