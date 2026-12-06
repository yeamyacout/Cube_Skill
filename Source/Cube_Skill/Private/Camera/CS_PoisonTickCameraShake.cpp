#include "Camera/CS_PoisonTickCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

UCS_PoisonTickCameraShake::UCS_PoisonTickCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 毒气 0.5s 一跳，叠着播会变成持续的抖，分不清又掉了一次血。
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CreateDefaultSubobject<UPerlinNoiseCameraShakePattern>(TEXT("ShakePattern"));

	// 比近战(0.18s)长一倍多：中毒是「一阵发晕」，不是被打了一下。
	// 但也不能超过跳伤间隔，否则下一次跳动前还没收住。
	Pattern->Duration = 0.4f;
	Pattern->BlendInTime = 0.06f;
	Pattern->BlendOutTime = 0.25f;

	// 位移只有近战的一半左右：掉血是确定的，但冲击感要弱。
	// 频率全部压到 10 以下——低频大周期的摆动才显得「发闷」。
	Pattern->LocationAmplitudeMultiplier = 1.f;
	Pattern->X.Amplitude = 2.5f;
	Pattern->X.Frequency = 9.f;
	Pattern->Y.Amplitude = 2.5f;
	Pattern->Y.Frequency = 8.f;
	// Z 略大一点：毒气贴地，画面轻微上下沉浮
	Pattern->Z.Amplitude = 3.5f;
	Pattern->Z.Frequency = 7.f;

	// Roll 故意大于 Pitch：横向歪头才是「中毒发晕」，前后点头会像被撞。
	Pattern->RotationAmplitudeMultiplier = 1.f;
	Pattern->Pitch.Amplitude = 1.2f;
	Pattern->Pitch.Frequency = 7.f;
	Pattern->Yaw.Amplitude = 1.f;
	Pattern->Yaw.Frequency = 6.f;
	Pattern->Roll.Amplitude = 2.2f;
	Pattern->Roll.Frequency = 5.f;

	// 极轻的 FOV 呼吸，配合发晕
	Pattern->FOV.Amplitude = 0.6f;
	Pattern->FOV.Frequency = 5.f;

	SetRootShakePattern(Pattern);
}
