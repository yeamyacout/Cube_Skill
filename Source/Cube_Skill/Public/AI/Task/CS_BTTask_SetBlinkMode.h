#pragma once

#include "CoreMinimal.h"
#include "AI/CS_LightningAnchorTeleport.h"
#include "BehaviorTree/BTTaskNode.h"
#include "CS_BTTask_SetBlinkMode.generated.h"

/**
 * 在 PlayMontage(锚闪) 之前写入黑板 BlinkMode，供「雷锚闪移」Notify 读取。
 * Int 约定：0 随机其他 / 1 回当前 / 2 回首锚。
 */
UCLASS()
class CUBE_SKILL_API UCS_BTTask_SetBlinkMode : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UCS_BTTask_SetBlinkMode();

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	ECS_LightningTeleportMode Mode = ECS_LightningTeleportMode::RandomOther;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector BlinkModeKey;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
