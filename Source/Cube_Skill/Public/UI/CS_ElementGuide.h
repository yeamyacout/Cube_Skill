// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class UCS_AbilityCollectionComponent;

/**
 * 一条"元素配合"文案
 *
 * 只有参与配合的两个方块都已经拿到时才会生成，
 * 所以这份结构体本身就是"已解锁内容"，界面不需要再判断一次。
 */
struct FCSComboInfo
{
	/** 标题，例如「火 + 雷 = 爆炸」 */
	FText Title;

	/** 一句话说明效果 */
	FText Desc;
};

namespace CS::Guide
{
	/** 槽位对应的元素名（0=火 / 1=雷 / 2=自然） */
	CUBE_SKILL_API FText GetElementName(int32 SlotIndex);

	/**
	 * 已解锁的元素配合
	 *
	 * @param Collection 玩家身上的能力组件；为空直接返回空数组
	 * @param OnlySlot   大于等于 0 时只返回"包含这一格"的组合，
	 *                   用于能力说明弹窗只展示本次新到的配合，不把旧的一起倒出来
	 */
	CUBE_SKILL_API TArray<FCSComboInfo> GetUnlockedCombos(
		const UCS_AbilityCollectionComponent* Collection,
		int32 OnlySlot = INDEX_NONE);
}
