// Fill out your copyright notice in the Description page of Project Settings.


#include "Components/CS_ElementComponent.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_TrailFXUtility.h"
#include "Status/CS_StatusDataAsset.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSElement, Log, All);

/** 调试可视化总开关：CS.Debug.Elements 1 */
static TAutoConsoleVariable<int32> CVarCSElementDebug(
	TEXT("CS.Debug.Elements"),
	0,
	TEXT("1 = 显示元素状态调试（敌人头顶状态文字、爆炸范围圈）"),
	ECVF_Cheat);

/**
 * 日志详细度：CS.Log.Elements 1
 *
 * 默认只记"反应触发"。火方块停在敌人身上时每 50ms 命中一次，
 * 若每次都打"没有匹配的反应"，一场战斗能刷几千行，所以默认关掉。
 */
static TAutoConsoleVariable<int32> CVarCSElementLog(
	TEXT("CS.Log.Elements"),
	0,
	TEXT("元素属性日志：0=只记录反应触发（默认） 1=额外记录命中了但没匹配到反应的元素（排查用）"),
	ECVF_Cheat);


UCS_ElementComponent::UCS_ElementComponent()
{
	// 只有存在状态时才需要 Tick，创建时先关掉
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 打包只收"引用链"：字符串路径的 LoadObject 不会让 cooker 把资产带进包，
	// 状态表丢了以后，它引用的 MarkFX（火星 / 灼烧 / 自然标记 / 爆炸）会一起丢，
	// 表现就是敌人身上再也挂不上任何属性特效。
	// 这条在 CDO 上建硬引用，cook 时能顺着进包；蓝图里仍然可以覆盖 StatusSet。
	static ConstructorHelpers::FObjectFinder<UCS_StatusSetDataAsset> StatusSetFinder(
		TEXT("/Game/Status/DA_CS_StatusSet.DA_CS_StatusSet"));
	if (StatusSetFinder.Succeeded())
	{
		StatusSet = StatusSetFinder.Object;
	}
}


void UCS_ElementComponent::BeginPlay()
{
	Super::BeginPlay();

	EnsureDefaultStatuses();
	SetComponentTickEnabled(false);
}


// ==================== 默认配置 ====================

void UCS_ElementComponent::EnsureDefaultStatuses()
{
	if (bDefaultsBuilt)
	{
		return;
	}
	bDefaultsBuilt = true;

	// 优先用统一配置资产；没有就退回 C++ 内置默认值。
	// 资产由 CS_CreateStatusSet 命令let 生成，策划改它即可全局生效。
	if (!StatusSet)
	{
		StatusSet = LoadObject<UCS_StatusSetDataAsset>(nullptr,
			TEXT("/Game/Status/DA_CS_StatusSet.DA_CS_StatusSet"));
	}

	// 默认值与编辑器建资产共用同一份构建函数，
	// 保证「组件不配资产」和「资产默认值」永远一致。
	UCS_StatusSetDataAsset::BuildDefaultContent(Statuses, Reactions);
}


const TArray<FCSStatusDef>& UCS_ElementComponent::GetStatusDefs() const
{
	if (StatusSet && StatusSet->Statuses.Num() > 0)
	{
		return StatusSet->Statuses;
	}
	return Statuses;
}


const TArray<FCSReactionRule>& UCS_ElementComponent::GetReactionRules() const
{
	if (StatusSet && StatusSet->Reactions.Num() > 0)
	{
		return StatusSet->Reactions;
	}
	return Reactions;
}


const FCSStatusDef* UCS_ElementComponent::FindStatusDef(const FGameplayTag& StatusTag) const
{
	if (!StatusTag.IsValid())
	{
		return nullptr;
	}

	for (const FCSStatusDef& Def : GetStatusDefs())
	{
		if (Def.StatusTag.MatchesTagExact(StatusTag))
		{
			return &Def;
		}
	}
	return nullptr;
}


ACS_EnemyCharacter* UCS_ElementComponent::GetOwnerEnemy() const
{
	return Cast<ACS_EnemyCharacter>(GetOwner());
}


