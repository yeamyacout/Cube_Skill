#include "Components/CS_ScreenEffectComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSScreenEffect, Log, All);

UCS_ScreenEffectComponent::UCS_ScreenEffectComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 平时关着：只有真的有元素效果时才打开，静止时零开销。
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UCS_ScreenEffectComponent::BeginPlay()
{
	Super::BeginPlay();

	// 配了相机特效就在开局把 Niagara 实例建好（不激活）：
	// 系统实例是在 SetAsset 时创建的，提前建好，第一次被烧到才不会卡一下。
	if (CameraFXSystem)
	{
		EnsureCameraFX();
	}
}

void UCS_ScreenEffectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 相机特效是运行时建的：跟着组件一起销毁，不然会留在 World 里。
	if (CameraFXComp)
	{
		CameraFXComp->Deactivate();
		CameraFXComp->DestroyComponent();
		CameraFXComp = nullptr;
	}
	bCameraFXActive = false;

	Super::EndPlay(EndPlayReason);
}

bool UCS_ScreenEffectComponent::HasDef(const FGameplayTag& EffectTag) const
{
	if (!EffectTag.IsValid())
	{
		return false;
	}

	for (const FCS_ScreenEffectDef& Def : Effects)
	{
		if (Def.EffectTag == EffectTag)
		{
			return true;
		}
	}
	return false;
}

void UCS_ScreenEffectComponent::AddExposure(FGameplayTag EffectTag, float DurationOverride)
{
	if (!HasDef(EffectTag))
	{
		if (bLogDebug)
		{
			UE_LOG(LogCSScreenEffect, Warning,
				TEXT("%s 的 Effects 数组里没有效果 %s，不会有反应。"),
				*GetNameSafe(GetOwner()), *EffectTag.ToString());
		}
		return;
	}

	FCSActiveScreenEffect& State = ActiveEffects.FindOrAdd(EffectTag);
	// 不清 bSustained：玩家可能正站在火墙里同时被喷火打到，
	// 这种情况下火墙的「持续」判定不能被一次命中打回倒计时。
	State.Remaining = DurationOverride >= 0.f ? DurationOverride : CameraFXDuration;

	RefreshTickState();

	if (bLogDebug)
	{
		UE_LOG(LogCSScreenEffect, Log, TEXT("命中刷新：%s（剩余 %.2fs）"),
			*EffectTag.ToString(), State.Remaining);
	}
}

void UCS_ScreenEffectComponent::SetSustained(FGameplayTag EffectTag, bool bInside)
{
	if (!HasDef(EffectTag))
	{
		return;
	}

	FCSActiveScreenEffect& State = ActiveEffects.FindOrAdd(EffectTag);
	State.bSustained = bInside;

	if (bInside)
	{
		// 在火里：倒计时清零，靠 bSustained 撑住。
		State.Remaining = 0.f;
	}
	else if (State.Remaining <= 0.f)
	{
		// 刚离开：开始算时长，之后自动熄。
		State.Remaining = CameraFXDuration;
	}

	RefreshTickState();

	if (bLogDebug)
	{
		UE_LOG(LogCSScreenEffect, Log, TEXT("持续状态：%s -> %s"),
			*EffectTag.ToString(), bInside ? TEXT("在火里") : TEXT("已离开"));
	}
}

void UCS_ScreenEffectComponent::ClearAllEffects()
{
	for (TPair<FGameplayTag, FCSActiveScreenEffect>& Pair : ActiveEffects)
	{
		Pair.Value.bSustained = false;
		Pair.Value.Remaining = 0.f;
	}

	RefreshTickState();
	SetCameraFXActive(false);
}

void UCS_ScreenEffectComponent::RefreshTickState()
{
	if (ActiveEffects.Num() > 0 && !IsComponentTickEnabled())
	{
		SetComponentTickEnabled(true);
	}
}

void UCS_ScreenEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	bool bAnyActive = false;

	for (TPair<FGameplayTag, FCSActiveScreenEffect>& Pair : ActiveEffects)
	{
		FCSActiveScreenEffect& State = Pair.Value;

		if (!State.bSustained && State.Remaining > 0.f)
		{
			State.Remaining = FMath::Max(0.f, State.Remaining - DeltaTime);
		}

		if (State.bSustained || State.Remaining > 0.f)
		{
			bAnyActive = true;
		}
	}

	SetCameraFXActive(bAnyActive);

	// 全部熄了就不再每帧空转。
	if (!bAnyActive)
	{
		SetComponentTickEnabled(false);
	}
}

