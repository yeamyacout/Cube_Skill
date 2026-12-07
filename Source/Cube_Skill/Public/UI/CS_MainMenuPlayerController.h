#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "CS_MainMenuPlayerController.generated.h"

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

protected:
	virtual void BeginPlay() override;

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

private:
	/** 控件实例。用 UPROPERTY 持有：RemoveFromParent 之后不会被 GC 掉 */
	UPROPERTY()
	TObjectPtr<UCS_MainMenuWidget> MenuWidget;

	void SetupViewTarget();
	void CreateMenuWidget();
};
