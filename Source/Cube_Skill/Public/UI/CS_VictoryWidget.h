// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_VictoryWidget.generated.h"

class UTextBlock;
class UButton;

/**
 * 胜利界面
 *
 * 只负责"界面"，不负责暂停 / 输入模式 / 切关：
 *   那些全部由 ACS_PlayerController::ShowVictoryUI 管理，
 *   和暂停菜单、帮助界面保持同一套状态机，不会出现
 *   "界面关了但世界还停着"这类不一致。
 *
 * 和 CS_HelpWidget 一样做成"纯 C++ 可跑"：
 *   没建 WBP 时自动搭一套默认布局（标题 + 文本 + 返回按钮），
 *   想换皮肤就在蓝图里继承本类、提供同名控件覆盖。
 *
 * 蓝图约定（WBP_Victory 继承本类时）：
 *   · TitleTextBlock    标题
 *   · MessageTextBlock  正文
 *   · ReturnButton      「返回主界面」按钮
 * 三个都是 BindWidgetOptional，名字对不上不会编译报错，会回落成默认样式。
 */
UCLASS()
class CUBE_SKILL_API UCS_VictoryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UCS_VictoryWidget(const FObjectInitializer& ObjectInitializer);

	/** 设置正文（方块弹出时把它的 VictoryMessage 传进来） */
	UFUNCTION(BlueprintCallable, Category = "CS|Victory")
	void SetMessageText(const FText& InText);

	/** 设置标题 */
	UFUNCTION(BlueprintCallable, Category = "CS|Victory")
	void SetTitleText(const FText& InText);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** 在 Slate 建好之前重建布局（WBP 设计器里的旧样式会被替换） */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 奇幻风结算面板：标题 + 正文 + 返回按钮 */
	void BuildFantasyLayout();

	/** 是否用 C++ 重建奇幻风面板（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Victory|Style")
	bool bUseCppFantasyLayout = true;

	/** 布局是否已经建过（RebuildWidget 可能被多次调用） */
	bool bLayoutBuilt = false;

	/** 纯 C++ 使用（WBP 没提供控件）时自动搭布局 */
	void BuildDefaultLayout();

	/** 「返回主界面」按钮回调 */
	UFUNCTION()
	void HandleReturnClicked();

	/** 标题控件，控件名 TitleTextBlock */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleTextBlock;

	/** 正文控件，控件名 MessageTextBlock */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MessageTextBlock;

	/** 返回按钮，控件名 ReturnButton */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ReturnButton;

	/** 默认标题（蓝图里可改） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Victory")
	FText TitleText;

	/** 默认正文（方块没传文案时用这个） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Victory")
	FText DefaultMessage;

private:
	/** 当前正文 */
	FText MessageText;
};
