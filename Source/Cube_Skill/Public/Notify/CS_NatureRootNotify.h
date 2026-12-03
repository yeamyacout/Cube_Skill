#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_NatureRootNotify.generated.h"

class ACS_NatureRootZone;

/** 自然扎根：某一帧触发，在玩家脚底生成预警区（延迟后由区 Actor 定身）。 */
UCLASS(meta = (DisplayName = "自然扎根"))
class CUBE_SKILL_API UCS_NatureRootNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 扎根区类；可填蓝图子类以便配 Niagara。留空用 C++ 基类。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureRoot")
	TSubclassOf<ACS_NatureRootZone> RootZoneClass;
};
