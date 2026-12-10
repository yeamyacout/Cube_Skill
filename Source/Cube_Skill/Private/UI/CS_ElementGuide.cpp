// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/CS_ElementGuide.h"

#include "Components/CS_AbilityCollectionComponent.h"

namespace
{
	/** 一条配合的静态定义：两个槽位 + 文案 */
	struct FComboDefinition
	{
		int32 SlotA = 0;
		int32 SlotB = 0;
		const TCHAR* Title = nullptr;
		const TCHAR* Desc = nullptr;
	};

	/**
	 * 三种元素两两组合，和 CS_StatusDataAsset 里的反应规则一一对应
	 *
	 * 文案只描述"效果"，不提前说明方块怎么获得，避免剧透。
	 */
	const FComboDefinition GComboDefinitions[] =
	{
		{ 0, 1, TEXT("火 + 雷 = 爆炸"),
			TEXT("雷属性命中携带火焰的敌人时引发爆炸，对周围敌人造成范围雷属性伤害。") },

		{ 0, 2, TEXT("火 + 自然 = 灼烧"),
			TEXT("火焰命中携带自然元素的敌人时将其点燃，转化为持续灼烧伤害。") },

		{ 1, 2, TEXT("雷 + 自然 = 导电"),
			TEXT("雷属性沿自然元素传导，使敌人短暂僵直。") },
	};
}

FText CS::Guide::GetElementName(int32 SlotIndex)
{
	switch (SlotIndex)
	{
	case 0:
		return FText::FromString(TEXT("火"));
	case 1:
		return FText::FromString(TEXT("雷"));
	case 2:
		return FText::FromString(TEXT("自然"));
	default:
		return FText::GetEmpty();
	}
}

TArray<FCSComboInfo> CS::Guide::GetUnlockedCombos(
	const UCS_AbilityCollectionComponent* Collection,
	int32 OnlySlot)
{
	TArray<FCSComboInfo> Result;

	if (!IsValid(Collection))
	{
		return Result;
	}

	for (const FComboDefinition& Definition : GComboDefinitions)
	{
		// 双方都"已拥有"才算解锁：没拿到的方块不出现，连名字都不露
		if (!Collection->IsSlotUnlocked(Definition.SlotA) ||
			!Collection->IsSlotUnlocked(Definition.SlotB))
		{
			continue;
		}

		if (OnlySlot >= 0 && OnlySlot != Definition.SlotA && OnlySlot != Definition.SlotB)
		{
			continue;
		}

		FCSComboInfo& Info = Result.AddDefaulted_GetRef();
		Info.Title = FText::FromString(Definition.Title);
		Info.Desc = FText::FromString(Definition.Desc);
	}

	return Result;
}
