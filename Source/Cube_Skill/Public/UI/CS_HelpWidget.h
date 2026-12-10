// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_HelpWidget.generated.h"

class UTextBlock;
class UScrollBox;
class UVerticalBox;

/**
 * 帮助面板的一条内容：小标题 + 正文
 *
 * 用结构体数组而不是一整段字符串：
 *   策划在蓝图里能逐条增删、单条改字，不用跟一大坨换行文本较劲。
 */
USTRUCT(BlueprintType)
struct FCSHelpSection
{
	GENERATED_BODY()

	/** 条目标题，留空就只显示正文 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Help")
	FText Title;

	/** 条目正文 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Help", meta = (MultiLine = true))
	FText Body;
};

/**
 * 帮助界面（P 键开关）
 *
 * 和 CS_InteractPromptWidget 一样做成"纯 C++ 自建布局"：
 *   开局没有任何 WBP 资产也能用，代码里的默认文案直接能看；
 *   想换皮肤就在蓝图里继承本类、提供同名控件（BindWidgetOptional）覆盖。
 *
 * 它只负责显示，不负责暂停：
 *   打开 / 关闭、暂停世界、输入模式全部由 ACS_PlayerController 管，
 *   这样"世界是否暂停"只有一份状态，不会出现界面关了世界还停着的情况。
 */
UCLASS()
class CUBE_SKILL_API UCS_HelpWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UCS_HelpWidget(const FObjectInitializer& ObjectInitializer);

	/** 整体替换帮助内容（传空数组等于恢复代码内置的默认文案） */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void SetSections(const TArray<FCSHelpSection>& InSections);

	/** 追加一条内容 */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void AddSection(const FCSHelpSection& Section);

	/** 按当前 Sections 重建文字列表 */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void RefreshContent();

protected:
	virtual void NativeConstruct() override;

	/** 在 Slate 建好之前重建布局（WBP 设计器里的旧样式会被替换） */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 奇幻风面板：标题 + 滚动条目 + 底部关闭提示 */
	void BuildFantasyLayout();

	/** 纯 C++ 使用（WBP 没提供控件）时自动搭布局 */
	void BuildDefaultLayout();

	/** 是否用 C++ 重建奇幻风面板（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Help|Style")
	bool bUseCppFantasyLayout = true;

	/** 布局是否已经建过（RebuildWidget 可能被多次调用） */
	bool bLayoutBuilt = false;

	/**
	 * 代码内置的默认文案
	 *
	 * 放在构造函数里初始化 Sections，做 WBP 子类时会被继承下来，
	 * 策划直接在蓝图里看到现成内容再改，不用回代码里找。
	 */
	static TArray<FCSHelpSection> MakeDefaultSections();

	/** 帮助条目；留空时刷新会用 MakeDefaultSections() 兜底 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Help")
	TArray<FCSHelpSection> Sections;

	/** 面板标题文字，控件名 TitleTextBlock */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleTextBlock;

	/** 滚动区，控件名 ContentScrollBox；缺省时由 BuildDefaultLayout 创建 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> ContentScrollBox;

	/** 条目容器，控件名 ContentBox；缺省时由 BuildDefaultLayout 创建 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> ContentBox;
};
