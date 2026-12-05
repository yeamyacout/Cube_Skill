// Fill out your copyright notice in the Description page of Project Settings.


#include "Components/CS_AbilityCollectionComponent.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Projectile/CS_CubeProjectile.h"

// 日志分类名保留在单个 cpp 里；unity build 会把多个 cpp 拼进同一编译单元，
// 所以各文件的分类名必须互不相同（这里带 Collection 后缀）。
DEFINE_LOG_CATEGORY_STATIC(LogCSAbilityCollection, Log, All);


UCS_AbilityCollectionComponent::UCS_AbilityCollectionComponent()
{
	// 纯数据组件：不 Tick，所有变化都由外部调用驱动。
	PrimaryComponentTick.bCanEverTick = false;

	// 构造函数里先铺好三格，编辑器的细节面板才会按三格显示。
	EnsureSlots();
}


void UCS_AbilityCollectionComponent::BeginPlay()
{
	Super::BeginPlay();

	// 蓝图里的数组可能被改过长度（例如删掉一个元素），运行时再对齐一次。
	EnsureSlots();

	// 默认三格全锁：StartingAbilities 只说明"这个编号有没有能力定义"，
	// 不等于已解锁。开局全解锁会让"击杀获得能力"的设计失效。
	if (!bAutoUnlockStartingAbilities)
	{
		return;
	}

	// 测试用：按编号顺序把目录里的能力解锁（解锁会立刻选中，最终停在最后一个）
	for (int32 Index = 0; Index < StartingAbilities.Num(); ++Index)
	{
		GrantAbilityByNumber(Index + 1, StartingAbilities[Index].Get());
	}
}


// ==================== 获得 ====================

bool UCS_AbilityCollectionComponent::GrantAbility(UCS_CubeAbilityDataAsset* Ability)
{
	if (!IsValid(Ability))
	{
		return false;
	}

	// 只有"资产自带编号"这一种调用才读资产字段；
	// 其余路径（启动配置 / 调试 / 掉落）请用 GrantAbilityByNumber 明确指定编号。
	return GrantAbilityByNumber(Ability->GetAbilityNumber(), Ability);
}


bool UCS_AbilityCollectionComponent::GrantAbilityByNumber(int32 AbilityNumber, UCS_CubeAbilityDataAsset* Ability)
{
	if (!IsValid(Ability))
	{
		return false;
	}

	// 越界直接拒绝、不钳制：把"编号配错了"暴露出来，而不是默默塞进别的格
	if (AbilityNumber < 1 || AbilityNumber > SlotCount)
	{
		UE_LOG(LogCSAbilityCollection, Warning,
			TEXT("能力编号 %d 越界（应为 1~%d），%s 未解锁。"),
			AbilityNumber, SlotCount, *GetNameSafe(Ability));
		return false;
	}

	EnsureSlots();

	const int32 Index = AbilityNumber - 1;

	// 身份靠 Tag，没填也不影响"按编号解锁"，但按标签查找和 UI 显示会失效，
	// 所以只提示、不拒绝，避免策划漏填一个字段就完全拿不到能力。
	if (!Ability->AbilityTag.IsValid() && bLogDebug)
	{
		UE_LOG(LogCSAbilityCollection, Warning,
			TEXT("能力资产 %s 没有配置 AbilityTag，按标签查找将失效。"), *GetNameSafe(Ability));
	}

	// 已经解锁过同一格时只刷新资产，不重复广播：
	// 连续击杀同类敌人不应该反复播"获得"动画。
	const bool bNewlyUnlocked = !IsValid(Slots[Index].Get());
	Slots[Index] = Ability;

	if (bNewlyUnlocked)
	{
		OnAbilityGranted.Broadcast(Ability);

		// 解锁即选中：不区分来源（击杀 / 调试 / 读档），拿到就立刻能用。
		SelectSlot(Index);
	}

	if (bLogDebug)
	{
		UE_LOG(LogCSAbilityCollection, Log, TEXT("获得能力：%s（编号 %d，%s）"),
			*GetNameSafe(Ability), AbilityNumber, bNewlyUnlocked ? TEXT("新解锁") : TEXT("已拥有，仅刷新"));
	}

	return bNewlyUnlocked;
}


// ==================== 选中 ====================

void UCS_AbilityCollectionComponent::SelectSlot(int32 SlotIndex)
{
	EnsureSlots();

	if (!IsValid(GetAbilityInSlot(SlotIndex)))
	{
		if (bLogDebug)
		{
			UE_LOG(LogCSAbilityCollection, Log, TEXT("槽 %d 尚未解锁，忽略选择。"), SlotIndex);
		}
		return;
	}

	// 重复点同一格不广播，避免 UI 反复播切换动画。
	if (SelectedSlotIndex == SlotIndex)
	{
		return;
	}

	SelectedSlotIndex = SlotIndex;
	LastSpecialSlotIndex = SlotIndex;
	BroadcastSelection();
}


