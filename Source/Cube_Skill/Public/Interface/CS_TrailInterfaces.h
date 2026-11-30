// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "CS_TrailInterfaces.generated.h"

class ACS_CubeProjectile;

UINTERFACE(MinimalAPI, BlueprintType)
class UCS_TrailReactive : public UInterface
{
	GENERATED_BODY()
};

/**
 * 轨迹点接口
 *
 * 路径上每个点 Actor 都实现这个接口，方块检测时只判断"有没有这个接口"，
 * 不需要知道对方具体是什么类。以后加新的轨迹类型（火焰/冰霜）时，
 * 方块的检测代码一行都不用改。
 */
class CUBE_SKILL_API ICS_TrailReactive
{
	GENERATED_BODY()

public:
	/**
	 * 被方块碰到时调用
	 *
	 * @param Cube     碰到本轨迹的方块（Group 广播时传 nullptr）
	 * @param CubeTag  方块元素标签（雷电 / 火焰 / 自然…）
	 * @return true 表示已产生反应，调用方据此去重
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "CS|Trail")
	bool OnCubeOverlap(ACS_CubeProjectile* Cube, FGameplayTag CubeTag);
};
