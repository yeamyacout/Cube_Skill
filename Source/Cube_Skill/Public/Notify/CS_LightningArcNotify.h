#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_LightningArcNotify.generated.h"

class ACS_LightningArcProjectile;

/** 蒙太奇帧：从插槽生成电弧球，朝玩家胸口方向发射。 */
UCLASS()
class CUBE_SKILL_API UCS_LightningArcNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|LightningArc")
	TSubclassOf<ACS_LightningArcProjectile> ProjectileClass;

	UPROPERTY(EditAnywhere, Category = "CS|LightningArc")
	FName SocketName = TEXT("hand_r");

	/** 瞄准点相对玩家胶囊半高的比例，0.5 ≈ 胸口。 */
	UPROPERTY(EditAnywhere, Category = "CS|LightningArc", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ChestHeightScale = 0.5f;
};
