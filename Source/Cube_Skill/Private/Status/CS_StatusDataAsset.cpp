// Fill out your copyright notice in the Description page of Project Settings.


#include "Status/CS_StatusDataAsset.h"


void UCS_StatusSetDataAsset::BuildDefaultContent(TArray<FCSStatusDef>& OutStatuses,
	TArray<FCSReactionRule>& OutReactions)
{
	OutStatuses.Reset();
	OutReactions.Reset();

	// 火元素：可挂载，无周期伤害
	FCSStatusDef Fire;
	Fire.StatusTag = CSElementTags::Fire();
	Fire.Kind = ECS_StatusKind::Element;
	Fire.Duration = 10.f;
	OutStatuses.Add(Fire);

	// 自然元素：可挂载，附带毒 + 减速
	FCSStatusDef Nature;
	Nature.StatusTag = CSElementTags::Nature();
	Nature.Kind = ECS_StatusKind::Element;
	Nature.Duration = 10.f;
	Nature.OnApplyStatusTags.Add(CSElementTags::Poison());
	Nature.OnApplyStatusTags.Add(CSElementTags::Slow());
	OutStatuses.Add(Nature);

	// 雷：不是“特殊”，只是不可挂载；仍按同一条反应流程参与
	FCSStatusDef Lightning;
	Lightning.StatusTag = CSElementTags::Lightning();
	Lightning.Kind = ECS_StatusKind::Element;
	Lightning.bAttachable = false;
	Lightning.Duration = 0.f;
	OutStatuses.Add(Lightning);

	// 毒：3 秒共 25 伤害，0.5 秒一跳
	FCSStatusDef Poison;
	Poison.StatusTag = CSElementTags::Poison();
	Poison.Kind = ECS_StatusKind::PeriodicDamage;
	Poison.Duration = 3.f;
	Poison.TickInterval = 0.5f;
	Poison.DamagePerTick = 25.f / 6.f;
	OutStatuses.Add(Poison);

	// 减速：50%，3 秒
	FCSStatusDef Slow;
	Slow.StatusTag = CSElementTags::Slow();
	Slow.Kind = ECS_StatusKind::SpeedModifier;
	Slow.Duration = 3.f;
	Slow.SlowRatio = 0.5f;
	OutStatuses.Add(Slow);

	// 灼烧：本质是“伤害更高的毒”，时长在反应时继承毒的剩余时间
	FCSStatusDef Burn;
	Burn.StatusTag = CSElementTags::Burn();
	Burn.Kind = ECS_StatusKind::PeriodicDamage;
	Burn.Duration = 3.f;
	Burn.TickInterval = 0.5f;
	Burn.DamagePerTick = 5.f;
	OutStatuses.Add(Burn);

	// 导电：僵直 2 秒
	FCSStatusDef Conduct;
	Conduct.StatusTag = CSElementTags::Conduct();
	Conduct.Kind = ECS_StatusKind::Stun;
	Conduct.Duration = 2.f;
	OutStatuses.Add(Conduct);

	// 爆炸表现：不是会被挂上的状态（bAttachable=false + Kind=ExplosionFX），
	// 只在状态表里占一行「爆炸长什么样」，给反应规则当 ResultStatusTag 用。
	// MarkFX 和其它状态一样留给资产配，代码不写死任何特效。
	FCSStatusDef ExplosionDef;
	ExplosionDef.StatusTag = CSElementTags::Explosion();
	ExplosionDef.Kind = ECS_StatusKind::ExplosionFX;
	ExplosionDef.bAttachable = false;
	ExplosionDef.Duration = 0.f;
	OutStatuses.Add(ExplosionDef);

	// 雷 + 火 = 爆炸：消耗火，对范围内敌人结算一次雷伤
	// 条件只写在这里；表现取自 ResultStatusTag 指向的那条「爆炸表现」状态的 MarkFX。
	FCSReactionRule Explosion;
	Explosion.IncomingTag = CSElementTags::Lightning();
	Explosion.RequiredTag = CSElementTags::Fire();
	Explosion.Kind = ECS_ReactionKind::Explosion;
	Explosion.ResultStatusTag = CSElementTags::Explosion();
	Explosion.bConsumeIncoming = false;
	Explosion.bConsumeRequired = true;
	Explosion.Radius = 400.f;
	Explosion.Damage = 25.f;
	OutReactions.Add(Explosion);

	// 雷 + 自然 = 导电：消耗自然，施加僵直
	FCSReactionRule ConductRule;
	ConductRule.IncomingTag = CSElementTags::Lightning();
	ConductRule.RequiredTag = CSElementTags::Nature();
	ConductRule.Kind = ECS_ReactionKind::ApplyStatus;
	ConductRule.ResultStatusTag = CSElementTags::Conduct();
	ConductRule.bConsumeIncoming = true;
	ConductRule.bConsumeRequired = true;
	OutReactions.Add(ConductRule);

	// 火 + 自然 = 灼烧：把自然载荷里的毒转化为灼烧，继承剩余时间
	FCSReactionRule BurnByFire;
	BurnByFire.IncomingTag = CSElementTags::Fire();
	BurnByFire.RequiredTag = CSElementTags::Nature();
	BurnByFire.Kind = ECS_ReactionKind::ApplyStatus;
	BurnByFire.ResultStatusTag = CSElementTags::Burn();
	BurnByFire.bInheritPoisonTime = true;
	OutReactions.Add(BurnByFire);

	// 自然 + 火 = 灼烧（同样的规则，不看先后）
	FCSReactionRule BurnByNature;
	BurnByNature.IncomingTag = CSElementTags::Nature();
	BurnByNature.RequiredTag = CSElementTags::Fire();
	BurnByNature.Kind = ECS_ReactionKind::ApplyStatus;
	BurnByNature.ResultStatusTag = CSElementTags::Burn();
	BurnByNature.bInheritPoisonTime = true;
	OutReactions.Add(BurnByNature);

	// 注意：这里【不】给状态填任何默认 MarkFX。
	// 以前这里写死了 Poison→Teal / Slow→Blue / Nature→Orange，
	// 结果是"数据资产里没配也会突然冒出特效"，策划改了资产也以为没生效。
	// 现在规则是唯一来源：资产里配了就播，没配就不播。
}


