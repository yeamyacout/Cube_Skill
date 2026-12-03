#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_NatureGasNotify.generated.h"

class ACS_NatureGasProjectile;

/** 从插槽直线射出毒气弹，瞄准玩家脚底。 */
UCLASS(meta = (DisplayName = "自然毒气投掷"))
class CUBE_SKILL_API UCS_NatureGasNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	UCS_NatureGasNotify();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|NatureGas")
	TSubclassOf<ACS_NatureGasProjectile> ProjectileClass;

	UPROPERTY(EditAnywhere, Category = "CS|NatureGas")
	FName SocketName = TEXT("hand_r");
};
