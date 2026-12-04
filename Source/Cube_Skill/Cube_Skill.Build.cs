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
			"EngineCameras"
		});

		// Slate/SlateCore 用于淡入淡出遮罩和关卡切换时的加载界面
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
