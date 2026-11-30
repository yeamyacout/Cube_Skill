#include "AI/Server/CS_BTService_UpdateLightningAnchors.h"

#include "Actor/CS_LightningAnchorActor.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"

UCS_BTService_UpdateLightningAnchors::UCS_BTService_UpdateLightningAnchors()
{
	NodeName = TEXT("更新雷锚");
	Interval = 1.f;
	RandomDeviation = 0.2f;
	bCallTickOnSearchStart = true;
	INIT_SERVICE_NODE_NOTIFY_FLAGS();

	AnchorCountKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateLightningAnchors, AnchorCountKey));
	AnchorsReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateLightningAnchors, AnchorsReadyKey));
	AnchorCountKey.SelectedKeyName = TEXT("AnchorCount");
	AnchorsReadyKey.SelectedKeyName = TEXT("bAnchorsReady");
}

void UCS_BTService_UpdateLightningAnchors::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		AnchorCountKey.ResolveSelectedKey(*BBAsset);
		AnchorsReadyKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		AnchorCountKey.InvalidateResolvedKey();
		AnchorsReadyKey.InvalidateResolvedKey();
	}
}

void UCS_BTService_UpdateLightningAnchors::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* Controller = OwnerComp.GetAIOwner();
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!Pawn || !BB)
	{
		return;
	}

	TArray<ACS_LightningAnchorActor*> Anchors;
	ACS_LightningAnchorActor::GetEnabledAnchors(Pawn, Anchors);

	if (AnchorCountKey.IsSet())
	{
		BB->SetValueAsInt(AnchorCountKey.SelectedKeyName, Anchors.Num());
	}
	if (AnchorsReadyKey.IsSet())
	{
		BB->SetValueAsBool(AnchorsReadyKey.SelectedKeyName, Anchors.Num() > 0);
	}
}
