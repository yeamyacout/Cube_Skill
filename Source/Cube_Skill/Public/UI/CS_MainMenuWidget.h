#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "CS_MainMenuWidget.generated.h"

class ACS_MainMenuCube;
class UButton;
class UWidget;
class FActiveTimerHandle;

/**
 * 主菜单面板：开始游戏 / 退出游戏 + 拖拽方块区域
 *
 * 拖拽为什么写在 Widget 里而不是方块上：
 *   只有控件能收到鼠标事件。方块在世界里，它的碰撞在 UIOnly 输入模式下
 *   拿不到鼠标，所以必须由控件把"鼠标这次移动了多少"转给方块。
 *   方块本体只负责按位移旋转（见 ACS_MainMenuCube::ApplyDrag）。
 *
 * 三个易错点（都已在 .cpp 里处理，改动时别退回去）：
 *   1. 不能用 GetInputMouseDelta —— 在 UI 里它恒为 0，必须自己算帧间差
 *   2. 按住左键时 OnMouseEnter/Leave 不触发 —— 热区判定只在按下那一刻做一次
 *   3. 必须 CaptureMouse —— 否则鼠标移出热区拖拽就断了
 */
UCLASS()
class CUBE_SKILL_API UCS_MainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * 绑定要拖拽的方块
	 *
	 * 由 PlayerController 在 CreateWidget 之后调用。
	 * 用弱引用保存：关卡里方块被销毁（切关）时自动失效，不会野指针。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|MainMenu")
	void SetPreviewCube(ACS_MainMenuCube* InCube);

	/**
	 * 真正切到下一关。
	 * 点开始游戏时先不调它：等铁栅升起、镜头推到铁栅处，控制器再来调。
	 */
	void CommitStartTravel();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/**
	 * 布局完成后校正按钮的实际显示尺寸
	 *
	 * 为什么还要这一步：WBP 里按钮的尺寸由 CanvasPanel 的槽位和锚点决定，
	 * 只改控件自身的期望尺寸可能被布局压回去。这里等第一帧真正排完版，
	 * 量一下屏幕上的实际大小，不够就用渲染缩放补足，保证肉眼看到的是大按钮。
	 */
	EActiveTimerReturnType HandleEnsureButtonSize(double InCurrentTime, float InDeltaTime);

	/** 需要校正尺寸的按钮（弱引用：控件树自己持有它们） */
	TArray<TWeakObjectPtr<UButton>> MenuButtons;

	/** 主菜单上的「最终试炼」按钮（StartButton_1）：没通关时隐藏 */
	TWeakObjectPtr<UButton> TrialMenuButton;

	/** 尺寸校正计时器 */
	TSharedPtr<FActiveTimerHandle> SizeTimerHandle;

	/** 是否已经校正过 */
	bool bSizeAdjusted = false;

	/** 尺寸校正尝试次数：布局没跑完时多等几帧 */
	int32 SizeAttempts = 0;

	/** 是否已经把按钮槽位改到目标尺寸 */
	bool bLayoutForced = false;

	/** 是否已经加过标题「神骸魔方」 */
	bool bTitleAdded = false;

	/** 把标题加到主菜单根面板上（只在运行时，不写 WBP 资产） */
	void AddMenuTitle();

	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UFUNCTION()
	void HandleStartClicked();

	UFUNCTION()
	void HandleQuitClicked();

	/**
	 * 「开始游戏」按钮
	 *
	 * BindWidget 表示必须存在：WBP 里少一个同名按钮会在编译时报错，
	 * 比运行时空指针崩溃好定位得多。命名必须完全一致（区分大小写）。
	 */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> StartButton;

	/** 「退出游戏」按钮，命名要求同上 */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> QuitButton;

	/**
	 * 拖拽热区
	 *
	 * 只是范围标记，不需要挂任何事件：代码里用它的几何判断
	 * "按下这一刻鼠标是不是落在这里面"。
	 * 用 BindWidgetOptional，允许 WBP 里暂时不摆（那样就是全屏都能拖）。
	 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> DragArea;

	/** 点「开始游戏」要加载的关卡（短名即可，如 L_CursedPlateau3） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	FName StartLevelName = TEXT("L_CursedPlateau3");

	/**
	 * 点「最终试炼」按钮要加载的关卡
	 *
	 * 独立于 StartLevelName：主菜单上并排两个入口，
	 * 一个走正常流程、一个直接进试炼关。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	FName TrialLevelName = TEXT("TestMap");

	/**
	 * 进入最终试炼（给蓝图按钮的点击事件直接调用）
	 *
	 * 和「开始游戏」一样走带加载界面的 TravelToLevel，但不弹帮助界面
	 * （试炼关是直接开打的场景，弹帮助反而打断节奏）。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|MainMenu")
	void StartTrialLevel();

	/**
	 * 点「开始游戏」进关后是否自动弹出帮助界面
	 *
	 * 只在从主菜单开局时弹一次，换关卡 / 死亡复活都不会再弹，
	 * 避免反复打断玩家。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	bool bShowHelpOnStart = true;

	/**
	 * 开始游戏时是否清空存档进度
	 *
	 * 默认清空 = "新游戏"。如果以后要做「继续游戏」，把它关掉，
	 * 并通过 CS_GameInstance::HasPlayerState() 判断有没有存档可读。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|MainMenu")
	bool bResetProgressOnStart = true;

private:
	/** 拖拽的方块（弱引用，见 SetPreviewCube 注释） */
	TWeakObjectPtr<ACS_MainMenuCube> PreviewCube;

	/** 是否正在拖拽 */
	bool bDragging = false;

	/** 已经点过开始游戏。过场还没播完时再点一次不能再开一条。 */
	bool bStartCommitted = false;

	/** TravelToLevel 只走一次。过场结束和销毁可能撞在同一帧。 */
	bool bTravelStarted = false;

	/**
	 * 上一帧的鼠标屏幕坐标
	 *
	 * 用 FVector2f 而不是 FVector2D：GetScreenSpacePosition() 在 5.8 返回
	 * FDeprecateSlateVector2D（实质是 FVector2f），这样写不会有精度转换告警。
	 */
	FVector2f LastMousePos = FVector2f::ZeroVector;

	/** 判断某个屏幕坐标是否落在拖拽热区内；没配 DragArea 时视为全屏可拖 */
	bool IsInsideDragArea(const FVector2f& ScreenPos) const;
};