// ==================== 统一命中 ====================

void UCS_ElementComponent::ApplyElementalHit(const FCSElementHitContext& Context)
{
	ACS_EnemyCharacter* Target = Context.Target;
	if (!IsValid(Target))
	{
		return;
	}

	if (Context.Damage > 0.f)
	{
		AActor* Causer = Context.InstigatorPawn
			? static_cast<AActor*>(Context.InstigatorPawn.Get())
			: Context.DamageSource.Get();

		// 元素标签不进入 DamageType：这里只结算数值，
		// 属性与反应交给下面的 ReceiveHit。
		Target->TakeDamage(Context.Damage, FDamageEvent(), Context.InstigatorController, Causer);
	}

	// 已经死了就不再挂状态
	if (Target->HealthComponent && Target->HealthComponent->IsDead())
	{
		return;
	}

	if (UCS_ElementComponent* Comp = Target->FindComponentByClass<UCS_ElementComponent>())
	{
		Comp->ReceiveHit(Context);
	}
}


void UCS_ElementComponent::ReceiveHit(const FCSElementHitContext& Context)
{
	const FCSStatusDef* IncomingDef = FindStatusDef(Context.ElementTag);
	if (!IncomingDef)
	{
		UE_LOG(LogCSElement, Warning, TEXT("[属性] 未定义的元素标签：%s"),
			*Context.ElementTag.ToString());
		return;
	}

	// 1. 先挂载新元素（雷的 bAttachable=false，这里自然跳过）
	if (IncomingDef->bAttachable)
	{
		ApplyStatusInternal(*IncomingDef, Context.InstigatorPawn,
			Context.InstigatorController, -1.f, Context.bApplyPayload);
	}

	// 2. 按顺序匹配反应；命中第一条即执行并返回
	const FCSReactionRule* Matched = nullptr;
	for (const FCSReactionRule& Rule : GetReactionRules())
	{
		if (!Rule.IncomingTag.IsValid() || !Rule.RequiredTag.IsValid())
		{
			continue;
		}
		if (!Context.ElementTag.MatchesTag(Rule.IncomingTag))
		{
			continue;
		}
		if (!HasStatus(Rule.RequiredTag))
		{
			continue;
		}

		if (!Matched)
		{
			Matched = &Rule;
		}
		else
		{
			// 正常情况下敌人同一时刻最多一个元素，理论上不会出现多条；
			// 这里只提示配置问题，不打断流程。
			UE_LOG(LogCSElement, Warning,
				TEXT("[属性] %s 同时匹配多条反应（%s + %s），只执行第一条"),
				*GetNameSafe(GetOwner()),
				*Context.ElementTag.ToString(), *Rule.RequiredTag.ToString());
		}
	}

	if (Matched)
	{
		ExecuteReaction(*Matched, Context);
	}
	else if (CVarCSElementLog.GetValueOnGameThread() > 0)
	{
		// 没有匹配上也要留痕：否则"反应没触发"只能靠猜。
		// 正常情况=敌人身上没有对应的另一个元素（比如只打了自然，身上没火）。
		// 因为命中频率高（方块停留时每 50ms 一次），默认不打，排查时开 CS.Log.Elements 1。
		UE_LOG(LogCSElement, Log, TEXT("[属性] %s 命中 %s，身上状态=[%s]，没有匹配的反应"),
			*GetNameSafe(GetOwner()), *Context.ElementTag.ToString(),
			*GetStatusTags().ToString());
	}
}


// ==================== 状态 ====================

void UCS_ElementComponent::ApplyStatus(const FGameplayTag& StatusTag, AActor* SourceActor,
	AController* SourceController, bool bApplyPayload, float DurationOverride)
{
	const FCSStatusDef* Def = FindStatusDef(StatusTag);
	if (!Def)
	{
		UE_LOG(LogCSElement, Warning, TEXT("[属性] 未定义的状态：%s"), *StatusTag.ToString());
		return;
	}

	ApplyStatusInternal(*Def, SourceActor, SourceController, DurationOverride, bApplyPayload);
}


