// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_TrialSetup.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSTrial, Log, All);


ACS_TrialSetup::ACS_TrialSetup()
{
	PrimaryActorTick.bCanEverTick = false;
}


void ACS_TrialSetup::BeginPlay()
{
	Super::BeginPlay();

	// 延迟一点：玩家的 BeginPlay 会先恢复存档里的能力状态，
	// 立刻发能力有可能被那次恢复覆盖掉。
	if (ApplyDelay > 0.f)
	{
		GetWorldTimerManager().SetTimer(
			ApplyTimerHandle, this, &ACS_TrialSetup::ApplyToPlayer, ApplyDelay, /*bLoop=*/false);
	}
	else
	{
		ApplyToPlayer();
	}
}


void ACS_TrialSetup::ApplyToPlayer()
{
	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!IsValid(Player))
	{
		UE_LOG(LogCSTrial, Warning, TEXT("[试炼] %s 找不到玩家角色，能力不会发放"), *GetName());
		return;
	}

	UCS_AbilityCollectionComponent* Collection =
		Player->FindComponentByClass<UCS_AbilityCollectionComponent>();
	if (!IsValid(Collection))
	{
		UE_LOG(LogCSTrial, Warning, TEXT("[试炼] %s 玩家身上没有能力集合组件"), *GetName());
		return;
	}

	const int32 UpTo = FMath::Clamp(UnlockUpToAbility, 1, 3);
	for (int32 Number = 1; Number <= UpTo; ++Number)
	{
		// 用组件的 Outer 持有：临时对象挂在玩家身上才不会立刻被 GC
		UCS_CubeAbilityDataAsset* Ability = UCS_CubeAbilityDataAsset::CreateDefaultAbility(Collection, Number);
		if (IsValid(Ability))
		{
			Collection->GrantAbilityByNumber(Number, Ability);
		}
	}

	UE_LOG(LogCSTrial, Log, TEXT("[试炼] 已为玩家解锁 %d 个能力"), UpTo);
}
