// Fill out your copyright notice in the Description page of Project Settings.


#include "Status/CS_StatusDataAsset.h"

#include "NiagaraSystem.h"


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

	// 雷 + 火 = 爆炸：消耗火，对范围内敌人结算一次雷伤
	FCSReactionRule Explosion;
	Explosion.IncomingTag = CSElementTags::Lightning();
	Explosion.RequiredTag = CSElementTags::Fire();
	Explosion.Kind = ECS_ReactionKind::Explosion;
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

	// 默认标记特效：路径与旧自然方块保持一致，没配资产也能看到反馈
	for (FCSStatusDef& Def : OutStatuses)
	{
		if (Def.MarkFX)
		{
			continue;
		}

		if (Def.StatusTag.MatchesTagExact(CSElementTags::Poison()))
		{
			Def.MarkFX = LoadObject<UNiagaraSystem>(nullptr,
				TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Teal.NS_Absorption_Teal"));
		}
		else if (Def.StatusTag.MatchesTagExact(CSElementTags::Slow()))
		{
			Def.MarkFX = LoadObject<UNiagaraSystem>(nullptr,
				TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Blue.NS_Absorption_Blue"));
		}
		else if (Def.StatusTag.MatchesTagExact(CSElementTags::Nature()))
		{
			Def.MarkFX = LoadObject<UNiagaraSystem>(nullptr,
				TEXT("/Game/AbsorbtionFX/FX/NS_Absorption_Orange.NS_Absorption_Orange"));
		}
	}
}
