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

	// 开局把每个元素的 Niagara 实例都建好（不激活）：
	// 系统实例是在 SetAsset 时创建的，提前建好，第一次被命中才不会卡一下。
	for (const FCS_ScreenEffectDef& Def : Effects)
	{
		if (Def.FXSystem)
		{
			EnsureCameraFX(Def);
		}
	}
}

void UCS_ScreenEffectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 相机特效是运行时建的：跟着组件一起销毁，不然会留在 World 里。
	for (TPair<FGameplayTag, TObjectPtr<UNiagaraComponent>>& Pair : CameraFXComps)
	{
		if (UNiagaraComponent* Comp = Pair.Value)
		{
			Comp->Deactivate();
			Comp->DestroyComponent();
		}
	}
	CameraFXComps.Empty();

	Super::EndPlay(EndPlayReason);
}

const FCS_ScreenEffectDef* UCS_ScreenEffectComponent::FindDef(const FGameplayTag& EffectTag) const
{
	if (!EffectTag.IsValid())
	{
		return nullptr;
	}

	for (const FCS_ScreenEffectDef& Def : Effects)
	{
		if (Def.EffectTag == EffectTag)
		{
			return &Def;
		}
	}
	return nullptr;
}

void UCS_ScreenEffectComponent::AddExposure(FGameplayTag EffectTag, float DurationOverride)
{
	const FCS_ScreenEffectDef* Def = FindDef(EffectTag);
	if (!Def)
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
	State.Remaining = DurationOverride >= 0.f ? DurationOverride : Def->Duration;

	RefreshTickState();

	if (bLogDebug)
	{
		UE_LOG(LogCSScreenEffect, Log, TEXT("命中刷新：%s（剩余 %.2fs）"),
			*EffectTag.ToString(), State.Remaining);
	}
}

void UCS_ScreenEffectComponent::SetSustained(FGameplayTag EffectTag, bool bInside)
{
	const FCS_ScreenEffectDef* Def = FindDef(EffectTag);
	if (!Def)
	{
		return;
	}

	FCSActiveScreenEffect& State = ActiveEffects.FindOrAdd(EffectTag);

	// 计数而不是覆盖：毒气区可以重叠，退出其中一个不代表真的离开了。
	State.SustainedCount = bInside
		? State.SustainedCount + 1
		: FMath::Max(0, State.SustainedCount - 1);

	const bool bWasSustained = State.bSustained;
	State.bSustained = State.SustainedCount > 0;

	if (State.bSustained)
	{
		// 在里面：倒计时清零，靠 bSustained 撑住。
		State.Remaining = 0.f;
	}
	else if (bWasSustained && State.Remaining <= 0.f)
	{
		// 最后一个持续源也离开了：开始算残留时长，之后自动熄。
		State.Remaining = Def->Duration;
	}

	RefreshTickState();

	if (bLogDebug)
	{
		UE_LOG(LogCSScreenEffect, Log, TEXT("持续状态：%s -> %s（当前持续源 %d 个）"),
			*EffectTag.ToString(), bInside ? TEXT("进入") : TEXT("离开"), State.SustainedCount);
	}
}

void UCS_ScreenEffectComponent::ClearAllEffects()
{
	for (TPair<FGameplayTag, FCSActiveScreenEffect>& Pair : ActiveEffects)
	{
		Pair.Value.bSustained = false;
		Pair.Value.SustainedCount = 0;
		Pair.Value.Remaining = 0.f;

		// 顺手把该元素的特效应停掉，不必等下一次 Tick。
		if (const FCS_ScreenEffectDef* Def = FindDef(Pair.Key))
		{
			SetCameraFXActive(*Def, Pair.Value, false);
		}
	}

	RefreshTickState();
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
		const FCS_ScreenEffectDef* Def = FindDef(Pair.Key);
		if (!Def)
		{
			continue;
		}

		FCSActiveScreenEffect& State = Pair.Value;

		if (!State.bSustained && State.Remaining > 0.f)
		{
			State.Remaining = FMath::Max(0.f, State.Remaining - DeltaTime);
		}

		const bool bWantsActive = State.bSustained || State.Remaining > 0.f;
		SetCameraFXActive(*Def, State, bWantsActive);

		if (bWantsActive)
		{
			bAnyActive = true;
		}
	}

	// 全部熄了就不再每帧空转。
	if (!bAnyActive)
	{
		SetComponentTickEnabled(false);
	}
}

