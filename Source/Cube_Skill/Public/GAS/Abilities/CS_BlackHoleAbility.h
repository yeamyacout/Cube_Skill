#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Engine/TimerHandle.h"
#include "CS_BlackHoleAbility.generated.h"

class ACS_BlackHoleActor;
class APawn;
class UAnimMontage;

/**
 * Boss 远程魔法：在玩家当前位置生成黑洞，1 秒后坍塌
 *
 * 职责边界：
 *   - 本技能只负责「选目标 → 可选播施法蒙太奇 → 在目标脚底生成黑洞」
 *   - 吸附、伤害、销毁都由 ACS_BlackHoleActor 自己计时完成
 *
 * 为什么不把 1 秒预警挂在技能上：
 *   Boss 放完技能就该回去做别的事。技能实例如果一直占着到坍塌结束，
 *   同一时刻就没法存在第二个黑洞，而且 Boss 的其它技能会被卡住。
 *   所以技能在「黑洞已生成 + 施法蒙太奇播完」时结束，之后全靠 Actor 自己跑。
 *
 * 触发方式：
 *   自带资产标签 CSTags.CSAbilities.BossMagic，
 *   行为树任务里用 TryActivateAbilitiesByTag 激活即可（和 EnemyMelee 一致）。
 */
UCLASS(Blueprintable)
class CUBE_SKILL_API UCS_BlackHoleAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UCS_BlackHoleAbility();

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;

protected:
	/** 蒙太奇正常播完 → 等黑洞生成后收尾。 */
	UFUNCTION()
	void HandleMontageCompleted();

	/** 蒙太奇被打断：还没生成黑洞就取消技能，已经生成了就让黑洞自己跑完。 */
	UFUNCTION()
	void HandleMontageInterrupted();

	UFUNCTION()
	void HandleMontageCancelled();

	/** 延迟到点：生成黑洞。 */
	void HandleSpawnDelayFinished();

	void SpawnBlackHole();

	/** 事件里带目标优先用它，否则默认取玩家。 */
	APawn* ResolveTarget(const FGameplayEventData* TriggerEventData) const;

	/** 生成完 + 蒙太奇播完，两个条件都满足才结束技能。 */
	void TryFinishAbility();

	/** 黑洞 Actor 类。留空则技能什么也不生成（会在日志里警告）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|BlackHole")
	TSubclassOf<ACS_BlackHoleActor> BlackHoleClass;

	/** 施法蒙太奇（可选）。为空则生成黑洞后立刻结束技能。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|BlackHole")
	TObjectPtr<UAnimMontage> CastMontage;

	/** 技能激活后多久生成黑洞（秒），用来对齐蒙太奇的出手帧。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|BlackHole", meta = (ClampMin = "0.0", Units = "s"))
	float SpawnDelay = 0.15f;

	/**
	 * 技能正常结束时向自己发送的 GameplayEvent 标签（可选）
	 *
	 * 现有 Boss 行为树任务是「按 Tag 激活技能 → 等技能发事件 → 任务结束」的写法
	 * （见 BTTask_BossMelee 里的 AbilityAsync_WaitGameplayEvent）。
	 * 把行为树任务监听的标签填到这里，就能直接复用那套任务，不用改蓝图。
	 * 留空则不发事件。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|BlackHole")
	FGameplayTag FinishEventTag;

private:
	FTimerHandle SpawnTimerHandle;

	/**
	 * 生成位置在 SpawnDelay 到点那一刻才取（用玩家当前脚底）。
	 * 生成之后位置固定，不再跟随玩家 —— 玩家之后跑出去就是躲掉了。
	 */
	TWeakObjectPtr<APawn> PendingTarget;

	bool bBlackHoleSpawned = false;
	bool bMontageFinished = false;

	/** 完成事件只发一次：EndAbility 重写里先于 Super 执行，重复调用会重复发送。 */
	bool bFinishEventSent = false;
};
