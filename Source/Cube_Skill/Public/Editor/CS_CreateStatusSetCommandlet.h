// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "CS_CreateStatusSetCommandlet.generated.h"

/**
 * 创建 / 刷新属性配置资产
 *
 * 产物：`/Game/Status/DA_CS_StatusSet`（UCS_StatusSetDataAsset）
 *
 * 用法：
 *   -run=CS_CreateStatusSet                  默认【合并】：只补缺失的默认行，
 *                                            资产里已有的配置（MarkFX / 数值 / 时长）一律不动
 *   -run=CS_CreateStatusSet -reset           整表重置为代码默认值（会清空手配的 MarkFX）
 *
 * 为什么用命令let 而不是手点编辑器：
 *   资产内容与组件内置默认值共用同一份构建逻辑，避免两边数值漂移。
 *   默认走合并而不是重置，是因为重置会把手配的表现清掉——踩过这个坑。
 */
UCLASS()
class UCS_CreateStatusSetCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCS_CreateStatusSetCommandlet();

	virtual int32 Main(const FString& Params) override;
};
