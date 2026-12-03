#include "Notify/CS_LightningBlinkNotify.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "NiagaraSystem.h"

namespace
{
	ECS_LightningTeleportMode ResolveBlinkMode(UBlackboardComponent* Blackboard, FName KeyName, ECS_LightningTeleportMode Fallback)
	{
		if (!Blackboard || KeyName == NAME_None)
		{
			return Fallback;
		}

		const int32 Raw = Blackboard->GetValueAsInt(KeyName);
		switch (Raw)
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

void UCS_LightningBlinkNotify::Notify(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	ACharacter* Character = MeshComp ? Cast<ACharacter>(MeshComp->GetOwner()) : nullptr;
	UWorld* World = Character ? Character->GetWorld() : nullptr;
	// 动画编辑器预览没有完整 AI/黑板，跳过避免误闪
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
	Params.Mode = ResolveBlinkMode(Blackboard, BlinkModeKeyName, FallbackMode);
	Params.PathDamage = PathDamage;
	Params.PathRadius = PathRadius;
	Params.PathFX = PathFX.Get();
	Params.PathFXDuration = PathFXDuration;
	Params.CurrentAnchorIndexKeyName = CurrentAnchorIndexKeyName;
	Params.PendingBlinkAnchorIndexKeyName = PendingBlinkAnchorIndexKeyName;
	Params.HasPendingBlinkAnchorKeyName = HasPendingBlinkAnchorKeyName;
	Params.bClearMustBlink = false;

	FCS_LightningAnchorTeleport::Execute(Character, Blackboard, Params);
}

FString UCS_LightningBlinkNotify::GetNotifyName_Implementation() const
{
	return TEXT("雷锚闪移");
}
