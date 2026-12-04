#include "Camera/CS_NatureFanCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

UCS_NatureFanCameraShake::UCS_NatureFanCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 扇飞是一次性推力，连中两次也只该震一次，别叠成持续抖动。
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CreateDefaultSubobject<UPerlinNoiseCameraShakePattern>(TEXT("ShakePattern"));

	// 比爆炸稍长一点：风压有个「推过去」的过程，不是瞬间砸完。
	Pattern->Duration = 0.30f;
	Pattern->BlendInTime = 0.02f;
	Pattern->BlendOutTime = 0.16f;

	// 水平位移压得比爆炸还大，竖向收小——风是横着推的。
	Pattern->LocationAmplitudeMultiplier = 1.f;
	Pattern->X.Amplitude = 12.f;
	Pattern->X.Frequency = 22.f;
	Pattern->Y.Amplitude = 12.f;
	Pattern->Y.Frequency = 20.f;
	Pattern->Z.Amplitude = 5.f;
	Pattern->Z.Frequency = 18.f;

	// 旋转只给一点，扇飞本身已经在推角色了，再大幅转视角会晕。
	Pattern->RotationAmplitudeMultiplier = 1.f;
	Pattern->Pitch.Amplitude = 3.f;
	Pattern->Pitch.Frequency = 18.f;
	Pattern->Yaw.Amplitude = 3.5f;
	Pattern->Yaw.Frequency = 16.f;
	Pattern->Roll.Amplitude = 2.5f;
	Pattern->Roll.Frequency = 15.f;

	Pattern->FOV.Amplitude = 2.f;
	Pattern->FOV.Frequency = 14.f;

	SetRootShakePattern(Pattern);
}
