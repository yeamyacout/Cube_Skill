// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_FireSprayTrap.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

namespace CSFireSprayTrapLocals
{
	/** 默认喷射特效：Flamethrower 资源包里的持续型喷射火焰 */
	const TCHAR* const DefaultSprayFXPath =
		TEXT("/Game/___FlameThrowerDragonBreath/NS/NS_Sprayer_Flame.NS_Sprayer_Flame");
}

ACS_FireSprayTrap::ACS_FireSprayTrap()
{
	// 需要每帧推进喷射计时与伤害节奏
	PrimaryActorTick.bCanEverTick = true;

	// 球体作为根：摆位置时拖它
	SphereComp = CreateDefaultSubobject<USphereComponent>(TEXT("SphereComp"));
	SetRootComponent(SphereComp);
	SphereComp->InitSphereRadius(60.f);
	SphereComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 球体外观
	SphereMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SphereMesh"));
	SphereMesh->SetupAttachment(SphereComp);
	SphereMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshAsset(
		TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMeshAsset.Succeeded())
	{
		SphereMesh->SetStaticMesh(SphereMeshAsset.Object);
	}

	// 伤害判定盒：QueryOnly，只做检测，不挡路也不产生物理
	DamageBox = CreateDefaultSubobject<UBoxComponent>(TEXT("DamageBox"));
	DamageBox->SetupAttachment(SphereComp);
	DamageBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	DamageBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	DamageBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	DamageBox->SetGenerateOverlapEvents(false);   // 伤害靠主动查询，不用 Overlap 回调
	DamageBox->SetBoxExtent(FVector(200.f, 75.f, 75.f));

	// 喷射光源
	SprayLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("SprayLight"));
	SprayLight->SetupAttachment(SphereComp);
	SprayLight->SetIntensity(0.f);
	SprayLight->SetLightColor(FLinearColor(1.f, 0.6f, 0.2f));
	SprayLight->SetAttenuationRadius(600.f);
	SprayLight->SetCastShadows(false);

	// 默认特效
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SprayFinder(
		CSFireSprayTrapLocals::DefaultSprayFXPath);
	if (SprayFinder.Succeeded())
	{
		SprayFX = SprayFinder.Object;
	}
}


void ACS_FireSprayTrap::BeginPlay()
{
	Super::BeginPlay();

	// 球体尺寸与显示
	if (SphereComp)
	{
		SphereComp->SetSphereRadius(FMath::Max(SphereRadius, 5.f));
	}
	if (SphereMesh)
	{
		// 引擎默认球体半径是 50，换算成需要的缩放
		const float Scale = FMath::Max(SphereRadius, 5.f) / 50.f;
		SphereMesh->SetRelativeScale3D(FVector(Scale));
		SphereMesh->SetVisibility(bShowSphereMesh);
	}

	// 生成喷射特效（初始停止）
	UNiagaraSystem* FX = SprayFX;
	if (!FX)
	{
		FX = LoadObject<UNiagaraSystem>(nullptr, CSFireSprayTrapLocals::DefaultSprayFXPath);
	}

	if (FX && SphereComp)
	{
		SprayFXComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			FX,
			SphereComp,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy=*/false,
			/*bAutoActivate=*/false);   // 先不激活，等触发

		if (SprayFXComp)
		{
			ApplyFXParameters();
			SprayFXComp->Deactivate();
		}
	}
	else if (!FX)
	{
		UE_LOG(LogTemp, Warning, TEXT("[喷火机关] 特效加载失败，只有球体没有火焰"));
	}

	// 伤害盒按参数摆放
	ApplyDamageBoxLayout();

	// 首次喷射的等待时间
	SprayCooldown = FMath::Max(InitialDelay, 0.f);

	UE_LOG(LogTemp, Log, TEXT("[喷火机关] %s 初始化：半径 %.0f，喷距 %.0f，盒子 %.0fx%.0fx%.0f，间隔 %.1fs，持续 %.1fs"),
		*GetName(), SphereRadius, SprayDistance,
		DamageBoxLength, DamageBoxWidth, DamageBoxHeight,
		SprayInterval, SprayDuration);
}


void ACS_FireSprayTrap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SprayFXComp)
	{
		SprayFXComp->Deactivate();
		SprayFXComp->DestroyComponent();
		SprayFXComp = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_FireSprayTrap::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bSpraying)
	{
		// 喷射中：推进持续时间与伤害节奏
		SprayRemaining -= DeltaSeconds;
		DamageElapsed += DeltaSeconds;

		if (DamageElapsed >= FMath::Max(DamageInterval, 0.05f))
		{
			DamageElapsed = 0.f;
			ApplySprayDamage();
		}

		if (SprayRemaining <= 0.f)
		{
			StopSpray();
		}
	}
	else if (bAutoLoop)
	{
		// 冷却中：到点开始下一次
		SprayCooldown -= DeltaSeconds;
		if (SprayCooldown <= 0.f)
		{
			StartSpray();
		}
	}

#if ENABLE_DRAW_DEBUG
	// 调试框：只在喷火时画，方便对齐特效与判定
	if (bShowDebugBox && bSpraying && DamageBox)
	{
		DrawDebugBox(GetWorld(), DamageBox->GetComponentLocation(),
			DamageBox->GetUnscaledBoxExtent(),
			DamageBox->GetComponentQuat(), FColor::Orange, false, -1.f, 0, 2.f);
	}
#endif
}


