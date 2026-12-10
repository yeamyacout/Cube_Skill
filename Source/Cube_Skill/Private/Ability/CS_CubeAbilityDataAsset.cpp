// Fill out your copyright notice in the Description page of Project Settings.


#include "Ability/CS_CubeAbilityDataAsset.h"

// NewObject / GetTransientPackage / LoadObject 都定义在 CoreUObject 的包里，
// 头文件不保证带过来，这里显式包含，避免换编译单元后报未声明。
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

// TSubclassOf 与 nullptr 比较会走 operator UClass*()，内部调用 T::StaticClass()，
// 所以这里必须拿到 ACS_CubeProjectile 的完整定义，只有头文件里的前置声明不够。
#include "Projectile/CS_CubeProjectile.h"

bool UCS_CubeAbilityDataAsset::IsValidDefinition() const
{
	// 身份靠 Tag，发射靠 ProjectileClass，两个缺一不可。
	// 不在这里打日志：这是纯查询，调用方（组件）负责按自己的调试开关决定说什么。
	return AbilityTag.IsValid() && ProjectileClass != nullptr;
}


UCS_CubeAbilityDataAsset* UCS_CubeAbilityDataAsset::CreateDefaultAbility(UObject* Outer, int32 AbilityNumber)
{
	// 编号 1/2/3 -> 下标 0/1/2；越界钳制，保证永远能造出一个可用资产
	const int32 Index = FMath::Clamp(AbilityNumber - 1, 0, 2);

	static const TCHAR* const DefaultTags[3] =
	{
		TEXT("CSTags.Cube.Fire"),
		TEXT("CSTags.Cube.Lightning"),
		TEXT("CSTags.Cube.Nature")
	};

	static const TCHAR* const DefaultProjectilePaths[3] =
	{
		TEXT("/Game/Projectile/BP_FireCube.BP_FireCube_C"),
		TEXT("/Game/Projectile/BP_LightningCube.BP_LightningCube_C"),
		TEXT("/Game/Projectile/BP_NatureCube.BP_NatureCube_C")
	};

	static const FLinearColor DefaultColors[3] =
	{
		FLinearColor(1.f, 0.30f, 0.06f),   // 火焰：橙红
		FLinearColor(0.42f, 0.30f, 1.f),   // 雷电：蓝偏紫
		FLinearColor(0.45f, 0.92f, 0.42f)  // 自然：偏浅的绿
	};

	// 三种能力的显示名：用神话名字而不是元素名，
	// 目的是让"获得力量"这件事有叙事重量，而不只是换个颜色。
	static const TCHAR* const DefaultNames[3] =
	{
		TEXT("赫菲斯托斯的残焰"),
		TEXT("宙斯的裁决之雷"),
		TEXT("得墨忒耳的沉默")
	};

	UCS_CubeAbilityDataAsset* Ability = NewObject<UCS_CubeAbilityDataAsset>(
		IsValid(Outer) ? Outer : GetTransientPackage());

	if (!IsValid(Ability))
	{
		return nullptr;
	}

	Ability->AbilityTag = FGameplayTag::RequestGameplayTag(FName(DefaultTags[Index]), /*ErrorIfNotFound=*/false);
	Ability->Slot = static_cast<ECS_CubeAbilitySlot>(Index);
	Ability->Color = DefaultColors[Index];
	Ability->DisplayName = FText::FromString(DefaultNames[Index]);

	// 优先用蓝图子类：它们各自调好的手感参数（伤害、特效、推力）都在里面
	Ability->ProjectileClass = LoadObject<UClass>(nullptr, DefaultProjectilePaths[Index]);

	return Ability;
}
