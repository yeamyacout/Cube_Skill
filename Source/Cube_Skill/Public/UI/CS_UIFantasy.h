// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Margin.h"

class UWidgetTree;
class UBorder;
class UTextBlock;
class UButton;
class USizeBox;
class UOverlay;

/**
 * UI 诊断日志分类
 *
 * 为什么单独建一个：打包版默认不写日志，界面出问题时只能靠这几行判断
 * "字体有没有命中 / 根节点有没有建起来"，用 LogTemp 会和引擎噪音混在一起。
 */
DECLARE_LOG_CATEGORY_EXTERN(LogCSUI, Log, All);

/**
 * 奇幻风 UI 的公共样式与搭建件
 *
 * 为什么单独抽一个头文件：
 *   剧情提示、帮助、暂停、胜利、能力说明、加载各写一套时，金色/底色/字号/字体
 *   很容易各写各的，最后看起来不像同一个游戏。这里统一色板与构建方法，
 *   改一处所有界面一起变。
 *
 * 字体约定（导入后自动生效，不用改代码）：
 *   标题：/Game/UI/Theme/F_CS_Title
 *   正文：/Game/UI/Theme/F_CS_Body
 * 找不到就回退引擎默认字体（中文靠 Slate fallback，打包后可能缺字）。
 */
namespace CS::UI
{
	/** 主金色：标题、描边、装饰 */
	FLinearColor Gold();

	/** 半透明金：分隔线、次要装饰 */
	FLinearColor GoldFaint();

	/** 正文颜色（暖白） */
	FLinearColor BodyColor();

	/** 卡片底色（近黑，带一点冷色） */
	FLinearColor DarkCard();

	/** 压暗层的颜色 */
	FLinearColor DimColor();

	/** 统一字体；bTitle 用标题字体，bOutline 给压场景的文字加细黑边 */
	FSlateFontInfo MakeFont(int32 Size, bool bTitle, bool bOutline = false);

	/**
	 * 全屏根节点：Overlay + 压暗层
	 *
	 * 注意：返回的 Overlay 已经包含一层压暗 Border，调用方把居中面板加进去即可。
	 */
	UOverlay* MakeModalRoot(UWidgetTree* Tree, FName Name, float DimOpacity = 0.72f);

	/** 2px 金色描边（外层） */
	UBorder* MakeGoldFrame(UWidgetTree* Tree, FName Name, float Thickness = 2.f);

	/** 深色卡片底（内层，带内边距） */
	UBorder* MakeCard(UWidgetTree* Tree, FName Name,
		FMargin Padding = FMargin(40.f, 30.f, 40.f, 26.f));

	/** 1px 金色分隔线（返回 SizeBox，直接塞进 VerticalBox） */
	USizeBox* MakeDivider(UWidgetTree* Tree, FName Name);

	/** 顶部菱形装饰（9x9 旋转 45°） */
	USizeBox* MakeDiamond(UWidgetTree* Tree, FName Name);

	/** 金色标题（居中、自动换行、带描边） */
	UTextBlock* MakeTitle(UWidgetTree* Tree, FName Name, const FText& Text, int32 Size = 36);

	/** 正文（自动换行、行高 1.3、轻微阴影） */
	UTextBlock* MakeBody(UWidgetTree* Tree, FName Name, const FText& Text, int32 Size = 22);

	/** 小号弱化提示（"按任意键关闭"这类） */
	UTextBlock* MakeHint(UWidgetTree* Tree, FName Name, const FText& Text);

	/** 金边按钮：深色底 + 金色文字，内容自带内边距 */
	UButton* MakeButton(UWidgetTree* Tree, FName Name, const FText& Label, int32 FontSize = 22);

	// ---------- 给已有控件套皮肤（不能重建树的界面用，例如主菜单） ----------

	void SkinText(UTextBlock* Text);
	void SkinButton(UButton* Button);

	/** 遍历整棵树，统一文字与按钮样式（不改变结构，不影响已有绑定） */
	void ApplySkinToTree(UWidgetTree* Tree);

	/**
	 * 记录一次界面重建的结果（打包后排查用）
	 *
	 * BuildFantasyLayout 一进来就把 RootWidget 置空，之后任何一步失败都是
	 * "屏幕上什么都没有、日志里也什么都没有"。这行把两件事一次记下来：
	 * 走的是 C++ 布局还是 WBP 自带布局、最后到底有没有根节点。
	 */
	void LogRebuildResult(const TCHAR* WidgetName, UWidgetTree* Tree, bool bCppLayout);
}
