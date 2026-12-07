#include "UI/CS_MainMenuCube.h"

#include "Components/StaticMeshComponent.h"

ACS_MainMenuCube::ACS_MainMenuCube()
{
	// 需要 Tick：闲置自转是持续行为。放在 Actor 上而不是 Widget 的 NativeTick，
	// 因为 UUserWidget 默认被判定为"不需要原生 Tick"，NativeTick 常常根本不跑。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	CubeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CubeMesh"));
	SetRootComponent(CubeMesh);

	// 主菜单只需要看，不需要挡人（这里本来也没有 Pawn）
	CubeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CubeMesh->SetGenerateOverlapEvents(false);
}

void ACS_MainMenuCube::BeginPlay()
{
	Super::BeginPlay();

	// 记录初始朝向：ResetRotation 要靠它回去
	InitialRotation = GetActorRotation();
}

void ACS_MainMenuCube::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 拖过之后永久停止自转；拖拽过程中也要停，否则手感和自转打架
	if (bDragging || bHasBeenDragged || FMath::IsNearlyZero(IdleSpinSpeed))
	{
		return;
	}

	AddActorWorldRotation(FRotator(0.f, IdleSpinSpeed * DeltaSeconds, 0.f));
}

void ACS_MainMenuCube::ApplyDrag(const FVector2D& ScreenDelta)
{
	if (ScreenDelta.IsNearlyZero())
	{
		return;
	}

	// 水平拖 → 绕竖轴转（Yaw）：往右拖，方块正面往右转
	//
	// 这里必须取负。绕世界 Z 正向旋转会把朝向镜头的那个面（-X 方向）
	// 推向屏幕左侧（-Y），视觉上就是"往右拖却往左转"。
	const float YawDelta = -static_cast<float>(ScreenDelta.X) * YawSensitivity;

	// 垂直拖 → 头部朝自己倒（Pitch）。往上拖时方块顶部向后仰，
	// 相当于绕自身右轴负向转，所以取负。
	const float RawPitchDelta = -static_cast<float>(ScreenDelta.Y) * PitchSensitivity;

	// 先算钳制后的总值，再取"这次实际被允许的增量"。
	// 直接 Clamp 增量是不行的：到顶之后继续拖，松手再往回拖会有一小段"空转"。
	const float NewPitch = FMath::Clamp(AccumulatedPitch + RawPitchDelta, -MaxPitch, MaxPitch);
	const float AppliedPitchDelta = NewPitch - AccumulatedPitch;
	AccumulatedPitch = NewPitch;

	if (FMath::IsNearlyZero(YawDelta) && FMath::IsNearlyZero(AppliedPitchDelta))
	{
		return;
	}

	// 不能直接用 AddActorWorldRotation(FRotator(Pitch, Yaw, 0))：那是"两个角分量
	// 各绕世界轴转"，Yaw 转到 90° 之后世界 Y 轴已经不是方块的左右方向了，
	// 往上拖会变成绕前后轴翻转，视角会歪掉。
	//
	// 正确做法是分开复合：
	//   · Yaw 绕世界竖轴（左乘）—— 竖轴永远是屏幕竖直方向，转起来像转展示台
	//   · Pitch 绕方块自身右轴（右乘）—— 无论 Yaw 转到哪，倾斜方向都符合直觉
	FQuat NewQuat = GetActorQuat();
	NewQuat = FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDelta)) * NewQuat;
	NewQuat = NewQuat * FQuat(FVector::RightVector, FMath::DegreesToRadians(AppliedPitchDelta));
	SetActorRotation(NewQuat);
}

void ACS_MainMenuCube::SetDragging(bool bInDragging)
{
	bDragging = bInDragging;

	// 一按下就算"用户动过了"：之后松手也不再自转
	if (bInDragging)
	{
		bHasBeenDragged = true;
	}
}

void ACS_MainMenuCube::ResetRotation()
{
	SetActorRotation(InitialRotation);
	AccumulatedPitch = 0.f;

	// 恢复展示状态，自转重新生效
	bHasBeenDragged = false;
	bDragging = false;
}
