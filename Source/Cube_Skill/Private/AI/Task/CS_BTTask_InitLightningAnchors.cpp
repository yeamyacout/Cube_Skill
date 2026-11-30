#include "AI/Task/CS_BTTask_InitLightningAnchors.h"

#include "Actor/CS_LightningAnchorActor.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "GameFramework/Character.h"

UCS_BTTask_InitLightningAnchors::UCS_BTTask_InitLightningAnchors()
{
	NodeName = TEXT("初始化雷锚");
	INIT_TASK_NODE_NOTIFY_FLAGS();

	CurrentAnchorIndexKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_InitLightningAnchors, CurrentAnchorIndexKey));
	AnchorCountKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_InitLightningAnchors, AnchorCountKey));
	AnchorsReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_InitLightningAnchors, AnchorsReadyKey));
	InitializedKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_InitLightningAnchors, InitializedKey));
	CurrentAnchorIndexKey.SelectedKeyName = TEXT("CurrentAnchorIndex");
	AnchorCountKey.SelectedKeyName = TEXT("AnchorCount");
	AnchorsReadyKey.SelectedKeyName = TEXT("bAnchorsReady");
	InitializedKey.SelectedKeyName = TEXT("bInitialized");
}

void UCS_BTTask_InitLightningAnchors::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		CurrentAnchorIndexKey.ResolveSelectedKey(*BBAsset);
		AnchorCountKey.ResolveSelectedKey(*BBAsset);
		AnchorsReadyKey.ResolveSelectedKey(*BBAsset);
		InitializedKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		CurrentAnchorIndexKey.InvalidateResolvedKey();
		AnchorCountKey.InvalidateResolvedKey();
		AnchorsReadyKey.InvalidateResolvedKey();
		InitializedKey.InvalidateResolvedKey();
	}
}

EBTNodeResult::Type UCS_BTTask_InitLightningAnchors::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* Controller = OwnerComp.GetAIOwner();
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!Character || !BB)
	{
		return EBTNodeResult::Failed;
	}

	TArray<ACS_LightningAnchorActor*> Anchors;
	ACS_LightningAnchorActor::GetEnabledAnchors(Character, Anchors);
	if (Anchors.Num() <= 0)
	{
		return EBTNodeResult::Failed;
	}

	// 只登记首锚索引，位移交给锚闪 Montage Notify
	if (CurrentAnchorIndexKey.IsSet())
	{
		BB->SetValueAsInt(CurrentAnchorIndexKey.SelectedKeyName, Anchors[0]->GetAnchorIndex());
	}
	if (AnchorCountKey.IsSet())
	{
		BB->SetValueAsInt(AnchorCountKey.SelectedKeyName, Anchors.Num());
	}
	if (AnchorsReadyKey.IsSet())
	{
		BB->SetValueAsBool(AnchorsReadyKey.SelectedKeyName, true);
	}
	// bInitialized 请在锚闪 Montage 成功后再写，避免闪失败却不再重试开战分支

	return EBTNodeResult::Succeeded;
}
