// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Ability/CS_CubeAbilityDataAsset.h"
#include "CS_AbilityCollectionComponent.generated.h"

class ACS_CubeProjectile;

/** 新能力解锁（读档/获得时会广播） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCSOnAbilityGranted, UCS_CubeAbilityDataAsset*, Ability);

/**
 * 选中状态变化
 *
 * SlotIndex = -1 表示"基础白方块"（按 T 切回默认时也会广播这一次）。
 * UI 靠它播切换动画，手部方块靠它换颜色。
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCSOnAbilitySelectionChanged,
	int32, SlotIndex, UCS_CubeAbilityDataAsset*, Ability);

/**
 * UCS_AbilityCollectionComponent - 玩家"已获得哪些能力 + 当前选中哪个"
 *
 * ============ 职责 ============
 *
 * 只做数据：三格固定槽位、每格的解锁状态、当前选中格、切换时广播。
 * 不生成方块、不碰输入、不碰表现 —— 那些由控制器转发和表现层订阅完成。
 *
 * ============ 为什么挂在角色上而不是控制器上 ============
 *
 * 和项目里 ElementComponent / HealthComponent / CubeRotationComponent 一致：
 * 能力属于"这个角色拥有了什么"，控制器只是转按键盘。
 * 以后敌人要"拥有能力"时，把同一个组件挂到敌人身上即可，不用复制逻辑。
 *
 * ============ 槽位为什么固定三格 ============
 *
 * 数字键 1/2/3 与槽位一一对应，UI 栏位也固定三格；
 * 未获得 = 空指针（锁住），获得 = 写入对应格。
 * 这样槽位不会因为获得顺序而滑动，UI 布局永远稳定。
 *
 * ============ 选中态是唯一权威 ============
 *
 * -1（基础白方块）/ 0~2（属性能力）都由本组件持有，
 * 控制器不再自己维护一份，避免两边不同步。
 */
