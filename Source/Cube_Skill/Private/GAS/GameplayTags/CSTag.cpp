#include "GAS/GameplayTags/CSTag.h"

namespace CSTag
{
	namespace CSAbilities
	{
		UE_DEFINE_GAMEPLAY_TAG(ActivateOnGiven,"CSTags.CSAbilities.ActivateOnGiven");
		
		UE_DEFINE_GAMEPLAY_TAG(EnemyMelee,"CSTags.CSAbilities.EnemyMelee");
	}

	namespace CSStatus
	{
		UE_DEFINE_GAMEPLAY_TAG(Fire, "CSTags.CSStatus.Fire");

		UE_DEFINE_GAMEPLAY_TAG(Lightning, "CSTags.CSStatus.Lightning");

		UE_DEFINE_GAMEPLAY_TAG(Poison, "CSTags.CSStatus.Poison");
	}
}
