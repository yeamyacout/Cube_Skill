#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "CS_BTTask_UpdateNatureBlackboard.generated.h"

/**
 * 毒区计数的瞬间改键；放置与清除都走这一处，避免各处直接写黑板。
 *
 * 小怪不再走黑板计数（改为小怪身上打 SporeMinion 标记、现数场上存活数），
 * 所以这里只保留毒区两个操作。
 */
UENUM(BlueprintType)
enum class ECS_NatureBlackboardOp : uint8
{
	// 枚举必须有 0 项，否则 UHT 报"does not have a 0 entry"（默认初始化要用）。
	None = 0 UMETA(Hidden, DisplayName = "无操作"),
	// 显式保留旧序号：BT_Natch 里已序列化的节点存的是 2，改成 1 会让已有的毒区节点变成别的操作。
	PlaceGas = 2 UMETA(DisplayName = "放置毒区"),
	ClearOneGas = 3 UMETA(DisplayName = "清除一块毒区"),
};

UCLASS()
class CUBE_SKILL_API UCS_BTTask_UpdateNatureBlackboard : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UCS_BTTask_UpdateNatureBlackboard();

	UPROPERTY(EditAnywhere, Category = "CS|Blackboard")
	ECS_NatureBlackboardOp Operation = ECS_NatureBlackboardOp::None;

	UPROPERTY(EditAnywhere, Category = "CS|Blackboard")
	FBlackboardKeySelector GasZoneCountKey;

	/** 场上毒区上限。 */
	UPROPERTY(EditAnywhere, Category = "CS|Blackboard", meta = (ClampMin = "0"))
	int32 MaxGasZones = 2;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
