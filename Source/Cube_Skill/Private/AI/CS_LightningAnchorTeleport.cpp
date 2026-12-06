#include "AI/CS_LightningAnchorTeleport.h"

#include "Actor/CS_LightningAnchorActor.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Components/CS_ScreenEffectComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Math/RotationMatrix.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "TimerManager.h"

ECS_LightningTeleportMode CS_ResolveBlinkModeFromBlackboard(
	UBlackboardComponent* Blackboard, FName KeyName, ECS_LightningTeleportMode Fallback)
{
	if (!Blackboard || KeyName == NAME_None)
	{
		return Fallback;
	}

	switch (Blackboard->GetValueAsInt(KeyName))
	{
	case 0:
		return ECS_LightningTeleportMode::RandomOther;
	case 1:
		return ECS_LightningTeleportMode::ReturnCurrent;
	case 2:
		return ECS_LightningTeleportMode::ReturnFirst;
	default:
		return Fallback;
	}
}

namespace
{
	void ApplyPathDamage(
		UWorld* World,
		ACharacter* Character,
		const FVector& Start,
		const FVector& End,
		float PathDamage,
		float PathRadius)
	{
		if (!World || !Character || PathDamage <= 0.f)
		{
			return;
		}

		const FVector Delta = End - Start;
		const float Distance = Delta.Size();
		if (Distance < 1.f)
		{
			return;
		}

		const FVector Mid = (Start + End) * 0.5f;
		const FQuat Rotation = FRotationMatrix::MakeFromZ(Delta.GetSafeNormal()).ToQuat();
		const float HalfHeight = FMath::Max(Distance * 0.5f, PathRadius);

		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_BlinkPath), false, Character);
		World->OverlapMultiByChannel(
			Overlaps,
			Mid,
			Rotation,
			ECC_Pawn,
			FCollisionShape::MakeCapsule(PathRadius, HalfHeight),
			Params);

		TSet<AActor*> Damaged;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Other = Overlap.GetActor();
			if (!Other || Damaged.Contains(Other))
			{
				continue;
			}
			const APawn* OtherPawn = Cast<APawn>(Other);
			if (!OtherPawn || !OtherPawn->IsPlayerControlled())
			{
				continue;
			}

			Damaged.Add(Other);
			Other->TakeDamage(PathDamage, FDamageEvent(), Character->GetController(), Character);

			// 被闪现路径扫到：镜头前起电弧，命中一次刷新时长。
			// 上面的循环已经筛成玩家控制的 Pawn，直接通知即可。
			UCS_ScreenEffectComponent::AddExposureTo(Other, CSTag::CSStatus::Lightning);
		}
	}

	void SpawnPathFX(
		UWorld* World,
		UNiagaraSystem* PathFX,
		const FVector& Start,
		const FVector& End,
		float PathRadius,
		float PathFXDuration)
	{
		if (!World || !PathFX)
		{
			return;
		}

		const FVector Delta = End - Start;
		const float Distance = Delta.Size();
		if (Distance < 1.f)
		{
			return;
		}

		// 从路径起点生成；终点用 User 参数驱动（NS_Laser_* 的 Absolute Beam End + User.LaserEnd）。
		// 旧做法在中点生成再 Scale，激光 Beam 会对不齐实际瞬移线。
		UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			PathFX,
			Start,
			FRotator::ZeroRotator,
			FVector::OneVector,
			false,
			true);
		if (!Comp)
		{
			return;
		}

		// FreeStylizedLaserBeam：世界空间终点
		Comp->SetVariableVec3(FName(TEXT("User.LaserEnd")), End);
		// Grimza / 其它路径特效兼容（没有对应参数时会被忽略）
		Comp->SetVariableFloat(FName(TEXT("User.PathLength")), Distance);
		Comp->SetVariableVec3(FName(TEXT("User.EndPoint")), End);
		Comp->SetVariableFloat(FName(TEXT("Length")), Distance);
		Comp->SetVariableFloat(FName(TEXT("BeamLength")), Distance);

		// 仅做横向粗细；长度交给 Beam/LaserEnd，不再用 Z Scale 硬拉
		const float ScaleXY = FMath::Max(PathRadius / 100.f, 0.2f);
		Comp->SetWorldScale3D(FVector(ScaleXY, ScaleXY, 1.f));

		Comp->ReinitializeSystem();
		Comp->Activate(true);

		FTimerHandle Dummy;
		World->GetTimerManager().SetTimer(
			Dummy,
			FTimerDelegate::CreateLambda([WeakComp = TWeakObjectPtr<UNiagaraComponent>(Comp)]()
			{
				if (UNiagaraComponent* Alive = WeakComp.Get())
				{
					Alive->Deactivate();
					Alive->DestroyComponent();
				}
			}),
			PathFXDuration,
			false);
	}
}

ACS_LightningAnchorActor* FCS_LightningAnchorTeleport::FindAnchorByIndex(
	const TArray<ACS_LightningAnchorActor*>& Anchors,
	int32 AnchorIndex)
{
	for (ACS_LightningAnchorActor* Anchor : Anchors)
	{
		if (Anchor && Anchor->GetAnchorIndex() == AnchorIndex)
		{
			return Anchor;
		}
	}
	return nullptr;
}

