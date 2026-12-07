// Fill out your copyright notice in the Description page of Project Settings.


#include "Components/CS_AbilityCollectionComponent.h"

#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Engine/World.h"
#include "Player/CS_GameInstance.h"
#include "Projectile/CS_CubeProjectile.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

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

	// 已经有跨关卡快照时绝对不能自动解锁。
	// 解锁会立刻写穿到 GameInstance，等于用"测试配置"把玩家的真实进度覆盖掉；
	// 随后玩家角色再从这份被污染的快照恢复，进度就真的丢了。
	// 有快照时以快照为准，交给 ACS_PlayerCharacter::BeginPlay 去恢复。
	if (UWorld* World = GetWorld())
	{
		if (const UCS_GameInstance* GI = World->GetGameInstance<UCS_GameInstance>())
		{
			if (GI->HasAbilityState())
			{
				return;
			}
		}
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

	// 新解锁时 SelectSlot -> BroadcastSelection 已经写穿过一次；
	// 只有"同一格被刷新成别的资产"这种不广播的情况才需要在这里补一次，
	// 否则每解锁一个能力会连打两条一样的进度日志。
	if (!bNewlyUnlocked)
	{
		PersistAbilityStateToGameInstance();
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

	// 选中变化也是一次"进度变化"：切关后要回到同一个能力上，
	// 所以和获得能力一样，在状态定稿的这一刻写穿。
	PersistAbilityStateToGameInstance();
}


// ==================== 跨关卡保留 ====================

void UCS_AbilityCollectionComponent::PersistAbilityStateToGameInstance()
{
	if (!bPersistAcrossLevels)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UCS_GameInstance* GI = World->GetGameInstance<UCS_GameInstance>();
	if (!GI)
	{
		return;
	}

	FCSSavedAbilityState State;
	State.Slots.SetNum(SlotCount);
	for (int32 Index = 0; Index < SlotCount; ++Index)
	{
		UCS_CubeAbilityDataAsset* Ability = GetAbilityInSlot(Index);

		FCSSavedAbilitySlot& Slot = State.Slots[Index];

		if (!IsValid(Ability))
		{
			continue;
		}

		// 记录解锁过哪几格：编号按槽位固定算出（下标 + 1），
		// 它是唯一可靠的"解锁标记"——即使资产是运行时临时对象也能靠它重建。
		Slot.AbilityNumber = Index + 1;

		// 进程内的快路径（可能被 GC 置空，恢复端会校验）
		Slot.Resolved = Ability;

		/*
		 * 只有"真实存在的资产"才记路径。
		 *
		 * 调试键 NewObject 出来的对象挂在 PIE 世界包上（Outer 是玩家控制器），
		 * 它的路径切关后就失效了；把它记下来只会让恢复时白跑一次 TryLoad
		 * 并留下一条加载失败的警告。
		 */
		const UPackage* Package = Ability->GetPackage();
		if (Package
			&& Package != GetTransientPackage()
			&& !Package->HasAnyPackageFlags(PKG_PlayInEditor))
		{
			Slot.AssetPath = FSoftObjectPath(Ability);
		}
	}

	// 选中态也一起存：玩家切关后应该回到同一个能力上，
	// 而不是每次都退回基础白方块。
	State.SelectedSlotIndex = SelectedSlotIndex;

	GI->SaveAbilityState(State);
}


bool UCS_AbilityCollectionComponent::RestoreAbilityStateFromGameInstance()
{
	if (!bPersistAcrossLevels)
	{
		// 关掉保留时不打日志：这是正常配置（例如敌人身上的同款组件）
		return false;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	UCS_GameInstance* GI = World->GetGameInstance<UCS_GameInstance>();
	if (!GI || !GI->HasAbilityState())
	{
		// 没有快照 = 新档（或刚清过进度），保持出厂状态：三格全锁。
		// 打一条 Log 而不是静默返回：排查"能力为什么没带过来"时就靠它区分
		// "本来就没存"和"存了但恢复失败"。
		UE_LOG(LogCSAbilityCollection, Log,
			TEXT("没有可恢复的能力快照，保持三格全锁（%s）"),
			GI ? TEXT("GameInstance 里没有解锁记录") : TEXT("拿不到 CS_GameInstance"));
		return false;
	}

	const FCSSavedAbilityState& Saved = GI->GetAbilityState();

	EnsureSlots();

	// 逐格覆盖而不是整体赋值：EnsureSlots 保证长度恒为三格，
	// 存档里长度异常（比如以后扩展成 4 格）时也不会把 Slots 弄乱。
	//
	// 每格三级解析，越往后越兜底（这是"能力切关消失"的修复核心）：
	//   1) Resolved 还在——同进程内实时资产，直接拿来用，零开销；
	//   2) 真实 DA 资产的路径还在——切关后重新加载，热重载 / 资产迁移也能跟上；
	//   3) 只剩编号——调试键 NewObject 出来的临时资产已随上个世界一起销毁，
	//      按编号重建一份内置默认能力，保证"调试解锁的能力"同样能跨关。
	int32 RebuiltCount = 0;
	for (int32 Index = 0; Index < SlotCount; ++Index)
	{
		if (!Saved.Slots.IsValidIndex(Index))
		{
			Slots[Index] = nullptr;
			continue;
		}

		const FCSSavedAbilitySlot& SavedSlot = Saved.Slots[Index];

		UCS_CubeAbilityDataAsset* Ability = SavedSlot.Resolved.Get();

		if (!IsValid(Ability) && SavedSlot.AssetPath.IsValid())
		{
			Ability = Cast<UCS_CubeAbilityDataAsset>(SavedSlot.AssetPath.TryLoad());
		}

		if (!IsValid(Ability) && SavedSlot.AbilityNumber > 0)
		{
			// Outer 用组件自己：重建出来的资产要跟着玩家角色一起被引用，
			// 否则下一帧就可能被 GC 收走。
			Ability = UCS_CubeAbilityDataAsset::CreateDefaultAbility(this, SavedSlot.AbilityNumber);
			++RebuiltCount;
		}

		Slots[Index] = Ability;
	}

	if (RebuiltCount > 0)
	{
		UE_LOG(LogCSAbilityCollection, Warning,
			TEXT("%d 个能力是运行时临时资产（调试键解锁），原有的对象已随上个世界销毁，"
				 "已按内置默认能力重建。要保留自定义配置请改用项目里的 DA 资产。"),
			RebuiltCount);
	}

	// 选中槽位要校验：存档里那个格子可能已经空了（配置改动、资产被删），
	// 这种情况退回基础白方块，而不是选中一个不存在的槽。
	const bool bSelectedValid =
		Saved.SelectedSlotIndex >= 0
		&& Saved.SelectedSlotIndex < SlotCount
		&& IsValid(Slots[Saved.SelectedSlotIndex].Get());

	SelectedSlotIndex = bSelectedValid ? Saved.SelectedSlotIndex : -1;
	LastSpecialSlotIndex = SelectedSlotIndex;

	int32 UnlockedCount = 0;
	for (const TObjectPtr<UCS_CubeAbilityDataAsset>& Slot : Slots)
	{
		if (Slot != nullptr)
		{
			++UnlockedCount;
		}
	}

	UE_LOG(LogCSAbilityCollection, Log,
		TEXT("已恢复跨关卡能力：解锁 %d 格，选中槽位 %d（%s）"),
		UnlockedCount, SelectedSlotIndex,
		bSelectedValid ? TEXT("沿用存档") : TEXT("存档选中失效，退回基础白方块"));

	return true;
}
