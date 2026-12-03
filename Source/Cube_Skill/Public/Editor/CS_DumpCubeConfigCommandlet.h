// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "CS_DumpCubeConfigCommandlet.generated.h"

/**
 * 打印方块蓝图的碰撞/回收关键配置（只读，不改资产）
 *
 * 用法：UnrealEditor-Cmd.exe <uproject> -run=CS_DumpCubeConfig -unattended -nop4
 */
UCLASS()
class UCS_DumpCubeConfigCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCS_DumpCubeConfigCommandlet();

	virtual int32 Main(const FString& Params) override;
};
