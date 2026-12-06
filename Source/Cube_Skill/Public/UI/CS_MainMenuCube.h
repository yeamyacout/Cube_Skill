#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_MainMenuCube.generated.h"

class UStaticMeshComponent;

/**
 * 主菜单里可以用鼠标左键拖拽旋转的 3D 方块
 *
 * 为什么做成世界里的 Actor 而不是 UMG 控件：
 *   项目里 Content/UI/CubeModel/立方体 本身就是 StaticMesh，
 *   直接摆在关卡里用真 3D + 光照渲染，比拼 SceneCapture 到 RenderTarget
 *   再贴到 Image 上少一整条链路，还能吃到 Lumen / 后处理。
 *
 * 职责边界：
 *   - 本类只管「怎么转」，不知道鼠标在哪
 *   - 鼠标位移由 UCS_MainMenuWidget 算出后调 ApplyDrag 传进来
 *   这样拖拽热区可以随便调（改控件位置即可），不用动这里的代码。
 */
UCLASS()
class CUBE_SKILL_API ACS_MainMenuCube : public AActor
{
	GENERATED_BODY()

public:
	ACS_MainMenuCube();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/**
	 * 应用一次拖拽位移
	 *
	 * @param ScreenDelta 这次鼠标相对上一帧的屏幕像素位移
	 *
	 * 只在这里转 Actor，不动相对变换，所以俯仰限制的累积值也由本类维护。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|MainMenu")
	void ApplyDrag(const FVector2D& ScreenDelta);

	/**
	 * 开始 / 结束拖拽
	 *
	 * 一旦被拖过，闲置自转就永久关掉（见 bHasBeenDragged）：
	 * 用户主动摆正了角度，再让它自己飘走会很烦。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|MainMenu")
	void SetDragging(bool bInDragging);

	UFUNCTION(BlueprintPure, Category = "CS|MainMenu")
	bool IsDragging() const { return bDragging; }

	/** 回到初始朝向并重置俯仰累积（标题界面点"开始游戏"后无需调用，留着给重开用） */
	UFUNCTION(BlueprintCallable, Category = "CS|MainMenu")
	void ResetRotation();

protected:
	/** 方块网格；默认不填，在蓝图子类里指定 Static Mesh */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|MainMenu")
	TObjectPtr<UStaticMeshComponent> CubeMesh;

	/**
	 * 无人操作时的自转速度（度/秒）
	 *
	 * 主菜单静止不动会显得很死，慢速自转能让人一眼看出这是个能转的物体。
	 * 设 0 就完全静止。
	 *
	 * 注意：只在「用户还没动过」时生效。第一次拖拽之后永久停止。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MainMenu|Rotation", meta = (ClampMin = "0.0", Units = "deg/s", DisplayName = "闲置自转速度"))
	float IdleSpinSpeed = 30.f;

	/** 水平拖拽灵敏度（度 / 像素）。值越大越跟手，也越容易转过头 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MainMenu|Rotation", meta = (ClampMin = "0.01", DisplayName = "水平灵敏度"))
	float YawSensitivity = 0.5f;

	/** 垂直拖拽灵敏度（度 / 像素） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MainMenu|Rotation", meta = (ClampMin = "0.01", DisplayName = "垂直灵敏度"))
	float PitchSensitivity = 0.3f;

	/**
	 * 俯仰上限（度）
	 *
	 * 不钳制的话上下拖可以一路翻到倒立，方块背面朝上很难看，
	 * 也会让人分不清"当前正面是哪一面"。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MainMenu|Rotation", meta = (ClampMin = "0.0", ClampMax = "89.0", Units = "deg", DisplayName = "俯仰上限"))
	float MaxPitch = 60.f;

private:
	/** 是否正在被拖拽 */
	bool bDragging = false;

	/**
	 * 用户是否已经拖过方块
	 *
	 * 置为 true 后闲置自转永久停止：用户主动摆正了角度，
	 * 松手又被自转带走会显得"不听话"。
	 * ResetRotation 会把它清回 false，恢复展示状态的自转。
	 */
	bool bHasBeenDragged = false;

	/**
	 * 累积的俯仰角（度）
	 *
	 * 必须自己记，不能用 GetActorRotation().Pitch 反推：
	 * Yaw 转到 90° 之后 Actor 的欧拉角会出现万向锁，
	 * Pitch 的读数不再等于"相对初始姿态的俯仰量"，钳制就会失效。
	 */
	float AccumulatedPitch = 0.f;

	/** 构造时记录的初始朝向，ResetRotation 用 */
	FRotator InitialRotation = FRotator::ZeroRotator;
};
