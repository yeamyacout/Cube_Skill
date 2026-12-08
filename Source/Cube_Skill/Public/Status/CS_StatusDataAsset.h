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
	 * 填充一套默认内容（火 / 雷 / 自然 + 毒 / 减速 / 灼烧 / 导电 + 四条反应）
	 *
	 * 组件不配资产时也用它；`CS_CreateStatusSet -reset` 也会用它整表重置。
	 * 注意：这是"清空后重建"，会覆盖策划手填的 MarkFX。
	 */
	static void BuildDefaultContent(TArray<FCSStatusDef>& OutStatuses,
		TArray<FCSReactionRule>& OutReactions);

	/**
	 * 合并默认内容：只补缺失，不覆盖已有配置
	 *
	 * 命令let 的默认行为。规则：
	 *   · 状态按 StatusTag 精确匹配，已存在的行原样保留（MarkFX / 数值 / 时长都不动）；
	 *   · 反应按 (IncomingTag, RequiredTag) 匹配，已存在的行保留，
	 *     只在 ResultStatusTag 为空时补上默认值（这是"能触发但查不到表现"的常见原因）；
	 *   · 资产里多出来的行（策划自己加的）一条都不删。
	 */
	static void MergeDefaultContent(TArray<FCSStatusDef>& InOutStatuses,
		TArray<FCSReactionRule>& InOutReactions);
};