ACS_LightningAnchorActor* FCS_LightningAnchorTeleport::ChooseAnchor(
	ECS_LightningTeleportMode Mode,
	const TArray<ACS_LightningAnchorActor*>& Anchors,
	int32 CurrentIndex,
	const FVector& SelfLocation)
{
	if (Anchors.Num() <= 0)
	{
		return nullptr;
	}

	switch (Mode)
	{
	case ECS_LightningTeleportMode::ReturnFirst:
		return Anchors[0];

	case ECS_LightningTeleportMode::ReturnCurrent:
		if (ACS_LightningAnchorActor* Current = FindAnchorByIndex(Anchors, CurrentIndex))
		{
			return Current;
		}
		{
			ACS_LightningAnchorActor* Best = Anchors[0];
			float BestDist = FVector::DistSquared(SelfLocation, Best->GetStandLocation());
			for (ACS_LightningAnchorActor* Anchor : Anchors)
			{
				const float Dist = FVector::DistSquared(SelfLocation, Anchor->GetStandLocation());
				if (Dist < BestDist)
				{
					BestDist = Dist;
					Best = Anchor;
				}
			}
			return Best;
		}

	case ECS_LightningTeleportMode::RandomOther:
	default:
	{
		TArray<ACS_LightningAnchorActor*> Candidates;
		for (ACS_LightningAnchorActor* Anchor : Anchors)
		{
			if (Anchor && Anchor->GetAnchorIndex() != CurrentIndex)
			{
				Candidates.Add(Anchor);
			}
		}
		if (Candidates.Num() <= 0)
		{
			return Anchors[0];
		}
		return Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	}
	}
}

ACS_LightningAnchorActor* FCS_LightningAnchorTeleport::ResolveTargetAnchor(
	ACharacter* Character,
	UBlackboardComponent* Blackboard,
	const FCS_LightningBlinkParams& Params,
	bool bWritePending)
{
	if (!Character)
	{
		return nullptr;
	}

	TArray<ACS_LightningAnchorActor*> Anchors;
	ACS_LightningAnchorActor::GetEnabledAnchors(Character, Anchors);
	if (Anchors.Num() <= 0)
	{
		return nullptr;
	}

	ACS_LightningAnchorActor* Chosen = nullptr;

	const bool bHasPending = Blackboard
		&& Params.HasPendingBlinkAnchorKeyName != NAME_None
		&& Blackboard->GetValueAsBool(Params.HasPendingBlinkAnchorKeyName);
	if (bHasPending && Params.PendingBlinkAnchorIndexKeyName != NAME_None)
	{
		Chosen = FindAnchorByIndex(Anchors, Blackboard->GetValueAsInt(Params.PendingBlinkAnchorIndexKeyName));
	}

	if (!Chosen)
	{
		const int32 CurrentIndex = (Blackboard && Params.CurrentAnchorIndexKeyName != NAME_None)
			? Blackboard->GetValueAsInt(Params.CurrentAnchorIndexKeyName)
			: 0;
		Chosen = ChooseAnchor(Params.Mode, Anchors, CurrentIndex, Character->GetActorLocation());
	}

	if (!Chosen || !Blackboard || !bWritePending)
	{
		return Chosen;
	}

	if (Params.PendingBlinkAnchorIndexKeyName != NAME_None)
	{
		Blackboard->SetValueAsInt(Params.PendingBlinkAnchorIndexKeyName, Chosen->GetAnchorIndex());
	}
	if (Params.HasPendingBlinkAnchorKeyName != NAME_None)
	{
		Blackboard->SetValueAsBool(Params.HasPendingBlinkAnchorKeyName, true);
	}
	return Chosen;
}

void FCS_LightningAnchorTeleport::SpawnPortalFX(
	UWorld* World,
	UParticleSystem* CascadeFX,
	UNiagaraSystem* NiagaraFX,
	const FVector& Location,
	float FXScale)
{
	if (!World)
	{
		return;
	}

	const FVector Scale(FMath::Max(FXScale, 0.01f));

	if (CascadeFX)
	{
		UGameplayStatics::SpawnEmitterAtLocation(
			World,
			CascadeFX,
			Location,
			FRotator::ZeroRotator,
			Scale,
			true);
	}

	if (NiagaraFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			NiagaraFX,
			Location,
			FRotator::ZeroRotator,
			Scale,
			true,
			true);
	}
}

ACS_LightningAnchorActor* FCS_LightningAnchorTeleport::Execute(
	ACharacter* Character,
	UBlackboardComponent* Blackboard,
	const FCS_LightningBlinkParams& Params)
{
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World)
	{
		return nullptr;
	}

	// 不写 Pending：闪移帧消费已锁定的目标；没有 Pending 则按 Mode 现选
	ACS_LightningAnchorActor* Chosen = ResolveTargetAnchor(Character, Blackboard, Params, false);
	if (!Chosen)
	{
		return nullptr;
	}

	if (Blackboard && Params.HasPendingBlinkAnchorKeyName != NAME_None)
	{
		Blackboard->SetValueAsBool(Params.HasPendingBlinkAnchorKeyName, false);
	}

	const FVector Start = Character->GetActorLocation();
	const FVector End = Chosen->GetStandLocation();

	ApplyPathDamage(World, Character, Start, End, Params.PathDamage, Params.PathRadius);

	// 起点：胶囊中心降到脚底；终点：锚点 StandLocation 贴地
	FVector FXStart = Start;
	if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
	{
		FXStart.Z -= Capsule->GetScaledCapsuleHalfHeight();
	}
	SpawnPathFX(World, Params.PathFX, FXStart, End, Params.PathRadius, Params.PathFXDuration);

	if (!Character->TeleportTo(End, Character->GetActorRotation(), false, true))
	{
		Character->SetActorLocation(End, false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (Blackboard && Params.CurrentAnchorIndexKeyName != NAME_None)
	{
		Blackboard->SetValueAsInt(Params.CurrentAnchorIndexKeyName, Chosen->GetAnchorIndex());
	}
	if (Params.bClearMustBlink && Blackboard && Params.MustBlinkKeyName != NAME_None)
	{
		Blackboard->SetValueAsBool(Params.MustBlinkKeyName, false);
	}

	return Chosen;
}
