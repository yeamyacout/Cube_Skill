// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CS_AbilityTipWidget.generated.h"

class UCS_CubeAbilityDataAsset;
class UTextBlock;
class UImage;
class UWidget;

/**
 * 能力说明界面
 *
 * 拾取能力后弹出来告诉玩家这个能力怎么用，按 Tab 关闭。
 *
 * 内容怎么定：
 *   蓝图里放几个 TextBlock / Image，变量名对上（TitleText / DescText / IconImage），
 *   本类会自动填数据；布局和样式完全由蓝图决定。
 *   想把三种能力的说明都写死在蓝图里也行——只要不填这些控件名，
 *   本类就不碰它们，直接显示蓝图里设计好的静态内容。
 *
 * 为什么不暂停游戏：
 *   拾取能力是战斗中的常见事件，暂停会打断节奏。
 *   控件本身不接收输入焦点（SetIsFocusable=false），玩家可以边看边动。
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

	/** 关闭本界面（Tab 或点按钮都可以调） */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void CloseTip();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/**
	 * 搭默认说明界面（半透明面板 + 图标 + 标题 + 正文 + 底部提示）
	 *
	 * 只在控件树完全为空时调用：新建一个继承本类的空 WBP 就能直接跑起来。
	 * 想自定义样式就在设计器里放控件，这里不会再插手。
	 */
	void BuildDefaultLayout();

	/**
	 * 按能力刷新界面
	 *
	 * 只填"名字对上"的那几个控件，其余留给蓝图自由发挥。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void RefreshContent();

	/** 按 Tab 关闭 */
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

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

	/** 关闭按键 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|AbilityTip")
	FKey CloseKey;

private:
	/** 本次要展示的能力 */
	UPROPERTY()
	TObjectPtr<UCS_CubeAbilityDataAsset> Ability;

	/** 取该能力对应的说明文字；没配就返回空 */
	FText ResolveDescription() const;
};
