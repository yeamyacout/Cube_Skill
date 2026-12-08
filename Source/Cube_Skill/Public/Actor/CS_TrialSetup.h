// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_TrialSetup.generated.h"

/**
 * 试炼关初始化器
 *
 * 摆在最终试炼关里，进关后自动给玩家解锁指定数量的能力。
 *
 * 为什么做成关卡里的 Actor 而不是玩家蓝图的开关：
 *   玩家蓝图是全关卡共用的，改它的默认值会让所有关卡都送满能力。
 *   试炼关是唯一的特殊场景，把"送能力"这件事绑在关卡本身最不容易误伤。
 */
UCLASS()
class CUBE_SKILL_API ACS_TrialSetup : public AActor
{
	GENERATED_BODY()

public:
	ACS_TrialSetup();

protected:
	virtual void BeginPlay() override;

	/**
	 * 要解锁到第几个能力（1~3）
	 *
	 * 3 = 全部解锁（火 / 雷 / 自然）。
	 * 想做"只给两个能力"的变体关时调小这个值即可。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrialSetup",
		meta = (ClampMin = "1", ClampMax = "3"))
	int32 UnlockUpToAbility = 3;

	/**
	 * 延迟几帧再发能力（秒）
	 *
	 * 玩家角色在 BeginPlay 里会先恢复存档状态，紧接着才订阅能力事件。
	 * 这个 Actor 的 BeginPlay 和玩家谁先跑没有保证，
	 * 所以用一点延迟确保玩家那边的初始化已经完成，能力不会被随后的恢复覆盖。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|TrialSetup",
		meta = (ClampMin = "0.0", Units = "s"))
	float ApplyDelay = 0.2f;

private:
	/** 延迟到期后真正发放 */
	void ApplyToPlayer();

	/** 延迟发放用的定时器（SetTimer 需要持久的句柄引用） */
	FTimerHandle ApplyTimerHandle;
};