void UCS_ElementComponent::ApplyStatusInternal(const FCSStatusDef& Def, AActor* SourceActor,
	AController* SourceController, float DurationOverride, bool bApplyPayload)
{
	if (!Def.StatusTag.IsValid() || !Def.bAttachable)
	{
		// 不可挂载的元素（雷）只参与反应，不进入容器
		return;
	}

	const float NewDuration = DurationOverride > 0.f
		? FMath::Max(0.1f, DurationOverride)
		: Def.Duration;

	// 同状态重复命中：只刷新时长，不叠层
	if (FCSActiveStatus* Existing = ActiveStatuses.Find(Def.StatusTag))
	{
		Existing->RemainingTime = NewDuration;
		Existing->SourceActor = SourceActor;
		Existing->SourceCtrl = SourceController;

		if (Def.Kind == ECS_StatusKind::Stun)
		{
			if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
			{
				Enemy->ApplyStun(NewDuration);
			}
		}

		if (bApplyPayload)
		{
			ApplyPayloads(Def, SourceActor, SourceController);
		}

		OnStatusChanged.Broadcast(GetOwnerEnemy(), Def.StatusTag, true);
		return;
	}

	FCSActiveStatus& NewStatus = ActiveStatuses.Add(Def.StatusTag);
	NewStatus.Tag = Def.StatusTag;
	NewStatus.Kind = Def.Kind;
	NewStatus.RemainingTime = NewDuration;
	NewStatus.TickAccum = 0.f;
	NewStatus.DamagePerTick = Def.DamagePerTick;
	NewStatus.TickInterval = FMath::Max(0.05f, Def.TickInterval);
	NewStatus.SlowRatio = Def.SlowRatio;
	NewStatus.SourceActor = SourceActor;
	NewStatus.SourceCtrl = SourceController;
	NewStatus.MarkFX = Def.MarkFX;

	SpawnMarkFX(NewStatus, Def);

	// 立即生效的状态：减速和僵直在挂上时就生效，不等到下一次 Tick
	if (Def.Kind == ECS_StatusKind::SpeedModifier)
	{
		if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
		{
			if (UCharacterMovementComponent* Move = Enemy->GetCharacterMovement())
			{
				NewStatus.SavedWalkSpeed = Move->MaxWalkSpeed;
				const float Ratio = FMath::Clamp(Def.SlowRatio, 0.f, 1.f);
				Move->MaxWalkSpeed = NewStatus.SavedWalkSpeed * (1.f - Ratio);
			}
		}
	}
	else if (Def.Kind == ECS_StatusKind::Stun)
	{
		if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
		{
			Enemy->ApplyStun(NewDuration);
		}
	}

	// 载荷放在最后：它会继续往 TMap 里添加条目，
	// 之后不能再使用上面的 NewStatus 引用。
	if (bApplyPayload)
	{
		ApplyPayloads(Def, SourceActor, SourceController);
	}

	SetComponentTickEnabled(true);
	OnStatusChanged.Broadcast(GetOwnerEnemy(), Def.StatusTag, true);
}


void UCS_ElementComponent::ApplyPayloads(const FCSStatusDef& Def, AActor* SourceActor,
	AController* SourceController)
{
	for (const FGameplayTag& PayloadTag : Def.OnApplyStatusTags)
	{
		if (!PayloadTag.IsValid() || PayloadTag.MatchesTagExact(Def.StatusTag))
		{
			continue;
		}

		if (const FCSStatusDef* PayloadDef = FindStatusDef(PayloadTag))
		{
			ApplyStatusInternal(*PayloadDef, SourceActor, SourceController, -1.f, true);
		}
	}
}


