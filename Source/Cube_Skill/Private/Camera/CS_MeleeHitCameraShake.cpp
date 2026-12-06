#include "Camera/CS_MeleeHitCameraShake.h"

#include "Shakes/PerlinNoiseCameraShakePattern.h"

UCS_MeleeHitCameraShake::UCS_MeleeHitCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 小怪围攻时会被连续打中，叠着播会糊成一片持续抖动。
	// 只留最新一次：每次挨打都是「重新震一下」，读得出挨了几下。
	bSingleInstance = true;

	UPerlinNoiseCameraShakePattern* Pattern = CreateDefaultSubobject<UPerlinNoiseCameraShakePattern>(TEXT("ShakePattern"));

	// 比火墙爆炸(0.32s)短一截：小怪一刀的份量，不该有余韵。
	Pattern->Duration = 0.18f;
	Pattern->BlendInTime = 0.01f;
	Pattern->BlendOutTime = 0.12f;

	// 位移取爆炸的一半左右——够让画面「顿一下」，又不至于晃到看不清敌人。
	Pattern->LocationAmplitudeMultiplier = 1.f;
	Pattern->X.Amplitude = 5.f;
	Pattern->X.Frequency = 38.f;
	Pattern->Y.Amplitude = 5.f;
	Pattern->Y.Frequency = 34.f;
	// Z 略大：近战是从侧面推过来，竖向的顿感更明显。
	Pattern->Z.Amplitude = 6.f;
	Pattern->Z.Frequency = 30.f;

	// 旋转只给很小一点。Roll 超过 2 度在连续挨打时会晕。
	Pattern->RotationAmplitudeMultiplier = 1.f;
	Pattern->Pitch.Amplitude = 2.5f;
	Pattern->Pitch.Frequency = 28.f;
	Pattern->Yaw.Amplitude = 2.f;
	Pattern->Yaw.Frequency = 24.f;
	Pattern->Roll.Amplitude = 1.2f;
	Pattern->Roll.Frequency = 20.f;

	Pattern->FOV.Amplitude = 1.f;
	Pattern->FOV.Frequency = 18.f;

	SetRootShakePattern(Pattern);
}
