#pragma once

#include "CoreMinimal.h"
#include "AI/CS_LightningAnchorTeleport.h"
#include "BehaviorTree/BTTaskNode.h"
#include "CS_BTTask_TeleportToAnchor.generated.h"

class UNiagaraSystem;

/**
 * 雷电敌人裸瞬移（天雷后回锚等）。
 * 带消失/出现动画的锚闪请用 PlayMontage + 锚闪 Notify。
 */
UCLASS()
class CUBE_SKILL_API UCS_BTTask_TeleportToAnchor : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UCS_BTTask_TeleportToAnchor();

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	ECS_LightningTeleportMode Mode = ECS_LightningTeleportMode::RandomOther;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector CurrentAnchorIndexKey;

	/** 瞬移成功后清掉「必须换锚」标记。锚闪 Montage 流程请关掉，改用「改黑板」。 */
	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	FBlackboardKeySelector MustBlinkKey;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning")
	bool bClearMustBlinkOnSuccess = false;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning|Path", meta = (ClampMin = "0.0"))
	float PathDamage = 25.f;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning|Path", meta = (ClampMin = "1.0", Units = "cm"))
	float PathRadius = 120.f;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning|Path")
	TObjectPtr<UNiagaraSystem> PathFX;

	UPROPERTY(EditAnywhere, Category = "CS|Lightning|Path", meta = (ClampMin = "0.05", Units = "s"))
	float PathFXDuration = 1.5f;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
