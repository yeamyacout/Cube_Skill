// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "CS_CreateStatusSetCommandlet.generated.h"

/**
 * 创建 / 刷新属性配置资产
 *
 * 产物：`/Game/Status/DA_CS_StatusSet`（UCS_StatusSetDataAsset）
 * 用法：UnrealEditor-Cmd.exe <uproject> -run=CS_CreateStatusSet -unattended -nop4
 *
 * 为什么用命令let 而不是手点编辑器：
 *   资产内容与组件内置默认值共用 BuildDefaultContent，避免两边数值漂移；
 *   而且是幂等的——重复执行只会把资产重置为默认值。
 */
UCLASS()
class UCS_CreateStatusSetCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCS_CreateStatusSetCommandlet();

	virtual int32 Main(const FString& Params) override;
};