UCLASS(ClassGroup = (CS), meta = (BlueprintSpawnableComponent), DisplayName = "CS 能力集合")
class CUBE_SKILL_API UCS_AbilityCollectionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCS_AbilityCollectionComponent();

	virtual void BeginPlay() override;

	// ---------- 获得 ----------

	/**
	 * 解锁一个能力，写入它自己的槽位，并立刻选中它
	 *
	 * 选中规则与"怎么解锁"无关：击杀掉落、调试键、读档恢复，解锁即选中，
	 * 保证刚拿到的能力马上能用、UI / 手上方块马上跟着变。
	 * 重复解锁同一格不会重复广播，只会把该格刷新成新资产（热更配置时有用），
	 * 也不会把已经选中的别格顶掉。
	 *
	 * @param Ability 能力资产；为空直接忽略
	 * @return 本次是否"新解锁"；已经解锁过、参数非法都返回 false
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	bool GrantAbility(UCS_CubeAbilityDataAsset* Ability);

	/**
	 * 按能力编号（1/2/3）解锁并选中
	 *
	 * 编号就是数字键，也是"启用/未启用"的唯一键：
	 * 传 1 就落在 1 号格，与资产里配了什么字段无关。
	 * 启动配置、调试键、敌人掉落都走这条，保证口径一致。
	 *
	 * @param AbilityNumber 1/2/3；越界直接拒绝并打警告
	 * @return 本次是否"新解锁"
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	bool GrantAbilityByNumber(int32 AbilityNumber, UCS_CubeAbilityDataAsset* Ability);

	// ---------- 选中 ----------

	/** 按槽位选中（数字键 1/2/3）；未解锁或越界直接忽略 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void SelectSlot(int32 SlotIndex);

	/** 按能力标签选中（以后的点击选中用）；找不到就忽略 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void SelectAbility(FGameplayTag AbilityTag);

	/**
	 * 在"基础白方块"和"上次选中的属性槽"之间切换（T 键）
	 *
	 * 上次那个槽如果因为任何原因空了，就退到第一个已解锁的槽。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void ToggleDefault();

	/** 回到基础白方块（槽位 -1）；本来就在默认则不广播 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void ClearSelection();

	/**
	 * 清空所有已获得的能力并回到基础白方块
	 *
	 * 调试用（配合 G/H/J/B/L）：锁回三格，并把 Gem 之类的表现一并收起来。
	 * 不管之前选没选都会广播一次 OnSelectionChanged，表现层据此做全量刷新。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void ResetAbilities();

	// ---------- 跨关卡保留 ----------

	/**
	 * 把当前三格状态打到 GameInstance（切关 / 死亡重载后还能拿回来）
	 *
	 * 不需要手工调：解锁和切换选中都会自动写一次，保证"最后一次变化"永远被记住。
	 * 这样就不必为"出口光圈切关""死亡重载""蓝图里 OpenLevel"每条离开路径各补一次保存。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Persist")
	void PersistAbilityStateToGameInstance();

	/**
	 * 从 GameInstance 恢复三格状态
	 *
	 * @return 是否有可恢复的数据；false 表示这是新档，保持当前状态（三格全锁）
	 *
	 * 注意：恢复完成**不广播** OnSelectionChanged。
	 * 原因是调用点在玩家角色的 BeginPlay 里，紧接着就会用
	 * ApplyAbilityVisualSlot(..., bInstant=true) 和 RefreshAbilityGems() 做一次全量刷新；
	 * 这里再广播一次只会让表现层重复播一遍切换动画。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Persist")
	bool RestoreAbilityStateFromGameInstance();

	// ---------- 查询 ----------

	/** 某格的能力；未解锁或越界返回空 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	UCS_CubeAbilityDataAsset* GetAbilityInSlot(int32 SlotIndex) const;

	/** 当前选中的能力；处于基础白方块时返回空 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	UCS_CubeAbilityDataAsset* GetSelectedAbility() const;

	/** 当前选中槽位；-1 = 基础白方块 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	int32 GetSelectedSlotIndex() const { return SelectedSlotIndex; }

	/** 是否已获得某个能力 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	bool HasAbility(FGameplayTag AbilityTag) const;

	/** 该槽位是否已解锁 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	bool IsSlotUnlocked(int32 SlotIndex) const;

	/** 当前应发射的方块类；处于基础白方块或配置缺失时返回空，由控制器兜底 */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	TSubclassOf<ACS_CubeProjectile> GetSelectedProjectileClass() const;

	/** 槽位总数（固定 3） */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	int32 GetSlotCount() const { return SlotCount; }

	// ---------- 事件 ----------

	UPROPERTY(BlueprintAssignable, Category = "CS|Ability")
	FCSOnAbilityGranted OnAbilityGranted;

	UPROPERTY(BlueprintAssignable, Category = "CS|Ability")
	FCSOnAbilitySelectionChanged OnSelectionChanged;

	// ---------- 配置 ----------

	/**
	 * 能力目录（三个编号各对应一项，也可以用来测试）
	 *
	 * 数组顺序就是能力编号：第 1 项 = 1 号、第 2 项 = 2 号、第 3 项 = 3 号。
	 * 空着的位置 = 该编号没有能力定义。
	 *
	 * 注意：填了不等于解锁。默认启动时三格全锁，
	 * 只有把关掉 bAutoUnlockStartingAbilities 打开，才会在 BeginPlay 自动解锁。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|Ability")
	TArray<TObjectPtr<UCS_CubeAbilityDataAsset>> StartingAbilities;

	/**
	 * 开局是否自动解锁上述能力
	 *
	 * 默认 false：新档应该是"三格全锁"，靠击杀 / 调试键解锁。
	 * 测试想看全部能力时再勾上。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability")
	bool bAutoUnlockStartingAbilities = false;

	/** 打开后在 Output Log 里打印获得 / 切换过程，排查用 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Ability|Debug")
	bool bLogDebug = false;

	/**
	 * 是否把能力状态跨关卡保留
	 *
	 * 只有玩家身上这份要开。以后敌人也挂这个组件（继承玩家能力）时必须关掉，
	 * 否则敌人身上的空槽位会把玩家的进度覆盖成"全锁"。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|Ability|Persist")
	bool bPersistAcrossLevels = true;

protected:
	/** 三格固定槽位；空指针 = 未获得 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "CS|Ability|State")
	TArray<TObjectPtr<UCS_CubeAbilityDataAsset>> Slots;

	/** 当前选中槽位，-1 = 基础白方块 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "CS|Ability|State")
	int32 SelectedSlotIndex = -1;

	/** 上一次选中的属性槽（T 键回切用），可能已被清空，所以只当提示用 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "CS|Ability|State")
	int32 LastSpecialSlotIndex = -1;

private:
	/** 保证 Slots 长度恒为三格：构造时铺一次，蓝图改过长度后运行时再对齐 */
	void EnsureSlots();

	/** 把当前选中态广播出去（切换逻辑只改状态，广播集中在这里） */
	void BroadcastSelection();

	/** 槽位总数 */
	static constexpr int32 SlotCount = 3;
};