void UCS_ElementComponent::EndStatusEffects(const FCSActiveStatus& Status)
{
	DestroyMarkFX(const_cast<FCSActiveStatus&>(Status));

	if (Status.Kind == ECS_StatusKind::SpeedModifier)
	{
		if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
		{
			if (UCharacterMovementComponent* Move = Enemy->GetCharacterMovement())
			{
				const float Expected = Status.SavedWalkSpeed * (1.f - FMath::Clamp(Status.SlowRatio, 0.f, 1.f));
				// 只有当前值仍是本次减速写入的值时才还原，
				// 避免覆盖击飞 / 其他系统对速度的临时修改。
				if (FMath::IsNearlyEqual(Move->MaxWalkSpeed, Expected, 1.f))
				{
					Move->MaxWalkSpeed = Status.SavedWalkSpeed;
				}
			}
		}
	}
	else if (Status.Kind == ECS_StatusKind::Stun)
	{
		if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
		{
			Enemy->EndStun();
		}
	}
}


void UCS_ElementComponent::RemoveStatus(FGameplayTag StatusTag)
{
	FCSActiveStatus Removed;
	if (!ActiveStatuses.RemoveAndCopyValue(StatusTag, Removed))
	{
		return;
	}

	EndStatusEffects(Removed);
	OnStatusChanged.Broadcast(GetOwnerEnemy(), StatusTag, false);

	if (ActiveStatuses.Num() == 0)
	{
		SetComponentTickEnabled(false);
	}
}


bool UCS_ElementComponent::HasStatus(FGameplayTag StatusTag) const
{
	return StatusTag.IsValid() && ActiveStatuses.Contains(StatusTag);
}


float UCS_ElementComponent::GetStatusRemainingTime(FGameplayTag StatusTag) const
{
	if (const FCSActiveStatus* Status = ActiveStatuses.Find(StatusTag))
	{
		return Status->RemainingTime;
	}
	return 0.f;
}


FGameplayTagContainer UCS_ElementComponent::GetStatusTags() const
{
	FGameplayTagContainer Container;
	for (const TPair<FGameplayTag, FCSActiveStatus>& Pair : ActiveStatuses)
	{
		Container.AddTag(Pair.Key);
	}
	return Container;
}


void UCS_ElementComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (ActiveStatuses.Num() == 0)
	{
		SetComponentTickEnabled(false);
		return;
	}

	TArray<FGameplayTag> Tags;
	ActiveStatuses.GetKeys(Tags);

	TArray<FGameplayTag> Expired;
	for (const FGameplayTag& Tag : Tags)
	{
		FCSActiveStatus* Status = ActiveStatuses.Find(Tag);
		if (!Status)
		{
			continue;
		}

		if (Status->Kind == ECS_StatusKind::PeriodicDamage
			&& Status->DamagePerTick > 0.f && Status->TickInterval > 0.f)
		{
			Status->TickAccum += DeltaTime;
			while (Status->TickAccum >= Status->TickInterval)
			{
				Status->TickAccum -= Status->TickInterval;
				DealPeriodicDamage(*Status);
			}
		}

		Status->RemainingTime -= DeltaTime;
		if (Status->RemainingTime <= 0.f)
		{
			Expired.Add(Tag);
		}
	}

	for (const FGameplayTag& Tag : Expired)
	{
		RemoveStatus(Tag);
	}

	// 调试文字按固定间隔刷新，避免每帧重复绘制
	if (ShouldDrawDebug())
	{
		DebugDrawElapsed += DeltaTime;
		if (DebugDrawElapsed >= FMath::Max(0.05f, DebugDrawInterval))
		{
			DebugDrawElapsed = 0.f;
			DrawStatusDebug();
		}
	}
}


bool UCS_ElementComponent::ShouldDrawDebug() const
{
	return bShowDebugDraw || CVarCSElementDebug.GetValueOnGameThread() != 0;
}


