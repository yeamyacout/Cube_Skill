#include "Notify/CS_LightningBlinkPortalNotify.h"

#include "Actor/CS_LightningAnchorActor.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"

namespace LightningBlinkPortalNotifyLocals
{
	ECS_LightningTeleportMode ResolveBlinkMode(UBlackboardComponent* Blackboard, FName KeyName, ECS_LightningTeleportMode Fallback)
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
}

void UCS_LightningBlinkPortalNotify::Notify(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	ACharacter* Character = MeshComp ? Cast<ACharacter>(MeshComp->GetOwner()) : nullptr;
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	if (!Character || !World || !World->IsGameWorld())
	{
		return;
	}

	UBlackboardComponent* Blackboard = nullptr;
	if (AAIController* AI = Cast<AAIController>(Character->GetController()))
	{
		Blackboard = AI->GetBlackboardComponent();
	}
	if (!Blackboard)
	{
		return;
	}

	FCS_LightningBlinkParams Params;
	Params.Mode = LightningBlinkPortalNotifyLocals::ResolveBlinkMode(Blackboard, BlinkModeKeyName, FallbackMode);
	Params.CurrentAnchorIndexKeyName = CurrentAnchorIndexKeyName;
	Params.PendingBlinkAnchorIndexKeyName = PendingBlinkAnchorIndexKeyName;
	Params.HasPendingBlinkAnchorKeyName = HasPendingBlinkAnchorKeyName;

	ACS_LightningAnchorActor* Target = FCS_LightningAnchorTeleport::ResolveTargetAnchor(
		Character,
		Blackboard,
		Params,
		true);
	if (!Target)
	{
		return;
	}

	FVector Feet = Character->GetActorLocation();
	if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
	{
		Feet.Z -= Capsule->GetScaledCapsuleHalfHeight();
	}

	FCS_LightningAnchorTeleport::SpawnPortalFX(
		World,
		PortalCascadeFX.Get(),
		PortalFX.Get(),
		Feet,
		PortalFXScale);

	FCS_LightningAnchorTeleport::SpawnPortalFX(
		World,
		PortalCascadeFX.Get(),
		PortalFX.Get(),
		Target->GetStandLocation(),
		PortalFXScale);

	// 第二套仅 Niagara，同样脚底 + 目标锚各一次
	FCS_LightningAnchorTeleport::SpawnPortalFX(
		World,
		nullptr,
		PortalFX2.Get(),
		Feet,
		PortalFX2Scale);

	FCS_LightningAnchorTeleport::SpawnPortalFX(
		World,
		nullptr,
		PortalFX2.Get(),
		Target->GetStandLocation(),
		PortalFX2Scale);
}

FString UCS_LightningBlinkPortalNotify::GetNotifyName_Implementation() const
{
	return TEXT("雷锚传送阵");
}
