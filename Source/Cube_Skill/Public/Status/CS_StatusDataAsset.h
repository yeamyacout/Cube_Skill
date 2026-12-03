// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Status/CS_StatusTypes.h"
#include "CS_StatusDataAsset.generated.h"

/**
 * 属性/状态全集
 *
 * 把一组状态定义 + 反应规则存成资产，方便策划统一调参。
 * 组件上也有同名字段：资产为空时用组件自己的默认值，
 * 这样不建资产也能直接跑起来（C++ 已内置一套默认值）。
 */
UCLASS(BlueprintType)
class CUBE_SKILL_API UCS_StatusSetDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 所有状态定义（元素 / 毒 / 减速 / 灼烧 / 导电） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Status")
	TArray<FCSStatusDef> Statuses;

	/** 所有反应规则（爆炸 / 灼烧 / 导电） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CS|Reaction")
	TArray<FCSReactionRule> Reactions;

	/**
	 * 填充一套默认内容（火 / 雷 / 自然 + 毒 / 减速 / 灼烧 / 导电 + 三条反应）
	 *
	 * 组件不配资产时也用它；编辑器命令let 创建资产时同样调用，
	 * 保证「代码默认值」和「资产默认值」永远一致。
	 */
	static void BuildDefaultContent(TArray<FCSStatusDef>& OutStatuses,
		TArray<FCSReactionRule>& OutReactions);
};
