#pragma once

#include "NativeGameplayTags.h"

namespace CSTag
{
	namespace CSAbilities
	{
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ActivateOnGiven);
		
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnemyMelee);

		/**
		 * Boss 远程魔法（黑洞）
		 *
		 * 行为树任务用 TryActivateAbilitiesByTag 按这个标签激活技能，
		 * 和 EnemyMelee 那套触发方式保持一致。
		 */
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(BossMagic);
	}

	/** 屏幕元素效果用的状态标签 */
	namespace CSStatus
	{
		/** 火焰：火墙、喷火、火球命中时驱动镜头前燃烧 */
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Fire);

		/** 雷电：电脉冲、天雷、电弧、闪现路径命中时驱动镜头前电弧 */
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lightning);

		/** 中毒：站进自然敌人的毒气区时驱动镜头前毒雾 */
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Poison);
	}
}