void UCS_StatusSetDataAsset::MergeDefaultContent(TArray<FCSStatusDef>& InOutStatuses,
	TArray<FCSReactionRule>& InOutReactions)
{
	TArray<FCSStatusDef> DefaultStatuses;
	TArray<FCSReactionRule> DefaultReactions;
	BuildDefaultContent(DefaultStatuses, DefaultReactions);

	// 状态：按 StatusTag 精确匹配。
	// 已存在的行【原样保留】——策划手填的 MarkFX / 时长 / 伤害一律不覆盖，
	// 否则重跑一次命令let 就会把资产里的配置清回去（踩过一次）。
	for (const FCSStatusDef& Default : DefaultStatuses)
	{
		const bool bExists = InOutStatuses.ContainsByPredicate(
			[&Default](const FCSStatusDef& Existing)
			{
				return Existing.StatusTag.MatchesTagExact(Default.StatusTag);
			});

		if (!bExists)
		{
			InOutStatuses.Add(Default);
		}
	}

	// 反应：按 (IncomingTag, RequiredTag) 匹配，不比较 Kind——
	// 策划把执行方式改过也应该保留。
	for (const FCSReactionRule& Default : DefaultReactions)
	{
		FCSReactionRule* Existing = InOutReactions.FindByPredicate(
			[&Default](const FCSReactionRule& Rule)
			{
				return Rule.IncomingTag.MatchesTagExact(Default.IncomingTag)
					&& Rule.RequiredTag.MatchesTagExact(Default.RequiredTag);
			});

		if (!Existing)
		{
			InOutReactions.Add(Default);
			continue;
		}

		// 只补空的结果标签：这是"反应能触发、但查不到表现"最常见的原因。
		// 已有非空值以资产为准，不覆盖。
		if (!Existing->ResultStatusTag.IsValid())
		{
			Existing->ResultStatusTag = Default.ResultStatusTag;
		}
	}
}
