// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Cube_Skill : ModuleRules
{
	public Cube_Skill(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject", 
			"Engine",
			"InputCore", 
			"EnhancedInput", 
			"AIModule",
			"NavigationSystem",
			"GameplayTasks",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"UMG",
			"Niagara",
			"EngineCameras",
			// 公共头文件（CS_UIFantasy.h）暴露了 FSlateFontInfo/FMargin，
			// 挂到 Public 依赖里，避免依赖 Cube_Skill 的模块找不到 SlateCore 头
			"SlateCore"
		});

		// Slate/SlateCore 用于淡入淡出遮罩和关卡切换时的加载界面
		// AssetRegistry：加载界面靠它取出目标地图的全部依赖包
		// MoviePlayer：OpenLevel 阻塞主线程期间盖一层纯黑（走独立线程，UMG 做不到）
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate", "AssetRegistry", "MoviePlayer"
		});
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
