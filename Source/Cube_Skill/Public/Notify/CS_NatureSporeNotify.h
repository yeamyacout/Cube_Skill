#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_NatureSporeNotify.generated.h"

class ACS_NatureSummonCircle;
class APawn;

/** 动画点：在身前落点生成一座召唤阵（一阵一只，满员跳过）。 */
UCLASS(meta = (DisplayName = "自然孢子召唤"))
class CUBE_SKILL_API UCS_NatureSporeNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	UCS_NatureSporeNotify();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|Spore")
	TSubclassOf<ACS_NatureSummonCircle> SummonCircleClass;

	/** 可空；空则用召唤阵 DefaultMinionClass（默认 BP_Enemy2）。 */
	UPROPERTY(EditAnywhere, Category = "CS|Spore")
	TSubclassOf<APawn> MinionClass;

	/** 相对施法者前方落点（cm）。 */
	UPROPERTY(EditAnywhere, Category = "CS|Spore", meta = (ClampMin = "0.0", Units = "cm"))
	float ForwardOffset = 250.f;
};
