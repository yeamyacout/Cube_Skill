#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "CS_LightningMeleePulseCameraShake.generated.h"

/**
 * 雷电近战脉冲的镜头震动。
 *
 * 和火墙爆炸震动的区别：更短、频率更高、位移更小。
 * 爆炸是「一次钝击」，电流是「高频发麻」，
 * 所以靠抬频率 + 压振幅来区分手感，而不是单纯调小 Scale。
 */
UCLASS()
class CUBE_SKILL_API UCS_LightningMeleePulseCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UCS_LightningMeleePulseCameraShake(const FObjectInitializer& ObjectInitializer);
};
