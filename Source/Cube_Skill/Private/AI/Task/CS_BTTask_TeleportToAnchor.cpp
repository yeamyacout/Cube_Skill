#include "AI/Task/CS_BTTask_TeleportToAnchor.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "GameFramework/Character.h"
#include "NiagaraSystem.h"

UCS_BTTask_TeleportToAnchor::UCS_BTTask_TeleportToAnchor()
{
	NodeName = TEXT("瞬移到雷锚");
	INIT_TASK_NODE_NOTIFY_FLAGS();

	CurrentAnchorIndexKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_TeleportToAnchor, CurrentAnchorIndexKey));
	MustBlinkKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_TeleportToAnchor, MustBlinkKey));
	CurrentAnchorIndexKey.SelectedKeyName = TEXT("CurrentAnchorIndex");
	MustBlinkKey.SelectedKeyName = TEXT("bMustBlink");
}

void UCS_BTTask_TeleportToAnchor::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		CurrentAnchorIndexKey.ResolveSelectedKey(*BBAsset);
		MustBlinkKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		CurrentAnchorIndexKey.InvalidateResolvedKey();
		MustBlinkKey.InvalidateResolvedKey();
	}
}

EBTNodeResult::Type UCS_BTTask_TeleportToAnchor::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* Controller = OwnerComp.GetAIOwner();
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!Character || !BB)
	{
		return EBTNodeResult::Failed;
	}

	FCS_LightningBlinkParams Params;
	Params.Mode = Mode;
	Params.PathDamage = PathDamage;
	Params.PathRadius = PathRadius;
	Params.PathFX = PathFX.Get();
	Params.PathFXDuration = PathFXDuration;
	Params.CurrentAnchorIndexKeyName = CurrentAnchorIndexKey.IsSet() ? CurrentAnchorIndexKey.SelectedKeyName : NAME_None;
	Params.bClearMustBlink = bClearMustBlinkOnSuccess;
	Params.MustBlinkKeyName = MustBlinkKey.IsSet() ? MustBlinkKey.SelectedKeyName : NAME_None;

	return FCS_LightningAnchorTeleport::Execute(Character, BB, Params)
		? EBTNodeResult::Succeeded
		: EBTNodeResult::Failed;
}
