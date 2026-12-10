// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_AbilityTipWidget.generated.h"

class UCS_CubeAbilityDataAsset;
class UTextBlock;
class UImage;
class UWidget;
class UBorder;
class USizeBox;
class UVerticalBox;

/**
 * 能力说明界面
 *
 * 拾取能力后弹出来告诉玩家这个能力怎么用。
 *
 * 为什么改成模态（暂停 + 鼠标 + P 关闭）：
 *   以前是"不暂停、Tab 关闭"，但提示出现时鼠标仍是锁定/隐藏的，
 *   界面却让人点按钮，操作上自相矛盾。现在统一成和暂停菜单一样的模态：
 *   世界暂停、显示鼠标、键盘焦点在卡片上，任意键或点任意处关闭。
 *
 * 内容怎么定：
 *   蓝图里放几个 TextBlock / Image，变量名对上（TitleText / DescText / IconImage），
 *   本类会自动填数据。默认会用 C++ 重建一套奇幻风卡片（bUseCppFantasyLayout），
 *   想完全用设计器的布局就把这个开关关掉。
 */
UCLASS()
class CUBE_SKILL_API UCS_AbilityTipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * 设置要展示的能力
	 *
	 * 必须在 AddToViewport 之前调用，否则 NativeConstruct 里已经按空数据处理过一次。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void SetAbility(UCS_CubeAbilityDataAsset* InAbility);

	/** 当前展示的能力（蓝图可读，用来做分支表现） */
	UFUNCTION(BlueprintPure, Category = "CS|AbilityTip")
	UCS_CubeAbilityDataAsset* GetAbility() const { return Ability; }

	/** 关闭本界面（P 键、点击任意处或蓝图调都可以） */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void CloseTip();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** 在 Slate 建好之前重建布局（WBP 设计器里的旧样式会被替换） */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 奇幻风卡片布局：方块色块 + 标题 + 说明 + 新组合 + 关闭提示 */
	void BuildFantasyLayout();

	/** 按"本次新到的能力"刷新「新组合」段；没有新组合就整段折叠 */
	void RefreshComboSection();

	/**
	 * 按能力刷新界面
	 *
	 * 只填"名字对上"的那几个控件，其余留给蓝图自由发挥。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void RefreshContent();

	/** 任意键关闭（提示是模态的，和暂停菜单一样锁输入） */
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** 点击任意处关闭 */
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	/** 是否用 C++ 重建奇幻风卡片（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip|Style")
	bool bUseCppFantasyLayout = true;

	// ---------- 蓝图可绑定的控件（全部可选） ----------

	/** 标题文字，显示能力名 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	/** 正文，显示用法说明 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DescText;

	/** 图标 */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> IconImage;

	/** 方块颜色预览（内层色块，外层金框由 CubeFrame 提供） */
	UPROPERTY()
	TObjectPtr<UBorder> CubeSwatch;

	/** 「新组合」整段容器；没有新组合时折叠 */
	UPROPERTY()
	TObjectPtr<UVerticalBox> ComboSection;

	/** 「新组合」条目容器 */
	UPROPERTY()
	TObjectPtr<UVerticalBox> ComboColumn;

	// ---------- 配置 ----------

	/**
	 * 三种能力的用法说明（蓝图里直接填）
	 *
	 * 用三个独立字段而不是 TMap：
	 * TMap 在蓝图里加元素很别扭（Key 要手填编号、加完还容易折叠看不到），
	 * 能力只有固定的三种，拆成三个文本框填写体验好得多。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip|Text",
		meta = (MultiLine = true))
	FText FireDescription;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip|Text",
		meta = (MultiLine = true))
	FText LightningDescription;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip|Text",
		meta = (MultiLine = true))
	FText NatureDescription;

	/**
	 * 是否优先用蓝图里填的说明
	 *
	 * 默认 false：用构造函数里的内置文案。
	 * 原因是编辑器没开的时候 WBP 里填的内容没法核对，
	 * 一旦某个字段是空的或者留着旧句子，弹窗就会显示错文案；
	 * 内置文案保证任何情况下看到的内容都是对的。
	 * 以后想在蓝图里改，把这里勾上、三个字段填好即可。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip|Text")
	bool bPreferBlueprintDescription = false;

private:
	/** 本次要展示的能力 */
	UPROPERTY()
	TObjectPtr<UCS_CubeAbilityDataAsset> Ability;

	/** 布局是否已经建过（RebuildWidget 可能被多次调用） */
	bool bLayoutBuilt = false;

	/** 弹出时刻（真时间）：刚弹时忽略 0.25 秒内的输入，防止拾取瞬间的手速把提示关掉 */
	double OpenTimeSeconds = 0.0;

	/** 取该能力对应的说明文字；没配就返回空 */
	FText ResolveDescription() const;

	/** 刚弹出的 0.25 秒内不响应关闭输入 */
	bool IsCloseInputBlocked() const;
};