UNiagaraComponent* UCS_ScreenEffectComponent::EnsureCameraFX(const FCS_ScreenEffectDef& Def)
{
	if (!Def.FXSystem)
	{
		return nullptr;
	}

	// 已经建过就直接返回；资产被换过则下面重建。
	if (UNiagaraComponent* Existing = CameraFXComps.FindRef(Def.EffectTag))
	{
		if (Existing->GetAsset() == Def.FXSystem)
		{
			return Existing;
		}
		Existing->Deactivate();
		Existing->DestroyComponent();
		CameraFXComps.Remove(Def.EffectTag);
	}

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	USceneComponent* AttachParent = Owner->FindComponentByClass<UCameraComponent>();
	if (!AttachParent)
	{
		AttachParent = Owner->GetRootComponent();
	}
	if (!AttachParent)
	{
		return nullptr;
	}

	// 组件名带上 Tag，方便在 World Outliner / 调试时看清楚是哪个元素的特效。
	// 用 MakeUniqueObjectName：资产被热替换时旧组件还没被 GC，同名会撞车。
	const FName CompName = MakeUniqueObjectName(
		Owner, UNiagaraComponent::StaticClass(),
		FName(*FString::Printf(TEXT("CS_CameraFX_%s"), *Def.EffectTag.ToString())));
	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Owner, CompName);
	if (!Comp)
	{
		return nullptr;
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
			TEXT("相机特效 %s 挂载到 %s 失败：特效将固定在原地。"),
			*Def.EffectTag.ToString(), *GetNameSafe(AttachParent));
	}

	// 这是「贴在镜头上的画面元素」，不该往场景里投阴影。
	Comp->SetCastShadow(false);

	Comp->SetAsset(Def.FXSystem, /*bResetExistingOverrideParameters=*/ true);
	Comp->SetRelativeLocation(Def.Offset);
	Comp->SetRelativeRotation(Def.Rotation);
	Comp->SetRelativeScale3D(Def.Scale);

	CameraFXComps.Add(Def.EffectTag, Comp);

	if (bLogDebug)
	{
		UE_LOG(LogCSScreenEffect, Log, TEXT("相机特效已创建：%s -> %s，挂在 %s（%s）"),
			*Def.EffectTag.ToString(),
			*GetNameSafe(Def.FXSystem),
			*GetNameSafe(AttachParent),
			bAttached ? TEXT("挂载成功") : TEXT("挂载失败"));
	}

	return Comp;
}

void UCS_ScreenEffectComponent::ReattachCameraFX(UNiagaraComponent* Comp, const FCS_ScreenEffectDef& Def)
{
	if (!Comp || Comp->GetAttachParent())
	{
		return;
	}

	USceneComponent* Camera = GetOwner() ? GetOwner()->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Camera)
	{
		return;
	}

	// 挂载父组件被销毁或重建时，组件会掉出挂载树、变换定死在世界里。
	// 这里重新挂回去并恢复摆放，能自愈「特效留在原地」。
	Comp->AttachToComponent(Camera, FAttachmentTransformRules::KeepRelativeTransform);
	Comp->SetRelativeLocation(Def.Offset);
	Comp->SetRelativeRotation(Def.Rotation);
	Comp->SetRelativeScale3D(Def.Scale);
}

void UCS_ScreenEffectComponent::SetCameraFXActive(const FCS_ScreenEffectDef& Def,
	FCSActiveScreenEffect& State, bool bActive)
{
	UNiagaraComponent* Comp = EnsureCameraFX(Def);
	if (!Comp)
	{
		return;
	}

	ReattachCameraFX(Comp, Def);

	// 状态没变就别重复调 Activate/Deactivate，避免每次 Tick 都重置系统。
	if (bActive == State.bFXActive)
	{
		return;
	}
	State.bFXActive = bActive;

	if (bActive)
	{
		Comp->Activate(/*bReset=*/ false);

		if (!Def.IntensityParam.IsNone())
		{
			// 参数名和类型对不上时 Niagara 会静默忽略，不会报错。
			Comp->SetVariableFloat(Def.IntensityParam, 1.f);
		}
	}
	else
	{
		// 用 Deactivate 而不是 DeactivateImmediate：让已经喷出来的粒子散完，
		// 离开时是「渐渐熄」而不是硬切。
		Comp->Deactivate();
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
