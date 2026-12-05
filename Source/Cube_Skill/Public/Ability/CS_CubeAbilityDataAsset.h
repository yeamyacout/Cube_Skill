// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CS_CubeAbilityDataAsset.generated.h"

class ACS_CubeProjectile;
class UTexture2D;

/**
 * 能力所在槽位
 *
 * 固定三格，序号与数字键 1/2/3 一一对应，不要随意调整顺序：
 * 改序号会让已经配好的资产落到别的键上。
 */
UENUM(BlueprintType)
enum class ECS_CubeAbilitySlot : uint8
{
	/** 数字键 1 */
	Fire		UMETA(DisplayName = "火（1）"),

	/** 数字键 2 */
	Lightning	UMETA(DisplayName = "雷（2）"),

	/** 数字键 3 */
	Nature		UMETA(DisplayName = "自然（3）")
};

/**
 * UCS_CubeAbilityDataAsset - 一个"可获得的属性能力"的全部数据
 *
 * 为什么要有这个资产：
 *   · 之前"是哪种能力"只体现在方块蓝图类上，颜色藏在类的默认值里，
 *     名字 / 图标 / 展示信息无处安放；
 *   · 火和自然的方块类都没有覆盖 GetCubeTag()，拿它当身份会拿到空标签；
 *   · 所以身份单独用 AbilityTag 表达，和方块类解耦。
 *
 * 为什么图标用软引用：
 *   UI 还没做，硬引用会让每个能力资产把贴图一起加载进内存；
 *   软引用只在真正要显示时才 load。颜色则用硬数据（FLinearColor），随时可读。
 *
 * 用法：
 *   1. 在编辑器里右键 > Miscellaneous > Data Asset，选本类，建三个资产
 *      （建议命名 DA_Ability_Fire / DA_Ability_Lightning / DA_Ability_Nature）；
 *   2. 玩家角色挂 UCS_AbilityCollectionComponent，把三个资产填进 StartingAbilities
 *      （仅测试用；正式流程靠击杀敌人发放）；
 *   3. 敌人蓝图里把 GrantedAbility 指向对应资产。
 */
UCLASS(BlueprintType)
class CUBE_SKILL_API UCS_CubeAbilityDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	/**
	 * 能力身份，例如 CSTags.Cube.Fire
	 *
	 * 必须和 Config/DefaultGameplayTags.ini 里声明过的标签一致，
	 * 否则 RequestGameplayTag 会拿到空标签，按标签查找会失效。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	FGameplayTag AbilityTag;

	/** 落到哪一格（决定按数字键几能选到它） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	ECS_CubeAbilitySlot Slot = ECS_CubeAbilitySlot::Fire;

	/** 显示名（UI 用） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	FText DisplayName;

	/**
	 * 代表色
	 *
	 * 要和对应方块类的 CubeColor 保持一致，否则手上的方块和 UI 图标两个颜色。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	FLinearColor Color = FLinearColor::White;

	/** 图标（软引用，UI 真正要显示时再 load） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	TSoftObjectPtr<UTexture2D> Icon;

	/** 选中该能力后发射的方块类 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	TSubclassOf<ACS_CubeProjectile> ProjectileClass;

	/** 槽位序号（枚举转下标，避免到处 static_cast） */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	int32 GetSlotIndex() const { return static_cast<int32>(Slot); }

	/**
	 * 能力编号：1/2/3
	 *
	 * 与数字键一一对应，也是"启用哪几个能力"的唯一键。
	 * 编号由槽位换算，不额外存字段，避免两份数据不同步。
	 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	int32 GetAbilityNumber() const { return GetSlotIndex() + 1; }

	/**
	 * 生成一个内置默认能力（火 / 雷 / 自然）
	 *
	 * 用途：没配任何 DA 资产时让能力系统开箱可用，也供调试键兜底。
	 * 生成的是临时对象，不落盘；方块类优先加载 /Game/Projectile 下的蓝图子类。
	 *
	 * @param Outer         持有者（组件 / 控制器传 this），为空则挂到临时包
	 * @param AbilityNumber 1 / 2 / 3，越界会被钳制
	 */
	static UCS_CubeAbilityDataAsset* CreateDefaultAbility(UObject* Outer, int32 AbilityNumber);

	/** 配置是否完整（Tag 有效且填了方块类），编辑器里漏填时用来提示 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	bool IsValidDefinition() const;
};
