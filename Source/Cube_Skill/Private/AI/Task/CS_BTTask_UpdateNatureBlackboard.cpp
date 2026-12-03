#include "AI/Task/CS_BTTask_UpdateNatureBlackboard.h"

#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"

UCS_BTTask_UpdateNatureBlackboard::UCS_BTTask_UpdateNatureBlackboard()
{
	NodeName = TEXT("改自然黑板");
	INIT_TASK_NODE_NOTIFY_FLAGS();

	GasZoneCountKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_UpdateNatureBlackboard, GasZoneCountKey));
	GasZoneCountKey.SelectedKeyName = TEXT("GasZoneCount");
}

void UCS_BTTask_UpdateNatureBlackboard::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		GasZoneCountKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		GasZoneCountKey.InvalidateResolvedKey();
	}
}

EBTNodeResult::Type UCS_BTTask_UpdateNatureBlackboard::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	if (!BlackboardComp)
	{
		return EBTNodeResult::Failed;
	}

	switch (Operation)
	{
	case ECS_NatureBlackboardOp::PlaceGas:
	{
		if (!GasZoneCountKey.IsSet())
		{
			return EBTNodeResult::Failed;
		}
		const int32 Next = FMath::Min(
			BlackboardComp->GetValueAsInt(GasZoneCountKey.SelectedKeyName) + 1,
			MaxGasZones);
		BlackboardComp->SetValueAsInt(GasZoneCountKey.SelectedKeyName, Next);
		break;
	}

	case ECS_NatureBlackboardOp::ClearOneGas:
	{
		if (!GasZoneCountKey.IsSet())
		{
			return EBTNodeResult::Failed;
		}
		const int32 Next = FMath::Max(0, BlackboardComp->GetValueAsInt(GasZoneCountKey.SelectedKeyName) - 1);
		BlackboardComp->SetValueAsInt(GasZoneCountKey.SelectedKeyName, Next);
		break;
	}

	default:
		// None 也走这里：没配操作就当失败，不去瞎改黑板。
		return EBTNodeResult::Failed;
	}

	return EBTNodeResult::Succeeded;
}