void UCS_ElementComponent::DrawStatusDebug()
{
	UWorld* World = GetWorld();
	ACS_EnemyCharacter* Enemy = GetOwnerEnemy();
	if (!World || !Enemy || ActiveStatuses.Num() == 0)
	{
		return;
	}

	// 头顶起点：胶囊半高 + 一点余量
	float HalfHeight = 90.f;
	if (const ACharacter* EnemyChar = Cast<ACharacter>(Enemy))
	{
		if (const UCapsuleComponent* Capsule = EnemyChar->GetCapsuleComponent())
		{
			HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		}
	}
	const FVector Base = Enemy->GetActorLocation() + FVector(0.f, 0.f, HalfHeight + 30.f);

	// 固定顺序输出，避免 TMap 迭代顺序导致文字上下跳动
	const FGameplayTag DrawOrder[] =
	{
		CSElementTags::Fire(),
		CSElementTags::Nature(),
		CSElementTags::Poison(),
		CSElementTags::Slow(),
		CSElementTags::Burn(),
		CSElementTags::Conduct()
	};

	int32 Line = 0;
	for (const FGameplayTag& Tag : DrawOrder)
	{
		const FCSActiveStatus* Status = ActiveStatuses.Find(Tag);
		if (!Status)
		{
			continue;
		}

		FColor Color = FColor::White;
		switch (Status->Kind)
		{
		case ECS_StatusKind::PeriodicDamage: Color = FColor::Red; break;
		case ECS_StatusKind::SpeedModifier:  Color = FColor::Cyan; break;
		case ECS_StatusKind::Stun:           Color = FColor::Purple; break;
		default:                             Color = FColor::White; break;
		}

		const FString Text = FString::Printf(TEXT("%s  %.1fs"),
			*Tag.ToString(), FMath::Max(0.f, Status->RemainingTime));

		DrawDebugString(World, Base + FVector(0.f, 0.f, Line * 18.f),
			Text, Enemy, Color, FMath::Max(0.05f, DebugDrawInterval) + 0.05f,
			/*bDrawShadow=*/true, /*FontScale=*/1.2f);

		++Line;
	}
}


void UCS_ElementComponent::DealPeriodicDamage(FCSActiveStatus& Status)
{
	ACS_EnemyCharacter* Enemy = GetOwnerEnemy();
	if (!Enemy)
	{
		return;
	}

	// 伤害归因：优先用状态里记录的玩家，找不到才退回受击者自己
	AActor* Causer = Status.SourceActor.Get();
	if (!Causer)
	{
		Causer = Enemy;
	}

	Enemy->TakeDamage(Status.DamagePerTick, FDamageEvent(),
		Status.SourceCtrl.Get(), Causer);
}


// ==================== 反应 ====================

void UCS_ElementComponent::ExecuteReaction(const FCSReactionRule& Rule,
	const FCSElementHitContext& Context)
{
	if (Rule.Kind == ECS_ReactionKind::Explosion)
	{
		// 爆炸先消耗火，再结算范围伤害：
		// 否则被引爆者自己也会被这次雷伤再次触发（属性还在），造成重复爆炸。
		if (Rule.bConsumeRequired)
		{
			RemoveStatus(Rule.RequiredTag);
		}
		if (Rule.bConsumeIncoming)
		{
			RemoveStatus(Rule.IncomingTag);
		}

		ExecuteExplosion(Rule, Context);

		// 表现：条件在 Reaction 表，样子在 Status 表——
		// 取 ResultStatusTag 指向的那条「爆炸表现」状态行上的 MarkFX，播一次。
		// 连锁不用特殊处理：每个被引爆的敌人各自走一次反应、各自播自己的爆点。
		if (const FCSStatusDef* ExplosionDef = FindStatusDef(Rule.ResultStatusTag))
		{
			SpawnExplosionFX(*ExplosionDef);
		}
		else
		{
			// 反应触发了却没有爆炸表现，最常见就是这两个配置漏了
			UE_LOG(LogCSElement, Warning,
				TEXT("[爆炸特效] %s 的爆炸反应没有可用的表现：ResultStatusTag=%s 在状态表里找不到对应行"),
				*GetNameSafe(GetOwner()), *Rule.ResultStatusTag.ToString());
		}
	}
	else
	{
		const FCSStatusDef* ResultDef = FindStatusDef(Rule.ResultStatusTag);
		if (!ResultDef)
		{
			UE_LOG(LogCSElement, Warning, TEXT("[属性] 反应结果状态未定义：%s"),
				*Rule.ResultStatusTag.ToString());
			return;
		}

		float DurationOverride = -1.f;
		if (Rule.bInheritPoisonTime)
		{
			// 灼烧本质是“伤害更高的毒”：继承毒的剩余时间，再把毒移除
			if (const FCSActiveStatus* PoisonStatus = ActiveStatuses.Find(CSElementTags::Poison()))
			{
				DurationOverride = FMath::Max(0.1f, PoisonStatus->RemainingTime);
			}
			RemoveStatus(CSElementTags::Poison());
		}

		ApplyStatusInternal(*ResultDef, Context.InstigatorPawn,
			Context.InstigatorController, DurationOverride, false);

		if (Rule.bConsumeRequired)
		{
			RemoveStatus(Rule.RequiredTag);
		}
		if (Rule.bConsumeIncoming)
		{
			RemoveStatus(Rule.IncomingTag);
		}
	}

	OnReaction.Broadcast(GetOwnerEnemy(), Rule.IncomingTag, Rule.RequiredTag, Rule.ResultStatusTag);

	// 调试：反应文字 + 颜色提示
	if (ShouldDrawDebug())
	{
		if (ACS_EnemyCharacter* Enemy = GetOwnerEnemy())
		{
			const FString ReactionText = FString::Printf(TEXT("Reaction: %s + %s"),
				*Rule.IncomingTag.ToString(), *Rule.RequiredTag.ToString());
			DrawDebugString(GetWorld(), Enemy->GetActorLocation() + FVector(0.f, 0.f, 150.f),
				ReactionText, Enemy, FColor::Yellow, 1.2f, true, 1.3f);
		}
	}

	UE_LOG(LogCSElement, Log, TEXT("[属性] %s 触发反应：%s + %s → %s"),
		*GetNameSafe(GetOwner()),
		*Rule.IncomingTag.ToString(), *Rule.RequiredTag.ToString(),
		*Rule.ResultStatusTag.ToString());
}


