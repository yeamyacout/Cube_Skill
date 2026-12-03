#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "CS_BTTask_OrbitAroundTarget.generated.h"

/** 持续围圈：超前点沿环平滑推移；换向用方向插值，避免顺/逆瞬间对倒。 */
struct FCS_OrbitAroundTargetMemory
{
	/** 当前实际绕行方向，-1～1，可平滑穿过 0。 */
	float OrbitDir = 0.f;

	/** 希望达到的绕行方向，±1。 */
	float TargetDir = 0.f;

	float TimeSinceRepath = 0.f;
	float StuckTimer = 0.f;
	float SideChangeCooldown = 0.f;
	FVector LastGoal = FVector::ZeroVector;
	bool bHasLastGoal = false;
};

UCLASS()
class CUBE_SKILL_API UCS_BTTask_OrbitAroundTarget : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UCS_BTTask_OrbitAroundTarget();

	UPROPERTY(EditAnywhere, Category = "CS|Orbit")
	FBlackboardKeySelector TargetKey;

	/** 理想绕行半径。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit", meta = (ClampMin = "50.0"))
	float OrbitRadius = 750.f;

	/** 目标点沿环超前的弧长；越大路径段越长，越不容易到点刹车。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit", meta = (ClampMin = "50.0"))
	float OrbitLeadDistance = 450.f;

	/** 多久重算一次超前点并可能改寻路。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit", meta = (ClampMin = "0.05"))
	float RepathInterval = 0.2f;

	/** 新目标相对上次移动超过这个距离才重新 RequestMove，减少无意义重寻路。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit", meta = (ClampMin = "1.0"))
	float RepathMinDelta = 60.f;

	/** 交给 PathFollowing 的接受半径；保持偏小，真正「到点」靠超前点不断前移来避免。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit", meta = (ClampMin = "1.0"))
	float AcceptanceRadius = 60.f;

	/** 顺↔逆切换时 OrbitDir 插值速度；越小掉头越柔。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit|Reverse", meta = (ClampMin = "0.1"))
	float ReverseInterpSpeed = 1.6f;

	/** 判定卡住前，低速持续这么久才请求换向。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit|Reverse", meta = (ClampMin = "0.0"))
	float StuckTimeBeforeReverse = 0.7f;

	/** 水平速率低于此视为可能卡住（cm/s）。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit|Reverse", meta = (ClampMin = "0.0"))
	float StuckSpeedThreshold = 40.f;

	/** 两次换向请求的最小间隔，防止来回抽。 */
	UPROPERTY(EditAnywhere, Category = "CS|Orbit|Reverse", meta = (ClampMin = "0.0"))
	float MinTimeBetweenReverses = 1.25f;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FCS_OrbitAroundTargetMemory); }

private:
	bool UpdateOrbitMove(UBehaviorTreeComponent& OwnerComp, FCS_OrbitAroundTargetMemory& Memory,
		float DeltaSeconds, bool bForceRepath) const;

	void RequestReverse(FCS_OrbitAroundTargetMemory& Memory) const;
};
