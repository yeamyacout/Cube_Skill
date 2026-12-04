#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "CS_NatureSpikeCameraShake.generated.h"

/**
 * 自然地刺破土而出的镜头震动。
 *
 * 手感定位：地面整片拱起来，所以是低频 + 竖向大位移。
 * 低频是这个震动的核心——频率高了会变成「电」，而地裂应该是沉的、闷的。
 */
UCLASS()
class CUBE_SKILL_API UCS_NatureSpikeCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UCS_NatureSpikeCameraShake(const FObjectInitializer& ObjectInitializer);
};
