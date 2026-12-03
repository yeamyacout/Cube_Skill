#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_LightningMeleePulseNotify.generated.h"

class ACS_LightningMeleePulseActor;

/** 蒙太奇帧：在敌人中心生成短时扩张雷电脉冲。 */
UCLASS()
class CUBE_SKILL_API UCS_LightningMeleePulseNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|LightningPulse")
	TSubclassOf<ACS_LightningMeleePulseActor> PulseActorClass;
};
