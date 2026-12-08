// Fill out your copyright notice in the Description page of Project Settings.


#include "Editor/CS_CreateStatusSetCommandlet.h"

#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Status/CS_StatusDataAsset.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

UCS_CreateStatusSetCommandlet::UCS_CreateStatusSetCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}


int32 UCS_CreateStatusSetCommandlet::Main(const FString& Params)
{
	// 默认【合并】：只补缺失的默认行，资产里已有的配置一律不动。
	// 传 -reset 才按代码默认值整表重建（会清掉手配的 MarkFX）。
	const bool bResetAll = FParse::Param(*Params, TEXT("reset"));

	const FString PackageName = TEXT("/Game/Status/DA_CS_StatusSet");
	const FString AssetObjectPath = TEXT("/Game/Status/DA_CS_StatusSet.DA_CS_StatusSet");
	const FString AssetName = TEXT("DA_CS_StatusSet");

	// 幂等：已存在就复用，刷新内容
	UCS_StatusSetDataAsset* Asset = LoadObject<UCS_StatusSetDataAsset>(nullptr, *AssetObjectPath);
	UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;

	if (!Asset)
	{
		Package = CreatePackage(*PackageName);
		if (!Package)
		{
			UE_LOG(LogTemp, Error, TEXT("[CS] 创建包失败：%s"), *PackageName);
			return 1;
		}

		Asset = NewObject<UCS_StatusSetDataAsset>(
			Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		if (!Asset)
		{
			UE_LOG(LogTemp, Error, TEXT("[CS] 创建资产对象失败：%s"), *AssetName);
			return 2;
		}
	}

	// 默认合并，只有显式 -reset 才整表重建
	if (bResetAll)
	{
		UCS_StatusSetDataAsset::BuildDefaultContent(Asset->Statuses, Asset->Reactions);
		UE_LOG(LogTemp, Display, TEXT("[CS] 重置模式：按代码默认值整表重建，手配的 MarkFX 会被清空"));
	}
	else
	{
		const int32 PrevStatusCount = Asset->Statuses.Num();
		const int32 PrevReactionCount = Asset->Reactions.Num();

		UCS_StatusSetDataAsset::MergeDefaultContent(Asset->Statuses, Asset->Reactions);

		UE_LOG(LogTemp, Display,
			TEXT("[CS] 合并模式：状态 %d→%d（新增 %d），反应 %d→%d（新增 %d）；已有配置保持不动"),
			PrevStatusCount, Asset->Statuses.Num(), Asset->Statuses.Num() - PrevStatusCount,
			PrevReactionCount, Asset->Reactions.Num(), Asset->Reactions.Num() - PrevReactionCount);
	}
	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(
		PackageName, FPackageName::GetAssetPackageExtension());

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), /*Tree=*/true);

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;

	const bool bSaved = UPackage::SavePackage(Package, Asset, *FileName, SaveArgs);
	UE_LOG(LogTemp, Display, TEXT("[CS] 属性资产%s：%s（状态 %d，反应 %d）"),
		bSaved ? TEXT("已保存") : TEXT("保存失败"),
		*FileName, Asset->Statuses.Num(), Asset->Reactions.Num());

	return bSaved ? 0 : 3;
}
