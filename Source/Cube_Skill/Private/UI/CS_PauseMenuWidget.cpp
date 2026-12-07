// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_PauseMenuWidget.h"

#include "Components/Button.h"
#include "Player/CS_PlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSPauseMenu, Log, All);

void UCS_PauseMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 绑在 Construct 而不是 OnInitialized：
	// 关闭菜单用的是 RemoveFromParent，再次打开会重新走一遍 Construct。
	// 配合 NativeDestruct 里的解绑，保证"开-关-开"之后按钮依然有效且不重复触发。
	if (ContinueButton)
	{
		ContinueButton->OnClicked.AddUniqueDynamic(this, &UCS_PauseMenuWidget::HandleContinueClicked);
	}
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.AddUniqueDynamic(this, &UCS_PauseMenuWidget::HandleMainMenuClicked);
	}
}

void UCS_PauseMenuWidget::NativeDestruct()
{
	if (ContinueButton)
	{
		ContinueButton->OnClicked.RemoveDynamic(this, &UCS_PauseMenuWidget::HandleContinueClicked);
	}
	if (MainMenuButton)
	{
		MainMenuButton->OnClicked.RemoveDynamic(this, &UCS_PauseMenuWidget::HandleMainMenuClicked);
	}
	Super::NativeDestruct();
}

void UCS_PauseMenuWidget::RefreshMenu()
{
	if (bWarnedAboutMissingButtons)
	{
		return;
	}

	// 两个按钮都缺才算配置错误；只缺一个也要提醒，否则玩家会少一条出路。
	if (!ContinueButton || !MainMenuButton)
	{
		bWarnedAboutMissingButtons = true;
		UE_LOG(LogCSPauseMenu, Warning,
			TEXT("WBP_PauseMenu 缺少按钮控件：ContinueButton=%s，MainMenuButton=%s。"
				 "请在 Designer 里把按钮命名为 ContinueButton / MainMenuButton"),
			ContinueButton ? TEXT("有") : TEXT("缺失"),
			MainMenuButton ? TEXT("有") : TEXT("缺失"));
	}
}

void UCS_PauseMenuWidget::HandleContinueClicked()
{
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->RequestResume();
	}
}

void UCS_PauseMenuWidget::HandleMainMenuClicked()
{
	if (ACS_PlayerController* PC = GetOwningPlayer<ACS_PlayerController>())
	{
		PC->RequestReturnToMainMenu();
	}
}
