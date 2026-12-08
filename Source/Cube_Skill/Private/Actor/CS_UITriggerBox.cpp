// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_UITriggerBox.h"

#include "Blueprint/UserWidget.h"
#include "UI/CS_SimpleTipWidget.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSUITrigger, Log, All);


ACS_UITriggerBox::ACS_UITriggerBox()
{
	PrimaryActorTick.bCanEverTick = false;

	// 触发盒作为根节点，摆到关卡里直接拖位置缩放即可
	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);

	TriggerBox->SetBoxExtent(FVector(200.f, 200.f, 150.f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionObjectType(ECC_WorldDynamic);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	// 漏了它是最常见的"重叠没反应"原因
	TriggerBox->SetGenerateOverlapEvents(true);
	TriggerBox->SetHiddenInGame(true);
}


void ACS_UITriggerBox::BeginPlay()
{
	Super::BeginPlay();

	if (!TriggerBox)
	{
		return;
	}

	TriggerBox->SetBoxExtent(TriggerExtent, false);
	TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_UITriggerBox::HandleBeginOverlap);
	TriggerBox->OnComponentEndOverlap.AddDynamic(this, &ACS_UITriggerBox::HandleEndOverlap);

	UE_LOG(LogCSUITrigger, Log, TEXT("[UI触发盒] %s 就绪：范围 %s%s"),
		*GetName(), *TriggerExtent.ToCompactString(),
		UIToShow ? TEXT("") : TEXT("，但没有配置 UIToShow，不会弹任何界面"));
}


void ACS_UITriggerBox::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ShowTimerHandle);
	}

	HideUI();

	Super::EndPlay(EndPlayReason);
}


bool ACS_UITriggerBox::IsLocalPlayer(AActor* OtherActor) const
{
	if (!IsValid(OtherActor) || !OtherActor->IsA<ACS_PlayerCharacter>())
	{
		return false;
	}

	// 只认本地玩家：敌人和非本地端不弹界面
	const APawn* Pawn = Cast<APawn>(OtherActor);
	return Pawn && Pawn->IsPlayerControlled() && Pawn->IsLocallyControlled();
}


void ACS_UITriggerBox::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!IsLocalPlayer(OtherActor))
	{
		return;
	}

	++PlayerInsideCount;

	// 已经有界面时直接返回：多个人同时进来不重复创建
	if (IsUIShown())
	{
		return;
	}

	if (ShowDelay > 0.f)
	{
		GetWorldTimerManager().SetTimer(ShowTimerHandle, this, &ACS_UITriggerBox::ShowUI,
			ShowDelay, /*bLoop=*/false);
	}
	else
	{
		ShowUI();
	}
}


void ACS_UITriggerBox::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!IsLocalPlayer(OtherActor))
	{
		return;
	}

	PlayerInsideCount = FMath::Max(0, PlayerInsideCount - 1);

	// 还有别的玩家在里面就先不关
	if (PlayerInsideCount > 0)
	{
		return;
	}

	// 人在延迟期间就走出去了，定时器要取消，否则走出去还会弹一下
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ShowTimerHandle);
	}

	HideUI();
}


void ACS_UITriggerBox::ShowUI()
{
	if (IsUIShown())
	{
		return;
	}

	if (!UIToShow)
	{
		UE_LOG(LogCSUITrigger, Warning, TEXT("[UI触发盒] %s 没有配置 UIToShow"), *GetName());
		return;
	}

	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return;
	}

	ActiveUI = CreateWidget<UUserWidget>(PC, UIToShow);
	if (!ActiveUI)
	{
		UE_LOG(LogCSUITrigger, Error, TEXT("[UI触发盒] %s 界面创建失败"), *GetName());
		return;
	}

	// 配了文案就覆盖到界面上（只有提示类界面支持）。
	// 这样同一个 WBP 可以被多个触发盒复用，各显示各的说明。
	if (!TipTitle.IsEmpty() || !TipBody.IsEmpty())
	{
		if (UCS_SimpleTipWidget* Tip = Cast<UCS_SimpleTipWidget>(ActiveUI))
		{
			Tip->SetText(TipTitle, TipBody);
		}
		else
		{
			UE_LOG(LogCSUITrigger, Warning,
				TEXT("[UI触发盒] %s 配了标题/正文，但界面 %s 不是 CS_SimpleTipWidget 子类，文案不会生效"),
				*GetName(), *GetNameSafe(UIToShow.Get()));
		}
	}

	ActiveUI->AddToViewport(85);

	UE_LOG(LogCSUITrigger, Log, TEXT("[UI触发盒] %s 显示界面 %s"),
		*GetName(), *GetNameSafe(UIToShow.Get()));
}


void ACS_UITriggerBox::HideUI()
{
	if (!ActiveUI)
	{
		return;
	}

	ActiveUI->RemoveFromParent();
	ActiveUI = nullptr;

	UE_LOG(LogCSUITrigger, Log, TEXT("[UI触发盒] %s 关闭界面"), *GetName());
}


bool ACS_UITriggerBox::IsUIShown() const
{
	return IsValid(ActiveUI) && ActiveUI->IsInViewport();
}
