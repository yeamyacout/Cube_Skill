#include "Camera/CS_NatureSpikeCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

UCS_NatureSpikeCameraShake::UCS_NatureSpikeCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 一排地刺是连续破土，只该有一次「地面被顶起来」的整体震动。
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CreateDefaultSubobject<UPerlinNoiseCameraShakePattern>(TEXT("ShakePattern"));

	// 四个震动里最长的一个：土块翻起来有余韵，收得太快就变轻了。
	Pattern->Duration = 0.45f;
	Pattern->BlendInTime = 0.03f;
	Pattern->BlendOutTime = 0.25f;

	// 竖向位移远大于水平——这是它和「爆炸/风压」最大的区别。
	Pattern->LocationAmplitudeMultiplier = 1.f;
	Pattern->X.Amplitude = 6.f;
	Pattern->X.Frequency = 11.f;
	Pattern->Y.Amplitude = 6.f;
	Pattern->Y.Frequency = 10.f;
	Pattern->Z.Amplitude = 16.f;
	Pattern->Z.Frequency = 12.f;

	// 低频小幅旋转，配合竖向位移表达「地面在拱」。
	Pattern->RotationAmplitudeMultiplier = 1.f;
	Pattern->Pitch.Amplitude = 4.f;
	Pattern->Pitch.Frequency = 10.f;
	Pattern->Yaw.Amplitude = 3.f;
	Pattern->Yaw.Frequency = 9.f;
	Pattern->Roll.Amplitude = 3.f;
	Pattern->Roll.Frequency = 8.f;

	Pattern->FOV.Amplitude = 1.5f;
	Pattern->FOV.Frequency = 8.f;

	SetRootShakePattern(Pattern);
}
