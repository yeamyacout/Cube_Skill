#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "CS_MeleeHitCameraShake.generated.h"

/**
 * 普通小怪近战打中玩家的镜头震动。
 *
 * 定位是「最轻的一档」：小怪挥刀不该和火墙爆炸、天雷落地一个力度，
 * 否则玩家分不清哪个伤害更重。所以时长压到爆炸的一半、振幅也砍掉一半，
 * 只保留一次干脆的「被推了一下」的感觉。
 */
UCLASS()
class CUBE_SKILL_API UCS_MeleeHitCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UCS_MeleeHitCameraShake(const FObjectInitializer& ObjectInitializer);
};
