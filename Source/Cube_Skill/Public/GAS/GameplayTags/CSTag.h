#pragma once

#include "NativeGameplayTags.h"

namespace CSTag
{
	namespace CSAbilities
	{
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ActivateOnGiven);
		
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnemyMelee);
	}

	/** 屏幕元素效果用的状态标签 */
	namespace CSStatus
	{
		/** 火焰：火墙、喷火、火球命中时驱动屏幕边缘燃烧 */
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fire);
	}
}
