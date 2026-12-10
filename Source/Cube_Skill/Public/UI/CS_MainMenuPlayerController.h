#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "CS_MainMenuPlayerController.generated.h"

class AActor;
class ACS_MainMenuCube;
class ACameraActor;
class UCS_MainMenuWidget;

/**
 * 主菜单专用 PlayerController
 *
 * 为什么这几步必须写在 C++ 里而不是蓝图连节点：
 *   主菜单 GameMode 不生成 Pawn（DefaultPawnClass = None），
 *   而 PlayerController 在没有 Pawn 时会退化成用自己的位置当 ViewTarget，
 *   结果就是"进关卡一片纯黑"。手动 SetViewTarget 到关卡相机的这一步，
 *   顺序一旦排错（例如先 AddToViewport 再设 ViewTarget、忘了 ShowMouseCursor）
 *   排查起来非常费时。写成 C++ 一次性做对，蓝图那边只要指定两个类就行。
 *
 * 使用方式：
 *   1. 建 BP_MainMenuPC，父类选本类
 *   2. 在 BP_MainMenuPC 的类默认值里指定 MainMenuWidgetClass / CameraActorClass
 *   3. 关卡 World Settings 的 GameMode Override 指向主菜单 GameMode，
 *      该 GameMode 的 Player Controller Class 指向 BP_MainMenuPC
 */
UCLASS()
class CUBE_SKILL_API ACS_MainMenuPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ACS_MainMenuPlayerController();

	/**
	 * 点「开始游戏」后的过场：铁栅升起的同时镜头往前推。
	 * 镜头走到铁栅原来的位置，同一帧切关，中间不停。
	 * 找不到铁栅或镜头时返回 false，调用方应立刻切关。
	 */
	bool PlayStartGateSequence(UCS_MainMenuWidget* Widget);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 主菜单控件类（BP 里指定 WBP_MainMenu） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	TSubclassOf<UCS_MainMenuWidget> MainMenuWidgetClass;

	/**
	 * 关卡相机类
	 *
	 * 默认按 ACameraActor 查找关卡里的第一个相机。
	 * 如果你的相机是别的类（或有多台要指定具体一台），在这里改。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	TSubclassOf<ACameraActor> CameraActorClass;

	/**
	 * 要拖拽的方块类
	 *
	 * 留空则按 ACS_MainMenuCube 查找关卡里的第一个。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	TSubclassOf<ACS_MainMenuCube> PreviewCubeClass;

	/**
	 * 要升起的铁栅身上的 Tag。
	 * 不用大纲名字：打包后 ActorLabel 不存在，Tag 会跟着关卡走。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu|开场")
	FName GrateActorTag = TEXT("MainMenuGrate");

	/** 铁栅升起用时（秒）。和镜头同时开始，升到位后停在上面。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu|开场", meta = (ClampMin = "0.0", Units = "s"))
	float GrateRiseSeconds = 1.8f;

	/**
	 * 铁栅升起高度（厘米）。0 表示按网格自身高度抬，刚好让门洞让开。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu|开场", meta = (ClampMin = "0.0", Units = "cm"))
	float GrateRiseDistance = 0.f;

	/** 镜头推到铁栅处用时（秒）。和铁栅同时开始，匀速，走到就切关。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu|开场", meta = (ClampMin = "0.0", Units = "s"))
	float CameraMoveSeconds = 2.4f;

private:
	/** 控件实例。用 UPROPERTY 持有：RemoveFromParent 之后不会被 GC 掉 */
	UPROPERTY()
	TObjectPtr<UCS_MainMenuWidget> MenuWidget;

	void SetupViewTarget();
	void CreateMenuWidget();
	void AdvanceStartGateSequence(float DeltaSeconds);
	AActor* FindTaggedGrate() const;
	AActor* ResolveMenuCamera() const;

	enum class EStartGatePhase : uint8
	{
		None,
		RaiseGrate,
	};

	EStartGatePhase StartGatePhase = EStartGatePhase::None;
	float StartGatePhaseTime = 0.f;
	bool bStartGateTravelRequested = false;

	/** 铁栅和镜头都是关卡里的 Actor，用 UPROPERTY 托住，过场中途不会被 GC */
	UPROPERTY()
	TObjectPtr<AActor> StartGateGrate;

	UPROPERTY()
	TObjectPtr<AActor> StartGateCamera;

	FVector GrateRiseFrom = FVector::ZeroVector;
	FVector GrateRiseTo = FVector::ZeroVector;
	FVector CameraMoveFrom = FVector::ZeroVector;
	FVector CameraMoveTo = FVector::ZeroVector;
};
