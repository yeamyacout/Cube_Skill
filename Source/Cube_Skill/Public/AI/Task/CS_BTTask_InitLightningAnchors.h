#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "CS_BTTask_InitLightningAnchors.generated.h"

/**
 * 开战初始化：收集关卡雷锚并写黑板，不瞬移。
 * 真正上首锚由「设置锚闪模式(回首锚) + PlayMontage(锚闪)」完成。
 */
UCLASS()
class CUBE_SKILL_API UCS_BTTask_InitLightningAnchors : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UCS_BTTask_InitLightningAnchors();

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector CurrentAnchorIndexKey;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector AnchorCountKey;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector AnchorsReadyKey;

	/**
	 * 可选键名占位（默认 bInitialized）。
	 * Init 不会写它——请在「PlayMontage 锚闪」成功后用 Set Bool / 蓝图写成 true。
	 */
	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector InitializedKey;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
