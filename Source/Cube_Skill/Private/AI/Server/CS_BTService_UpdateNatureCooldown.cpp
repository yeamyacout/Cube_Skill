#include "AI/Server/CS_BTService_UpdateNatureCooldown.h"

#include "AbilitySystemComponent.h"
#include "Actor/CS_NatureSummonCircle.h"
#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"

namespace
{
	bool IsNatureCooldownReady(const UAbilitySystemComponent* AbilitySystem, FGameplayTag CooldownTag)
	{
		if (!CooldownTag.IsValid())
		{
			return true;
		}
		if (!AbilitySystem)
		{
			return false;
		}
		return !AbilitySystem->HasMatchingGameplayTag(CooldownTag);
	}

	void WriteReadyKey(UBlackboardComponent* BlackboardComp, const FBlackboardKeySelector& Key,
		const UAbilitySystemComponent* AbilitySystem, FGameplayTag CooldownTag)
	{
		if (Key.IsSet())
		{
			BlackboardComp->SetValueAsBool(Key.SelectedKeyName, IsNatureCooldownReady(AbilitySystem, CooldownTag));
		}
	}
}

UCS_BTService_UpdateNatureCooldown::UCS_BTService_UpdateNatureCooldown()
{
	NodeName = TEXT("更新自然冷却");
	Interval = 0.5f;
	RandomDeviation = 0.1f;
	bCallTickOnSearchStart = true;
	INIT_SERVICE_NODE_NOTIFY_FLAGS();

	RootReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateNatureCooldown, RootReadyKey));
	SporeReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateNatureCooldown, SporeReadyKey));
	GasReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateNatureCooldown, GasReadyKey));
	VineReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateNatureCooldown, VineReadyKey));
	MeleeReadyKey.AddBoolFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTService_UpdateNatureCooldown, MeleeReadyKey));

	RootReadyKey.SelectedKeyName = TEXT("bRootReady");
	SporeReadyKey.SelectedKeyName = TEXT("bSporeReady");
	GasReadyKey.SelectedKeyName = TEXT("bGasReady");
	VineReadyKey.SelectedKeyName = TEXT("bVineReady");
	MeleeReadyKey.SelectedKeyName = TEXT("bMeleeReady");
}

void UCS_BTService_UpdateNatureCooldown::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		RootReadyKey.ResolveSelectedKey(*BBAsset);
		SporeReadyKey.ResolveSelectedKey(*BBAsset);
		GasReadyKey.ResolveSelectedKey(*BBAsset);
		VineReadyKey.ResolveSelectedKey(*BBAsset);
		MeleeReadyKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		RootReadyKey.InvalidateResolvedKey();
		SporeReadyKey.InvalidateResolvedKey();
		GasReadyKey.InvalidateResolvedKey();
		VineReadyKey.InvalidateResolvedKey();
		MeleeReadyKey.InvalidateResolvedKey();
	}
}

void UCS_BTService_UpdateNatureCooldown::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* Controller = OwnerComp.GetAIOwner();
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	if (!Pawn || !BlackboardComp)
	{
		return;
	}

	const UAbilitySystemComponent* AbilitySystem = Pawn->FindComponentByClass<UAbilitySystemComponent>();
	WriteReadyKey(BlackboardComp, RootReadyKey, AbilitySystem, RootCooldownTag);
	WriteReadyKey(BlackboardComp, GasReadyKey, AbilitySystem, GasCooldownTag);
	WriteReadyKey(BlackboardComp, VineReadyKey, AbilitySystem, VineCooldownTag);
	WriteReadyKey(BlackboardComp, MeleeReadyKey, AbilitySystem, MeleeCooldownTag);

	if (SporeReadyKey.IsSet())
	{
		// 冷却好了还要看场上小怪数量：满了就不允许进孢子分支，
		// 装饰器直接拦住，连蒙太奇都不会播。上限从 Pawn 身上读，不在这里另存一份。
		const bool bCapacityLeft = ACS_NatureSummonCircle::CanSummonMore(Pawn->GetWorld(), Pawn);
		const bool bSporeReady =
			bCapacityLeft && IsNatureCooldownReady(AbilitySystem, SporeCooldownTag);

		BlackboardComp->SetValueAsBool(SporeReadyKey.SelectedKeyName, bSporeReady);
	}
}
