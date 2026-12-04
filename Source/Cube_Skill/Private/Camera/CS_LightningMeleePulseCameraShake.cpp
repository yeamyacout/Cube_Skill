#include "Camera/CS_LightningMeleePulseCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

UCS_LightningMeleePulseCameraShake::UCS_LightningMeleePulseCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 近战脉冲范围小、频率高，叠着播只会糊成一片，所以只留最新一次。
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CreateDefaultSubobject<UPerlinNoiseCameraShakePattern>(TEXT("ShakePattern"));

	// 比火墙爆炸短一截：电流是一下麻过去，不该有余韵。
	Pattern->Duration = 0.22f;
	Pattern->BlendInTime = 0.02f;
	Pattern->BlendOutTime = 0.14f;

	// 位移压小、频率抬高——高频小幅才是「发麻」，大幅低频会变成爆炸。
	Pattern->LocationAmplitudeMultiplier = 1.f;
	Pattern->X.Amplitude = 7.f;
	Pattern->X.Frequency = 85.f;
	Pattern->Y.Amplitude = 7.f;
	Pattern->Y.Frequency = 78.f;
	// Z 稍大一点：电流往身上窜，竖向抖动最容易被察觉。
	Pattern->Z.Amplitude = 9.f;
	Pattern->Z.Frequency = 72.f;

	// 旋转抖动比位移更能表达「麻」，但 Roll 大了会晕，所以只给 2 度。
	Pattern->RotationAmplitudeMultiplier = 1.f;
	Pattern->Pitch.Amplitude = 5.f;
	Pattern->Pitch.Frequency = 75.f;
	Pattern->Yaw.Amplitude = 4.5f;
	Pattern->Yaw.Frequency = 68.f;
	Pattern->Roll.Amplitude = 2.f;
	Pattern->Roll.Frequency = 60.f;

	Pattern->FOV.Amplitude = 1.5f;
	Pattern->FOV.Frequency = 50.f;

	SetRootShakePattern(Pattern);
}
