// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_PauseMenuWidget.generated.h"

class UButton;

/**
 * 暂停界面
 *
 * 只负责"界面"，不负责暂停逻辑：
 *   打开/关闭菜单、暂停世界、切换输入模式全部由 ACS_PlayerController 管理，
 *   这里的按钮只是转发请求。这样做的好处是暂停状态只有一份，
 *   不会出现"界面关了但世界还停着"这类不一致。
 *
 * 蓝图要求（WBP_PauseMenu 继承本类）：
 *   两个按钮建议命名为 ContinueButton / MainMenuButton。
 *   用的是 BindWidgetOptional，名字对不上不会编译报错，但会打日志。
 */
UCLASS()
class CUBE_SKILL_API UCS_PauseMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 打开菜单时刷新一次（目前只做按钮健全性检查，留作以后扩展） */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void RefreshMenu();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** 在 Slate 建好之前重建布局（WBP 设计器里的旧样式会被替换） */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 奇幻风暂停面板：标题 + 继续 / 回主菜单按钮 */
	void BuildFantasyLayout();

	/** 是否用 C++ 重建奇幻风面板（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Pause|Style")
	bool bUseCppFantasyLayout = true;

	/** 布局是否已经建过（RebuildWidget 可能被多次调用） */
	bool bLayoutBuilt = false;

	/** 继续游戏 */
	UFUNCTION()
	void HandleContinueClicked();

	/** 回到主界面 */
	UFUNCTION()
	void HandleMainMenuClicked();

	/** 继续游戏按钮，控件名 ContinueButton */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ContinueButton;

	/** 回到主界面按钮，控件名 MainMenuButton */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> MainMenuButton;

	/** 首次打开时提示一次缺按钮，避免每帧刷屏 */
	bool bWarnedAboutMissingButtons = false;
};
