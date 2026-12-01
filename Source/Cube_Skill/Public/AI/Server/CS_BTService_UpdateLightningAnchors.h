#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTService.h"
#include "CS_BTService_UpdateLightningAnchors.generated.h"

/**
 * 定期刷新关卡雷锚数量；若当前 Index 对应锚已失效，不强制瞬移（由 Task 处理）。
 */
UCLASS()
class CUBE_SKILL_API UCS_BTService_UpdateLightningAnchors : public UBTService
{
	GENERATED_BODY()

public:
	UCS_BTService_UpdateLightningAnchors();

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector AnchorCountKey;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector AnchorsReadyKey;

protected:
	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};
