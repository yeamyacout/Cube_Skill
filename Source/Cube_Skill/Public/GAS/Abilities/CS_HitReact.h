#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "CS_HitReact.generated.h"

class UAnimMontage;
class UParticleSystem;
class UCS_HealthComponent;

UCLASS(Blueprintable)
class CUBE_SKILL_API UCS_HitReact : public UGameplayAbility
{
	GENERATED_BODY()

public:
	/** 设为每个角色一个实例，并打上开局自动激活的标签。 */
	UCS_HitReact();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact")
	TObjectPtr<UAnimMontage> HitReactMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact")
	TObjectPtr<UAnimMontage> DeathMontage;

	/** 死亡时留在原地的旧粒子。不跟着敌人销毁。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact")
	TObjectPtr<UParticleSystem> DeathParticle;

	/** 死亡粒子的缩放。1 是原大小。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact")
	FVector DeathParticleScale = FVector(1.f);

	/**
	 * 敌人死亡后尸体停留多久才销毁（秒）
	 *
	 * 用 SetLifeSpan 而不是监听死亡蒙太奇结束来收尸：
	 *   - 停止 PIE 时蒙太奇会被强行打断，回调里 Destroy 会二次注销组件导致引擎断言
	 *   - 没配死亡蒙太奇的敌人也能按时清掉，不会永久残留
	 * 这个值要大于死亡蒙太奇的时长，否则动画会被中途清掉。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact", meta = (ClampMin = "0.1"))
	float DeadBodyLifetime = 5.f;

protected:

	/**
	 * 受击冷却（秒）
	 *
	 * 触发一次受击蒙太奇后，这段时间内不再被新的受击打断。
	 * Boss 靠它避免被玩家连续命中锁死。0 表示不限制。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CS|HitReact", meta = (ClampMin = "0.0", Units = "s"))
	float HitReactCooldown = 0.f;

	/** 上一次触发受击的世界时间（秒） */
	float LastHitReactTime = -1000.f;
	/** 技能激活后开始监听化身身上的生命值变化。 */
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/** 技能结束时解除血量监听。 */
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 血量下降且未致死、不在出招霸体中、受击蒙太奇未在播放时，播放受击蒙太奇。血量到 0 时改为死亡。 */
	UFUNCTION()
	void HandleHealthChanged(float CurrentHealth, float MaxHealth, float Delta);

	/** 停掉行为树和移动，关掉和角色的碰撞，播放死亡蒙太奇，并在原地留下死亡粒子。 */
	void HandleDeath();

	/** 从生命组件上卸掉血量变化监听。 */
	void UnbindHealth();

	TWeakObjectPtr<UCS_HealthComponent> BoundHealth;

	bool bDeathHandled = false;
};
