#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "CS_NatureFanCameraShake.generated.h"

/**
 * 自然扇飞命中时的镜头震动。
 *
 * 手感定位：风压从正面推过来，所以水平位移大、竖向弱，频率居中。
 * 比火墙爆炸慢一点（那是钝击），比雷电脉冲慢得多（那是发麻），
 * 介于两者之间才有「被一整片风压顶了一下」的感觉。
 */
UCLASS()
class CUBE_SKILL_API UCS_NatureFanCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UCS_NatureFanCameraShake(const FObjectInitializer& ObjectInitializer);
};
