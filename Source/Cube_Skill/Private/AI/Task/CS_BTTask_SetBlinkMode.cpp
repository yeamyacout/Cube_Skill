#include "AI/Task/CS_BTTask_SetBlinkMode.h"

#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"

UCS_BTTask_SetBlinkMode::UCS_BTTask_SetBlinkMode()
{
	NodeName = TEXT("设置锚闪模式");
	INIT_TASK_NODE_NOTIFY_FLAGS();

	BlinkModeKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_SetBlinkMode, BlinkModeKey));
	BlinkModeKey.SelectedKeyName = TEXT("BlinkMode");
}

void UCS_BTTask_SetBlinkMode::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		BlinkModeKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		BlinkModeKey.InvalidateResolvedKey();
	}
}

EBTNodeResult::Type UCS_BTTask_SetBlinkMode::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!BB || !BlinkModeKey.IsSet())
	{
		return EBTNodeResult::Failed;
	}

	BB->SetValueAsInt(BlinkModeKey.SelectedKeyName, static_cast<int32>(Mode));
	return EBTNodeResult::Succeeded;
}
