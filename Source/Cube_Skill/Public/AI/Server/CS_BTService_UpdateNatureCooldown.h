#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTService.h"
#include "GameplayTagContainer.h"
#include "CS_BTService_UpdateNatureCooldown.generated.h"

/** 自然敌人五技能冷却 → 黑板 b*Ready。标签留空视为已就绪，方便先搭树。 */
UCLASS()
class CUBE_SKILL_API UCS_BTService_UpdateNatureCooldown : public UBTService
{
	GENERATED_BODY()

public:
	UCS_BTService_UpdateNatureCooldown();

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FBlackboardKeySelector RootReadyKey;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FBlackboardKeySelector SporeReadyKey;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FBlackboardKeySelector GasReadyKey;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FBlackboardKeySelector VineReadyKey;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FBlackboardKeySelector MeleeReadyKey;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FGameplayTag RootCooldownTag;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FGameplayTag SporeCooldownTag;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FGameplayTag GasCooldownTag;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FGameplayTag VineCooldownTag;

	UPROPERTY(EditAnywhere, Category = "CS|Cooldown")
	FGameplayTag MeleeCooldownTag;

protected:
	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};
