// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CS_StatusTypes.generated.h"

class ACS_EnemyCharacter;
class UNiagaraSystem;

/**
 * 状态种类
 *
 * 只描述“这个状态怎么执行”，不描述它是什么元素。
 * 元素与状态的区别由 FCSStatusDef::bAttachable 表达。
 */
UENUM(BlueprintType)
enum class ECS_StatusKind : uint8
{
	/** 可挂载的元素（火 / 自然）；雷也可挂 false 表达“只触发不存” */
	Element			UMETA(DisplayName = "Element"),

	/** 周期伤害（毒 / 灼烧） */
	PeriodicDamage	UMETA(DisplayName = "Periodic Damage"),

	/** 速度修正（减速） */
	SpeedModifier	UMETA(DisplayName = "Speed Modifier"),

	/** 僵直（导电） */
	Stun			UMETA(DisplayName = "Stun"),

	/**
	 * 爆炸表现
	 *
	 * 只作为「爆炸长什么样」的定义存在于状态表里，配合 bAttachable = false，
	 * 永远不会进入状态容器（不会被挂到敌人身上、不参与 Tick）。
	 * 反应规则用 ResultStatusTag 指向它，取它的 MarkFX 播一次爆炸。
	 */
	ExplosionFX		UMETA(DisplayName = "Explosion (Presentation)")
};

/** 反应执行方式 */
UENUM(BlueprintType)
enum class ECS_ReactionKind : uint8
{
	/** 范围爆炸：以被反应者为圆心结算一次雷属性伤害 */
	Explosion		UMETA(DisplayName = "Explosion"),

	/** 给被反应者施加一个结果状态（灼烧 / 导电） */
	ApplyStatus		UMETA(DisplayName = "Apply Status")
};

/**
 * 一个状态的完整定义
 *
 * 所有数值都由这里提供；组件内部不再写死任何伤害 / 时长。
 * 元素重复命中只刷新时长，不叠层（叠层 = 0）。
 */
USTRUCT(BlueprintType)
struct FCSStatusDef
{
	GENERATED_BODY()

	/** 对应 GameplayTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	FGameplayTag StatusTag;

	/** 执行方式 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	ECS_StatusKind Kind = ECS_StatusKind::Element;

	/**
	 * 是否可挂载
	 *
	 * 雷 = false：只作为“新来的元素”参与反应，不进入容器。
	 * 代码里没有对雷的特判，全部走这一个开关。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	bool bAttachable = true;

	/** 持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0.0", Units = "s"))
	float Duration = 10.f;

	/** 每跳伤害（周期伤害用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0.0"))
	float DamagePerTick = 0.f;

	/** 跳伤间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0.05", Units = "s"))
	float TickInterval = 0.5f;

	/** 减速比例（0~1，0.5 = 速度减半） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SlowRatio = 0.f;

	/** 挂载时附带的载荷状态（自然 → 毒 + 减速） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	TArray<FGameplayTag> OnApplyStatusTags;

	/** 挂在敌人身上的标记特效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status")
	TObjectPtr<UNiagaraSystem> MarkFX = nullptr;

	/** 标记特效统一缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Status", meta = (ClampMin = "0.01"))
	float MarkFXScale = 1.f;
};

/**
 * 一条反应规则
 *
 * 语义：新来的元素 IncomingTag 命中时，若敌人身上已有 RequiredTag，
 * 就按 Kind 执行结果，并按标记消耗参与属性。
 *
 * 职责边界：这里只写【条件 + 结果】，不写表现。
 * 表现由 ResultStatusTag 指向状态表里那条定义提供（爆炸取它的 MarkFX）。
 */
USTRUCT(BlueprintType)
struct FCSReactionRule
{
	GENERATED_BODY()

	/** 新来的元素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	FGameplayTag IncomingTag;

	/** 敌人身上必须已有的元素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	FGameplayTag RequiredTag;

	/** 执行方式 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	ECS_ReactionKind Kind = ECS_ReactionKind::ApplyStatus;

	/**
	 * 结果状态
	 *
	 * ApplyStatus：真正会被挂上的状态（灼烧 / 导电）；
	 * Explosion  ：指向状态表里的「爆炸表现」行（bAttachable=false），
	 *              只用来取它的 MarkFX 播特效，不会挂到敌人身上。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	FGameplayTag ResultStatusTag;

	/** 是否消耗新来的元素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	bool bConsumeIncoming = true;

	/** 是否消耗已有元素 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	bool bConsumeRequired = true;

	/**
	 * 结果状态是否继承毒的剩余时间
	 *
	 * 灼烧用：它本质是“伤害更高的毒”，持续时间取敌人身上毒的剩余时间。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction")
	bool bInheritPoisonTime = false;

	/** 爆炸半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction", meta = (ClampMin = "1.0", Units = "cm"))
	float Radius = 400.f;

	/** 爆炸伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Reaction", meta = (ClampMin = "0.0"))
	float Damage = 25.f;
};

/**
 * 一次元素命中的上下文
 *
 * 伤害归属：DamageCauser = InstigatorPawn（玩家角色），
 * EventInstigator = InstigatorController（玩家控制器）。
 * 元素标签单独传递，不写入引擎的 DamageType。
 */
USTRUCT(BlueprintType)
struct FCSElementHitContext
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<ACS_EnemyCharacter> Target = nullptr;

	UPROPERTY()
	float Damage = 0.f;

	UPROPERTY()
	FGameplayTag ElementTag;

	/** 实际造成本次命中的 Actor（火舌 / 方块 / 轨迹组），仅用于表现与日志 */
	UPROPERTY()
	TObjectPtr<AActor> DamageSource = nullptr;

	/** 玩家角色 → DamageCauser */
	UPROPERTY()
	TObjectPtr<APawn> InstigatorPawn = nullptr;

	/** 玩家控制器 → EventInstigator */
	UPROPERTY()
	TObjectPtr<AController> InstigatorController = nullptr;

	/** 是否附带元素载荷（轨迹挂自然时传 false） */
	UPROPERTY()
	bool bApplyPayload = true;

	/** 爆炸连锁深度 */
	UPROPERTY()
	int32 ChainDepth = 0;
};

/** 属性系统的标签查询（集中在这里，避免到处写字符串） */
namespace CSElementTags
{
	inline FGameplayTag Fire()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Cube.Fire"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Nature()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Cube.Nature"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Lightning()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Cube.Lightning"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Poison()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Status.Poison"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Slow()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Status.Slow"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Burn()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Status.Burn"), /*ErrorIfNotFound=*/false);
	}

	inline FGameplayTag Conduct()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Status.Conduct"), /*ErrorIfNotFound=*/false);
	}

	/**
	 * 爆炸的标签（状态表里那条"爆炸表现"行的 tag）
	 *
	 * 它不是一个会被挂上的状态（bAttachable=false），
	 * 只是给反应规则当 ResultStatusTag 用：
	 *   条件在 FCSReactionRule（雷 + 火），
	 *   表现在这条状态行的 MarkFX。
	 */
	inline FGameplayTag Explosion()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("CSTags.Status.Explosion"), /*ErrorIfNotFound=*/false);
	}
}