void UCS_AbilityCollectionComponent::SelectAbility(FGameplayTag AbilityTag)
{
	if (!AbilityTag.IsValid())
	{
		return;
	}

	EnsureSlots();

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (IsValid(Slots[Index].Get()) && Slots[Index]->AbilityTag == AbilityTag)
		{
			SelectSlot(Index);
			return;
		}
	}

	if (bLogDebug)
	{
		UE_LOG(LogCSAbilityCollection, Log, TEXT("没有已解锁的能力匹配标签 %s。"), *AbilityTag.ToString());
	}
}


void UCS_AbilityCollectionComponent::ToggleDefault()
{
	EnsureSlots();

	// 当前是属性槽 -> 回到基础白方块
	if (SelectedSlotIndex >= 0)
	{
		LastSpecialSlotIndex = SelectedSlotIndex;
		SelectedSlotIndex = -1;
		BroadcastSelection();
		return;
	}

	// 当前是基础白方块 -> 回到上次选中的属性槽
	if (IsSlotUnlocked(LastSpecialSlotIndex))
	{
		SelectSlot(LastSpecialSlotIndex);
		return;
	}

	// 上次那个槽空了（理论上不会发生，除非运行时清配置）：退到第一个已解锁的
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (IsValid(Slots[Index].Get()))
		{
			SelectSlot(Index);
			return;
		}
	}

	if (bLogDebug)
	{
		UE_LOG(LogCSAbilityCollection, Log, TEXT("没有任何已解锁的能力，T 键无效果。"));
	}
}


void UCS_AbilityCollectionComponent::ClearSelection()
{
	// 本来就在默认：不广播，避免 UI 收到无意义的"切换"。
	if (SelectedSlotIndex < 0)
	{
		return;
	}

	SelectedSlotIndex = -1;
	BroadcastSelection();
}


void UCS_AbilityCollectionComponent::ResetAbilities()
{
	EnsureSlots();

	// 三格全部锁回（空指针 = 未解锁）
	for (TObjectPtr<UCS_CubeAbilityDataAsset>& Slot : Slots)
	{
		Slot = nullptr;
	}

	LastSpecialSlotIndex = -1;
	SelectedSlotIndex = -1;

	// 不管之前选没选都广播一次：表现层（Gem 显隐）靠这一次做全量刷新
	BroadcastSelection();

	UE_LOG(LogCSAbilityCollection, Log, TEXT("已重置所有能力：三格全部锁回，选中回到基础白方块。"));
}


// ==================== 查询 ====================

UCS_CubeAbilityDataAsset* UCS_AbilityCollectionComponent::GetAbilityInSlot(int32 SlotIndex) const
{
	// 这里不调 EnsureSlots（const 函数不能改成员），越界判断本身就够安全。
	return Slots.IsValidIndex(SlotIndex) ? Slots[SlotIndex].Get() : nullptr;
}


UCS_CubeAbilityDataAsset* UCS_AbilityCollectionComponent::GetSelectedAbility() const
{
	return GetAbilityInSlot(SelectedSlotIndex);
}


bool UCS_AbilityCollectionComponent::HasAbility(FGameplayTag AbilityTag) const
{
	if (!AbilityTag.IsValid())
	{
		return false;
	}

	for (const TObjectPtr<UCS_CubeAbilityDataAsset>& Ability : Slots)
	{
		if (IsValid(Ability.Get()) && Ability->AbilityTag == AbilityTag)
		{
			return true;
		}
	}

	return false;
}


bool UCS_AbilityCollectionComponent::IsSlotUnlocked(int32 SlotIndex) const
{
	return IsValid(GetAbilityInSlot(SlotIndex));
}


TSubclassOf<ACS_CubeProjectile> UCS_AbilityCollectionComponent::GetSelectedProjectileClass() const
{
	if (const UCS_CubeAbilityDataAsset* Ability = GetSelectedAbility())
	{
		return Ability->ProjectileClass;
	}

	// 基础白方块 / 未选中：由控制器决定用什么类兜底。
	return TSubclassOf<ACS_CubeProjectile>();
}


// ==================== 内部 ====================

void UCS_AbilityCollectionComponent::EnsureSlots()
{
	if (Slots.Num() != SlotCount)
	{
		// 扩大时新元素是空指针（= 未解锁），缩小时保留前面的格。
		Slots.SetNum(SlotCount);
	}
}


void UCS_AbilityCollectionComponent::BroadcastSelection()
{
	// 所有切换路径最后都走这里广播，保证"状态已改完"才通知外部。
	OnSelectionChanged.Broadcast(SelectedSlotIndex, GetSelectedAbility());
}
