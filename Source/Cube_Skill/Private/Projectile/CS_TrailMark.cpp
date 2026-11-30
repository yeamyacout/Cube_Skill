// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_TrailMark.h"

#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_CubeProjectile.h"
#include "Projectile/CS_TrailGroup.h"

ACS_TrailMark::ACS_TrailMark()
{
	// 只需要推进寿命，用轻量 Tick
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	DetectBody = CreateDefaultSubobject<USphereComponent>(TEXT("DetectBody"));
	SetRootComponent(DetectBody);

	DetectBody->InitSphereRadius(50.f);

	// 关键：必须用 WorldDynamic，方块的检测查询才会包含它。
	// 若用默认的 WorldStatic，方块的 ECC_WorldDynamic 查询扫不到。
	DetectBody->SetCollisionObjectType(ECC_WorldDynamic);
	DetectBody->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	DetectBody->SetCollisionResponseToAllChannels(ECR_Overlap);
	DetectBody->SetGenerateOverlapEvents(true);

	SetActorHiddenInGame(true);

	// 关键：隐藏 Actor 不影响 Niagara。
	// 但我们不能把特效挂在隐藏组件的子级上 —— SpawnSystemAttached 到
	// 隐藏组件下时，特效也不会渲染。
	// 所以特效一律用 SpawnSystemAtLocation 生成在世界里，不挂到本 Actor。
}


void ACS_TrailMark::BeginPlay()
{
	Super::BeginPlay();

	// 在 BeginPlay 里用【世界坐标】生成特效。
	// 不用 SpawnSystemAttached 挂到本 Actor：本 Actor 是隐藏的纯逻辑碰撞体，
	// 挂到它下面会导致特效不渲染。
	if (PendingFX)
	{
		TrailFXComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(),
			PendingFX,
			GetActorLocation(),
			FRotator::ZeroRotator,
			FVector(PendingFXScale),
			/*bAutoDestroy=*/false,
			/*bAutoActivate=*/true);
	}
}


void ACS_TrailMark::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 通知 Group 把自己从列表里摘掉，避免数组里堆积失效指针
	if (ACS_TrailGroup* Group = OwningGroup.Get())
	{
		Group->UnregisterMark(this);
	}

	if (TrailFXComponent)
	{
		TrailFXComponent->Deactivate();
		TrailFXComponent->DestroyComponent();
		TrailFXComponent = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}


void ACS_TrailMark::SetOwningGroup(ACS_TrailGroup* InGroup)
{
	OwningGroup = InGroup;
}


void ACS_TrailMark::SetMarkLifetime(float InLifetime)
{
	RemainingLifetime = FMath::Max(InLifetime, 0.1f);
}


void ACS_TrailMark::SetTrailFX(UNiagaraSystem* InFX, float InScale)
{
	PendingFX = InFX;
	PendingFXScale = FMath::Max(InScale, 0.01f);
}


bool ACS_TrailMark::OnCubeOverlap_Implementation(ACS_CubeProjectile* Cube, FGameplayTag CubeTag)
{
	// ★ 只转发，不做效果。
	// 如果这里调 ExecuteTrailEffect，Group 广播时又会转回这里，造成无限递归。
	if (ACS_TrailGroup* Group = OwningGroup.Get())
	{
		Group->TriggerWholeTrail(Cube, CubeTag);
		return true;
	}

	return false;
}


void ACS_TrailMark::ExecuteTrailEffect(FGameplayTag CubeTag, float InEffectLifetime)
{
	if (bTriggered)
	{
		return;
	}
	bTriggered = true;

	// 被触发后把路径特效换成紫色，作为"这段路径已被激活"的视觉反馈。
	// 先销毁原特效再生成新的：同一个位置上叠两套特效会穿帮，
	// 而且换掉比改颜色参数更可靠（不依赖资产内部是否暴露了颜色参数）。
	if (UNiagaraSystem* PurpleFX = LoadPurpleFX())
	{
		if (TrailFXComponent)
		{
			TrailFXComponent->Deactivate();
			TrailFXComponent->DestroyComponent();
			TrailFXComponent = nullptr;
		}

		// 同样用世界坐标生成，不挂到本 Actor（本 Actor 是隐藏的）
		TrailFXComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(),
			PurpleFX,
			GetActorLocation(),
			FRotator::ZeroRotator,
			FVector(PendingFXScale),
			/*bAutoDestroy=*/false,
			/*bAutoActivate=*/true);

		// 标记为爆发型：这种特效需要周期性重播才能持续可见
		bUsesBurstFX = true;
		BurstReplayElapsed = 0.f;

		// 寿命由 Group 统一指定，保证同一条轨迹上所有点同时消失。
		// 之前用每个点自己的剩余寿命，会导致紫色"一节一节地消失"，
		// 看起来不像整条路径被激活。
		RemainingLifetime = FMath::Max(InEffectLifetime, 0.5f);
	}

	UE_LOG(LogTemp, Log, TEXT("[TrailMark] %s 被触发（Tag=%s），特效切换为紫色"),
		*GetName(), *CubeTag.ToString());
}


UNiagaraSystem* ACS_TrailMark::LoadPurpleFX() const
{
	if (TriggeredFX)
	{
		return TriggeredFX;
	}

	// 默认紫电特效；蓝图里可通过 SetTriggeredFX 换成别的
	static const TCHAR* const DefaultPurplePath =
		TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Purple.NS_Absorption_Purple");

	return LoadObject<UNiagaraSystem>(nullptr, DefaultPurplePath);
}


void ACS_TrailMark::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 紫色特效是爆发型的，播完就没了。
	// 被触发后定时重播，让它在剩下的寿命里持续可见，
	// 否则表现为"闪一下就没"，视觉上等于什么都没发生。
	if (bTriggered && TrailFXComponent && bUsesBurstFX)
	{
		BurstReplayElapsed += DeltaSeconds;
		if (BurstReplayElapsed >= BurstReplayInterval)
		{
			BurstReplayElapsed = 0.f;
			TrailFXComponent->ReinitializeSystem();
			TrailFXComponent->Activate(true);
		}
	}

	RemainingLifetime -= DeltaSeconds;
	if (RemainingLifetime <= 0.f)
	{
		Destroy();
	}
}