void UCS_ElementComponent::ExecuteExplosion(const FCSReactionRule& Rule,
	const FCSElementHitContext& Context)
{
	UWorld* World = GetWorld();
	ACS_EnemyCharacter* Source = GetOwnerEnemy();
	if (!World || !Source)
	{
		return;
	}

	if (Context.ChainDepth >= MaxChainDepth)
	{
		return;
	}

	// 调试：把真实生效的爆炸半径画出来
	if (ShouldDrawDebug())
	{
		DrawDebugSphere(World, Source->GetActorLocation(),
			FMath::Max(1.f, Rule.Radius), 24, FColor(255, 80, 0),
			/*bPersistentLines=*/false, /*LifeTime=*/1.f,
			/*DepthPriority=*/0, /*Thickness=*/2.f);
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_ElementExplosion), false, Source);

	// 同时查 Pawn 与 Enemy 通道：敌人胶囊用的是自定义 Enemy 通道
	FCollisionObjectQueryParams EnemyQueryTypes;
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_Pawn);
	EnemyQueryTypes.AddObjectTypesToQuery(ECC_GameTraceChannel1);
	TArray<FOverlapResult> Overlaps;

	World->OverlapMultiByObjectType(
		Overlaps,
		Source->GetActorLocation(),
		FQuat::Identity,
		FCollisionObjectQueryParams(EnemyQueryTypes),
		FCollisionShape::MakeSphere(FMath::Max(1.f, Rule.Radius)),
		QueryParams);

	// 一次爆炸内去重，避免敌人多个碰撞体重复吃伤害
	TSet<ACS_EnemyCharacter*> Victims;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		if (ACS_EnemyCharacter* Found = Cast<ACS_EnemyCharacter>(Overlap.GetActor()))
		{
			Victims.Add(Found);
		}
	}

	for (ACS_EnemyCharacter* Victim : Victims)
	{
		if (!IsValid(Victim))
		{
			continue;
		}

		FCSElementHitContext Sub;
		Sub.Target = Victim;
		Sub.Damage = Rule.Damage;
		Sub.ElementTag = CSElementTags::Lightning();
		Sub.DamageSource = Context.DamageSource;
		Sub.InstigatorPawn = Context.InstigatorPawn;
		Sub.InstigatorController = Context.InstigatorController;
		Sub.bApplyPayload = false;
		Sub.ChainDepth = Context.ChainDepth + 1;

		// 雷伤会继续触发其他带火敌人的爆炸，形成连锁
		ApplyElementalHit(Sub);
	}
}