void ACS_FireSprayTrap::ApplyFXParameters()
{
	if (!SprayFXComp)
	{
		return;
	}

	// 只下发"让特效喷射成型"所必需的参数，颜色/外观一律保持特效原样。
	// User.ColorTint / User._ColorHue 故意不设：改了会偏离美术原本的效果。
	SprayFXComp->SetNiagaraVariableFloat(TEXT("User.Distance"), SprayDistance);
	SprayFXComp->SetNiagaraVariableFloat(TEXT("User.BlockDistance"), SprayDistance);
	SprayFXComp->SetNiagaraVariableBool(TEXT("User.isBlock"), false);
	SprayFXComp->SetNiagaraVariableFloat(TEXT("User._SpreadAngleScale"), SpraySpread);

	// 音效开关
	SprayFXComp->SetNiagaraVariableBool(TEXT("User.AudioON"), bEnableAudio);

	// 整体缩放
	SprayFXComp->SetRelativeScale3D(FVector(FXScale));
}


void ACS_FireSprayTrap::ApplyDamageBoxLayout()
{
	if (!DamageBox)
	{
		return;
	}

	// 长度可跟随喷射距离，避免视觉上火焰很长但打不到人
	const float Length = bMatchBoxLengthToSpray ? SprayDistance : DamageBoxLength;

	const float R = FMath::Max(SphereRadius, 5.f);
	const float HalfLength = FMath::Max(Length, 10.f) * 0.5f;

	// 盒子从球体表面开始沿 Forward 延伸：
	// 中心点 = 球心 + Forward * (半径 + 半长)
	DamageBox->SetBoxExtent(FVector(HalfLength,
		FMath::Max(DamageBoxWidth, 5.f) * 0.5f,
		FMath::Max(DamageBoxHeight, 5.f) * 0.5f));

	DamageBox->SetRelativeLocation(FVector(R + HalfLength, 0.f, 0.f));
	DamageBox->SetRelativeRotation(FRotator::ZeroRotator);
}


void ACS_FireSprayTrap::TriggerSpray()
{
	if (bSpraying)
	{
		return;
	}

	StartSpray();
}


void ACS_FireSprayTrap::StartSpray()
{
	bSpraying = true;
	SprayRemaining = FMath::Max(SprayDuration, 0.1f);
	DamageElapsed = 0.f;

	ApplyDamageBoxLayout();

	if (SprayFXComp)
	{
		ApplyFXParameters();
		SprayFXComp->ReinitializeSystem();
		SprayFXComp->Activate(true);
	}

	if (SprayLight && bEnableLight)
	{
		SprayLight->SetIntensity(3000.f);
	}

	// 喷射瞬间立即结算一次，避免贴身时还要等半个间隔
	ApplySprayDamage();

	UE_LOG(LogTemp, Verbose, TEXT("[喷火机关] %s 开始喷射"), *GetName());
}


void ACS_FireSprayTrap::StopSpray()
{
	bSpraying = false;
	SprayCooldown = FMath::Max(SprayInterval, 0.f);

	if (SprayFXComp)
	{
		SprayFXComp->Deactivate();
	}

	if (SprayLight)
	{
		SprayLight->SetIntensity(0.f);
	}

	UE_LOG(LogTemp, Verbose, TEXT("[喷火机关] %s 停止喷射"), *GetName());
}


void ACS_FireSprayTrap::ApplySprayDamage()
{
	if (DamagePerTick <= 0.f || (!bDamageEnemies && !bDamagePlayer))
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World || !DamageBox)
	{
		return;
	}

	// 用盒子的世界变换做 Overlap：盒子的位置/旋转已由 ApplyDamageBoxLayout 算好，
	// 直接查询它就等于"查询喷射火柱覆盖的空间"。
	const FVector BoxLocation = DamageBox->GetComponentLocation();
	const FQuat BoxRotation = DamageBox->GetComponentQuat();
	const FVector BoxExtent = DamageBox->GetUnscaledBoxExtent();

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_FireSprayTrap), false, this);

	// 同时查 Pawn 和 Enemy 通道：敌人胶囊的 Object Type 改成了自定义 Enemy 通道，
	// 只查 ECC_Pawn 会完全漏掉敌人。
	FCollisionObjectQueryParams QueryTypes;
	QueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	QueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);

	if (!World->OverlapMultiByObjectType(
		Overlaps, BoxLocation, BoxRotation,
		FCollisionObjectQueryParams(QueryTypes),
		FCollisionShape::MakeBox(BoxExtent), QueryParams))
	{
		return;
	}

	// 同一 Actor 可能有多个碰撞体被命中，去重
	TSet<AActor*> UniqueTargets;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		if (AActor* Target = Overlap.GetActor())
		{
			UniqueTargets.Add(Target);
		}
	}

	for (AActor* Target : UniqueTargets)
	{
		if (!IsValid(Target))
		{
			continue;
		}

		const bool bIsEnemy = Target->IsA<ACS_EnemyCharacter>();
		const bool bIsPlayer = Target->IsA<APawn>() && !bIsEnemy;

		if (bIsEnemy && !bDamageEnemies)
		{
			continue;
		}
		if (bIsPlayer && !bDamagePlayer)
		{
			continue;
		}
		if (!bIsEnemy && !bIsPlayer)
		{
			continue;
		}

		Target->TakeDamage(DamagePerTick, FDamageEvent(), GetInstigatorController(), this);
	}
}