void UCS_ScreenEffectComponent::EnsureCameraFX()
{
	if (CameraFXComp || !CameraFXSystem)
	{
		return;
	}

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// 优先挂到相机上：镜头一转头/转身，特效跟着走，不会留在原地。
	// 玩家身上没有相机时退回根组件，至少能看见，不会静默失败。
	USceneComponent* AttachParent = Owner->FindComponentByClass<UCameraComponent>();
	if (!AttachParent)
	{
		AttachParent = Owner->GetRootComponent();
	}
	if (!AttachParent)
	{
		return;
	}

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Owner, TEXT("CS_CameraScreenFX"));
	if (!Comp)
	{
		return;
	}

	// 先关自动激活再注册：默认激活会在 SetAsset 之前空跑一帧。
	Comp->SetAutoActivate(false);
	Comp->RegisterComponent();

	// 运行时创建的组件必须「先注册、再用 AttachToComponent」。
	// 只用 SetupAttachment 的话，一旦顺序不对（组件已注册 / 父组件状态变化）
	// 它就只是「注册进了 World、但没进挂载树」，变换被钉死在注册那一刻的世界坐标，
	// 玩家一走特效就留在原地。这里显式挂载并检查返回值。
	const bool bAttached = Comp->AttachToComponent(
		AttachParent, FAttachmentTransformRules::KeepRelativeTransform);
	if (!bAttached)
	{
		UE_LOG(LogCSScreenEffect, Warning,
			TEXT("相机特效挂载到 %s 失败：特效将固定在原地。"), *GetNameSafe(AttachParent));
	}

	// 这是「贴在镜头上的画面元素」，不该往场景里投阴影。
	Comp->SetCastShadow(false);

	Comp->SetAsset(CameraFXSystem, /*bResetExistingOverrideParameters=*/ true);
	Comp->SetRelativeLocation(CameraFXOffset);
	Comp->SetRelativeRotation(CameraFXRotation);
	Comp->SetRelativeScale3D(CameraFXScale);

	CameraFXComp = Comp;

	// 创建只发生一次，所以这条日志常开：出问题时能一眼看出挂到了谁身上。
	UE_LOG(LogCSScreenEffect, Log, TEXT("相机特效已创建：资产 %s，挂在 %s（%s）"),
		*GetNameSafe(CameraFXSystem),
		*GetNameSafe(AttachParent),
		bAttached ? TEXT("挂载成功") : TEXT("挂载失败"));
}

void UCS_ScreenEffectComponent::SetCameraFXActive(bool bActive)
{
	if (!CameraFXSystem)
	{
		return;
	}

	EnsureCameraFX();
	if (!CameraFXComp)
	{
		return;
	}

	// 防御：挂载父组件被销毁或重建时，组件会掉出挂载树、变换定死在世界里。
	// 这里每帧只判断一次指针，成本可以忽略，但能自愈「特效留在原地」。
	if (!CameraFXComp->GetAttachParent())
	{
		if (USceneComponent* Camera = GetOwner() ? GetOwner()->FindComponentByClass<UCameraComponent>() : nullptr)
		{
			CameraFXComp->AttachToComponent(Camera, FAttachmentTransformRules::KeepRelativeTransform);
			CameraFXComp->SetRelativeLocation(CameraFXOffset);
			CameraFXComp->SetRelativeRotation(CameraFXRotation);
			CameraFXComp->SetRelativeScale3D(CameraFXScale);
		}
	}

	// 蓝图里运行时换了资产也要跟上（SetAsset 会清掉旧的覆写参数）。
	if (CameraFXComp->GetAsset() != CameraFXSystem)
	{
		CameraFXComp->SetAsset(CameraFXSystem, /*bResetExistingOverrideParameters=*/ true);
		CameraFXComp->SetRelativeLocation(CameraFXOffset);
		CameraFXComp->SetRelativeRotation(CameraFXRotation);
		CameraFXComp->SetRelativeScale3D(CameraFXScale);
		bCameraFXActive = false;
	}

	// 状态没变就别重复调 Activate/Deactivate，避免每次 Tick 都重置系统。
	if (bActive == bCameraFXActive)
	{
		return;
	}
	bCameraFXActive = bActive;

	if (bActive)
	{
		CameraFXComp->Activate(/*bReset=*/ false);

		if (!CameraFXIntensityParam.IsNone())
		{
			// 参数名和类型对不上时 Niagara 会静默忽略，不会报错。
			CameraFXComp->SetVariableFloat(CameraFXIntensityParam, 1.f);
		}
	}
	else
	{
		// 用 Deactivate 而不是 DeactivateImmediate：让已经喷出来的粒子烧完再散，
		// 离开火源时是「渐渐熄」而不是硬切。
		CameraFXComp->Deactivate();
	}
}

void UCS_ScreenEffectComponent::AddExposureTo(AActor* Target, FGameplayTag EffectTag, float DurationOverride)
{
	if (!IsValid(Target))
	{
		return;
	}

	if (UCS_ScreenEffectComponent* Comp = Target->FindComponentByClass<UCS_ScreenEffectComponent>())
	{
		Comp->AddExposure(EffectTag, DurationOverride);
	}
}

void UCS_ScreenEffectComponent::SetSustainedOn(AActor* Target, FGameplayTag EffectTag, bool bInside)
{
	if (!IsValid(Target))
	{
		return;
	}

	if (UCS_ScreenEffectComponent* Comp = Target->FindComponentByClass<UCS_ScreenEffectComponent>())
	{
		Comp->SetSustained(EffectTag, bInside);
	}
}