// ==================== 表现 ====================

void UCS_ElementComponent::SpawnMarkFX(FCSActiveStatus& Status, const FCSStatusDef& Def)
{
	UNiagaraSystem* FX = Def.MarkFX;
	if (!FX)
	{
		return;
	}

	ACS_EnemyCharacter* Enemy = GetOwnerEnemy();
	if (!Enemy)
	{
		return;
	}

	// 依赖样条数据接口的特效不能这样挂到角色身上：
	// 样条只能取"所属 Actor 第一个 USplineComponent"，角色没有样条组件，
	// 采样恒为 (0,0,0)，粒子会堆在【世界原点】。直接跳过并告警，避免原点冒特效。
	if (CS_TrailFXUtility::IsSplineDependent(FX))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[状态特效] %s 的 MarkFX(%s) 依赖样条数据接口，挂到角色上会跑到世界原点，已跳过。请换不依赖样条的特效。"),
			*Def.StatusTag.ToString(), *GetNameSafe(FX));
		return;
	}

	ACharacter* EnemyChar = Cast<ACharacter>(Enemy);
	USceneComponent* AttachTarget = EnemyChar && EnemyChar->GetMesh()
		? EnemyChar->GetMesh()
		: Enemy->GetRootComponent();
	if (!AttachTarget)
	{
		return;
	}

	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		FX, AttachTarget, NAME_None,
		FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset,
		/*bAutoDestroy=*/false,
		/*bAutoActivate=*/true);

	if (Comp)
	{
		Comp->SetWorldScale3D(FVector(FMath::Max(0.01f, Def.MarkFXScale)));
		Status.FXComp = Comp;
	}
}


void UCS_ElementComponent::DestroyMarkFX(FCSActiveStatus& Status)
{
	if (UNiagaraComponent* Comp = Status.FXComp.Get())
	{
		Comp->Deactivate();
		Comp->DestroyComponent();
	}
	Status.FXComp = nullptr;
}


void UCS_ElementComponent::SpawnExplosionFX(const FCSStatusDef& Def)
{
	UNiagaraSystem* FX = Def.MarkFX;
	if (!FX)
	{
		UE_LOG(LogCSElement, Warning,
			TEXT("[爆炸特效] 状态 %s 没有配 MarkFX，爆炸不会播放任何特效"),
			*Def.StatusTag.ToString());
		return;
	}

	AActor* Owner = GetOwner();
	if (!Owner || !GetWorld())
	{
		return;
	}

	// 和挂载型 MarkFX 同一个坑：依赖样条数据接口的系统按"世界位置"生成时取不到样条，
	// 粒子会全部堆在世界原点。直接跳过并告警，避免世界里莫名冒特效。
	if (CS_TrailFXUtility::IsSplineDependent(FX))
	{
		UE_LOG(LogCSElement, Warning,
			TEXT("[爆炸特效] %s 的 MarkFX(%s) 依赖样条数据接口，无法按世界位置播放，已跳过。"),
			*Def.StatusTag.ToString(), *GetNameSafe(FX));
		return;
	}

	// 一次性表现：AutoRelease + bAutoDestroy，播完由组件池回收，不留在场景里。
	// 特效本身也要是一次性发射器（Burst + Emitter State = Once），否则会一直循环。
	UE_LOG(LogCSElement, Log, TEXT("[爆炸特效] 在 %s 播放 %s（缩放 %.2f）"),
		*Owner->GetActorLocation().ToCompactString(), *GetNameSafe(FX),
		Def.MarkFXScale);

	UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this,
		FX,
		Owner->GetActorLocation(),
		FRotator::ZeroRotator,
		FVector(FMath::Max(0.01f, Def.MarkFXScale)),
		/*bAutoDestroy=*/true,
		/*bAutoActivate=*/true,
		ENCPoolMethod::AutoRelease);
}
