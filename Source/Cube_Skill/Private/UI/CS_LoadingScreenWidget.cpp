// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_LoadingScreenWidget.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSLoading, Log, All);

void UCS_LoadingScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 兜底格式：蓝图没配也能正常显示，避免出现空白文本
	if (LevelNameFormat.IsEmpty())
	{
		LevelNameFormat = NSLOCTEXT("CSLoading", "LevelName", "正在进入：{0}");
	}
	if (ProgressFormat.IsEmpty())
	{
		ProgressFormat = NSLOCTEXT("CSLoading", "Progress", "{0}%");
	}

	SetLoadingProgress(0.f);
	ShowRandomTip();

	// 三个 BindWidgetOptional 都不存在时给一条日志：
	// WBP 里控件名写错是最常见的坑，静默失败会很难查。
	if (!LoadingBar)
	{
		UE_LOG(LogCSLoading, Warning,
			TEXT("WBP 里没有名为 LoadingBar 的进度条控件，进度不会显示"));
	}
}

void UCS_LoadingScreenWidget::SetLoadingProgress(float InProgress)
{
	const float Clamped = FMath::Clamp(InProgress, 0.f, 1.f);

	if (LoadingBar)
	{
		LoadingBar->SetPercent(Clamped);
	}

	if (ProgressText)
	{
		// 用 FMath::FloorToInt 而不是 Round：99.6% 显示成 99% 比显示 100%
		// 更好——进度条没满就显示 100% 会让人以为卡住了。
		ProgressText->SetText(FText::Format(ProgressFormat, FText::AsNumber(FMath::FloorToInt(Clamped * 100.f))));
	}
}

void UCS_LoadingScreenWidget::SetLevelDisplayName(const FText& InName)
{
	if (LevelNameText)
	{
		LevelNameText->SetText(FText::Format(LevelNameFormat, InName));
	}
}

void UCS_LoadingScreenWidget::ShowRandomTip()
{
	if (!TipText)
	{
		return;
	}

	// 蓝图没配提示池时用这几条内置的，保证界面不空
	static const TArray<FText> DefaultTips = {
		NSLOCTEXT("CSLoading", "Tip1", "提示：方块可以推出敌人，但打不死它们"),
		NSLOCTEXT("CSLoading", "Tip2", "提示：击败敌人可以获得它的能力"),
		NSLOCTEXT("CSLoading", "Tip3", "提示：Q / E 可以旋转方块，改变能力朝向"),
		NSLOCTEXT("CSLoading", "Tip4", "提示：碰到墙或飞得太远，方块会自动回到手上"),
	};

	const TArray<FText>& Pool = LoadingTips.Num() > 0 ? LoadingTips : DefaultTips;
	TipText->SetText(Pool[FMath::RandRange(0, Pool.Num() - 1)]);
}
