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
#include "Projectile/CS_TrailFXUtility.h"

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
	// 触发只换表现，不动寿命：路径按各自出生时间到期。
	// 参数保留是为了兼容已有调用与蓝图。
	(void)InEffectLifetime;

	if (bTriggered)
	{
		return;
	}
	bTriggered = true;

	// 被触发后把路径特效换成触发特效，作为"这段路径已被激活"的视觉反馈。
	// 先销毁原特效再生成新的：同一个位置上叠两套特效会穿帮，
	// 而且换掉比改颜色参数更可靠（不依赖资产内部是否暴露了颜色参数）。
	// 触发特效没配置时什么都不生成：纯逻辑照常生效（整条轨迹导电僵直），
	// 视觉由状态系统按数据资产的 Mark FX 表现。
	if (UNiagaraSystem* ConfiguredFX = LoadTriggeredFX())
	{
		// 依赖样条数据接口的特效不能当普通组件生成：
		// 样条只能从"所属 Actor 的 SplineComponent"取，TrailMark 上没有样条组件，
		// 采样恒为 (0,0,0)，粒子会全部堆在【世界原点】。
		// 这类特效由轨迹组在触发时换到整条轨迹的样条 Actor 上（SwapTrailSplineVisual）。
		if (CS_TrailFXUtility::IsSplineDependent(ConfiguredFX))
		{
			UE_LOG(LogTemp, Log,
				TEXT("[TrailMark] %s 的触发特效 %s 依赖样条，交由轨迹组的样条 Actor 换用。"),
				*GetName(), *GetNameSafe(ConfiguredFX));
		}
		else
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
				ConfiguredFX,
				GetActorLocation(),
				FRotator::ZeroRotator,
				FVector(TriggeredFXScale),
				/*bAutoDestroy=*/false,
				/*bAutoActivate=*/true);

			// 标记为爆发型：这种特效需要周期性重播才能持续可见
			bUsesBurstFX = true;
			BurstReplayElapsed = 0.f;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[TrailMark] %s 被触发（Tag=%s）"), *GetName(), *CubeTag.ToString());
}


UNiagaraSystem* ACS_TrailMark::LoadTriggeredFX() const
{
	// 只认蓝图/调用方配置的资源。
	// 这里以前有一段硬编码的 NS_Absorption_Purple 兜底，
	// 导致在数据资产里改"导电"特效完全没效果（那条链路根本不看数据资产），
	// 所以删掉：没配置就不生成额外特效，视觉全部交给状态系统的 Mark FX。
	return TriggeredFX;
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
