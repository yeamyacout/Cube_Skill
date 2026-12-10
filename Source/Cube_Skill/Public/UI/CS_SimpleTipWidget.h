// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/EngineTypes.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "CS_SimpleTipWidget.generated.h"

class UTextBlock;
class UOverlay;
class USizeBox;
class FActiveTimerHandle;

/**
 * 通用提示界面（剧情提示 / 关卡说明）
 *
 * 内容来源有两条路（和以前一致）：
 *   1. 蓝图里配 TipTitle / TipBody；
 *   2. 代码里调 SetText 覆盖（关卡里的 UITriggerBox 走这条）。
 *
 * ---------- 为什么布局写在 C++ 里 ----------
 * 资产里的 WBP_SimpleTip 只有一个 CanvasPanel + 两个裸 TextBlock：
 * 没有卡片底、没有描边、没有滚动，长剧情会直接糊在场景上。
 * 在设计器里重做需要开编辑器，而当前编辑器没运行、关卡里的触发盒又都指向
 * 这个 WBP，所以先用 RebuildWidget 在运行时重建一套奇幻风卡片：
 *   · 金色描边 + 深色底 + 菱形装饰 + 分隔线
 *   · 正文放进 ScrollBox，长文本（例如 L_DwarvenThrone1 的 185 字）不再溢出
 *   · 淡入 + 上浮；弹出时像暂停菜单一样锁游戏（暂停 + 鼠标 + UI 焦点），
 *     按任意键或点任意处关闭
 *
 * 想回到设计器布局：把 bUseCppFantasyLayout 关掉（或等 WBP 重做后关掉）。
 * 控件名 TitleText / BodyText 保持不变：WBP 里同名控件仍会被 BindWidget 绑定，
 * 旧代码调用 SetText 的行为不受影响。
 */
UCLASS()
class CUBE_SKILL_API UCS_SimpleTipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 运行时改文案（UITriggerBox 在 CreateWidget 之后、AddToViewport 之前调用） */
	UFUNCTION(BlueprintCallable, Category = "CS|SimpleTip")
	void SetText(const FText& InTitle, const FText& InBody);

	/** 主动关闭：恢复暂停/输入后从视口移除；重复调用无副作用 */
	UFUNCTION(BlueprintCallable, Category = "CS|SimpleTip")
	void CloseTip();

	/** 是否正在关闭（外部可用来避免重复触发） */
	UFUNCTION(BlueprintPure, Category = "CS|SimpleTip")
	bool IsClosing() const { return bClosing; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** 任意键关闭：提示是模态的，不能只让鼠标能关 */
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/**
	 * 在 Slate 控件树创建之前重建布局
	 *
	 * 必须在这个时机改 WidgetTree：NativeConstruct 时 Slate 已经建好，
	 * 再改 WidgetTree 不会反映到屏幕上。
	 */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	/** 纯 C++ 兜底布局（老样式，bUseCppFantasyLayout 关闭且没有 WBP 时使用） */
	void BuildDefaultLayout();

	/** 奇幻风卡片布局（默认路径） */
	void BuildFantasyLayout();

	/** 把 TipTitle / TipBody 刷到文本块（标题为空时整块折叠，避免留一个"提示"占位） */
	void ApplyText();

	/** 开始淡入（真时间：暂停时 Slate 仍在 tick，世界计时器会停） */
	void StartFadeIn();

	/** Slate 活动计时器：暂停时也能驱动淡入 */
	EActiveTimerReturnType HandleActiveTimer(double InCurrentTime, float InDeltaTime);

	/** 刚弹出的 0.25 秒内不响应关闭输入（避免跑动中的按键/点击把提示秒关） */
	bool IsCloseInputBlocked() const;

	// ---------- 文案 ----------

	/** 标题文本块（控件名必须是 TitleText） */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	/** 正文文本块（控件名必须是 BodyText） */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BodyText;

	/** 蓝图里配的标题 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip", meta = (MultiLine = true))
	FText TipTitle;

	/** 蓝图里配的正文 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip", meta = (MultiLine = true))
	FText TipBody;

	// ---------- 样式 ----------

	/** 是否用 C++ 重建奇幻风卡片（关掉则用 WBP 设计器里的布局） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style")
	bool bUseCppFantasyLayout = true;

	/** 卡片宽度（1080p 基准） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style", meta = (ClampMin = "320.0"))
	float CardWidth = 820.f;

	/** 正文区最大高度，超出后滚动而不是撑破卡片 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style", meta = (ClampMin = "80.0"))
	float MaxBodyHeight = 420.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style", meta = (ClampMin = "10"))
	int32 TitleFontSize = 34;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style", meta = (ClampMin = "10"))
	int32 BodyFontSize = 22;

	/** 主金色（描边、标题、装饰） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style")
	FLinearColor GoldColor = FLinearColor(0.92f, 0.76f, 0.42f, 1.f);

	/** 正文颜色 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style")
	FLinearColor BodyColor = FLinearColor(0.93f, 0.89f, 0.80f, 0.95f);

	/** 卡片底色（接近黑，留一点蓝） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Style")
	FLinearColor CardColor = FLinearColor(0.020f, 0.023f, 0.035f, 0.96f);

	// ---------- 行为 ----------

	/** 弹出时淡入 + 上浮 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Behavior")
	bool bFadeIn = true;

	/** 鼠标点击关闭（模态时点屏幕任意位置都算；键盘始终是任意键关闭） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Behavior")
	bool bCloseOnClick = true;

	/**
	 * 是否显示正文滚动条
	 *
	 * 默认关：绝大多数提示不需要滚动，常驻滚动条会让卡片显脏；
	 * 内容超长时仍可用鼠标滚轮滚动。确实需要视觉提示时再打开。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|SimpleTip|Behavior")
	bool bShowScrollBar = false;

private:
	/** 运行时布局是否已建（RebuildWidget 可能被调用多次） */
	bool bLayoutBuilt = false;

	/** 是否正在关闭（CloseTip 的幂等标记） */
	bool bClosing = false;

	/** 是否正在淡入 */
	bool bFadingIn = false;

	/** 键盘焦点是否已经补设过（NativeConstruct 里调用时 Slate 可能还没完全入树） */
	bool bFocusApplied = false;

	/** 弹出时刻（真时间）：刚弹时忽略 0.25 秒内的输入，防止跑动中的按键/点击立刻把提示关掉 */
	double OpenTimeSeconds = 0.0;

	/** 当前淡入的进度时间（秒） */
	float FadeElapsed = 0.f;

	/** 这次模态是否由本控件暂停了世界（关闭时只恢复自己那一次） */
	bool bModalActive = false;

	/** 全屏根节点：模态时改成 Visible，接住"点任意位置关闭" */
	UPROPERTY()
	TObjectPtr<UOverlay> RootCanvas;

	/**
	 * 做淡入/上浮的卡片
	 *
	 * 不能对整个 UserWidget 做位移：根节点是铺满屏幕的压暗层，
	 * 整体上移会把底部露出一条没压暗的缝。只动卡片本身。
	 */
	UPROPERTY()
	TObjectPtr<USizeBox> AnimatedCard;

	/** Slate 活动计时器：世界暂停时也能驱动淡入淡出 */
	TSharedPtr<FActiveTimerHandle> ActiveTimerHandle;
};
