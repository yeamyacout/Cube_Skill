#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "CS_PoisonTickCameraShake.generated.h"

/**
 * 玩家中毒每次跳伤时的镜头晃动。
 *
 * 定位是「最闷的一档」：中毒是慢慢掉血的，不该像挨一刀那样顿一下，
 * 也不该像地刺那样整块地面拱起来。
 * 所以振幅压到近战的一半以下、频率全部降到 10 以下，
 * Roll 反而给得比 Pitch 大——横向的轻微摇晃才是「眼前发花、站不稳」的感觉。
 *
 * 毒气区 0.5s 一跳，配合 bSingleInstance：每次跳伤重新起一次，
 * 读得出「又掉了一次血」，而不是糊成持续的抖。
 */
UCLASS()
class CUBE_SKILL_API UCS_PoisonTickCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UCS_PoisonTickCameraShake(const FObjectInitializer& ObjectInitializer);
};
