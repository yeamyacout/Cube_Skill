#include "GAS/Abilities/CS_BlackHoleAbility.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Actor/CS_BlackHoleActor.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "GAS/GameplayTags/CSTag.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

UCS_BlackHoleAbility::UCS_BlackHoleAbility()
{
	// Boss 每个技能一个实例即可；黑洞本身不走技能实例存活
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	// AI 技能只在服务端跑：客户端没有权威，也不该收到激活请求
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnly;

	// 行为树按这个标签激活它
	FGameplayTagContainer Tags;
	Tags.AddTag(CSTag::CSAbilities::BossMagic);
	SetAssetTags(Tags);
}

void UCS_BlackHoleAbility::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	// InstancedPerActor 会复用同一个技能实例，状态必须每次激活重置，
	// 否则第二次施法会以为"已经生成过/蒙太奇已结束"而立刻收尾
	bBlackHoleSpawned = false;
	bMontageFinished = false;
	bFinishEventSent = false;
	PendingTarget.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpawnTimerHandle);
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	PendingTarget = ResolveTarget(TriggerEventData);
	if (!PendingTarget.IsValid())
	{
		// 没有玩家（还没出生 / 已离开世界）时不生成一个打不到人的黑洞
		UE_LOG(LogTemp, Warning, TEXT("[黑洞技能] 找不到目标，技能取消"));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (CastMontage)
	{
		UAbilityTask_PlayMontageAndWait* MontageTask =
			UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, CastMontage, 1.f);

		if (MontageTask)
		{
			MontageTask->OnCompleted.AddDynamic(this, &UCS_BlackHoleAbility::HandleMontageCompleted);
			MontageTask->OnBlendOut.AddDynamic(this, &UCS_BlackHoleAbility::HandleMontageCompleted);
			MontageTask->OnInterrupted.AddDynamic(this, &UCS_BlackHoleAbility::HandleMontageInterrupted);
			MontageTask->OnCancelled.AddDynamic(this, &UCS_BlackHoleAbility::HandleMontageCancelled);
			MontageTask->ReadyForActivation();
		}
		else
		{
			// 蒙太奇任务创建失败（蒙太奇被卸载等）不阻塞技能本体
			bMontageFinished = true;
		}
	}
	else
	{
		bMontageFinished = true;
	}

	// 蒙太奇任务在 ReadyForActivation 里可能因为播放失败立刻触发 OnCancelled 并结束技能；
	// 这里再确认一次，避免技能已经结束后还在排生成定时器，凭空冒出一个黑洞
	if (!IsActive())
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (SpawnDelay > 0.f)
		{
			World->GetTimerManager().SetTimer(
				SpawnTimerHandle,
				this,
				&UCS_BlackHoleAbility::HandleSpawnDelayFinished,
				SpawnDelay,
				false);
		}
		else
		{
			HandleSpawnDelayFinished();
		}
	}
	else
	{
		HandleSpawnDelayFinished();
	}
}

void UCS_BlackHoleAbility::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpawnTimerHandle);
	}

	// 正常结束才发事件：被打断时行为树任务应该走 Abort 分支，而不是当成"放完了"
	// bFinishEventSent 防止 EndAbility 被重复调用时把事件发两遍（重写里先于 Super 执行）
	if (!bWasCancelled && !bFinishEventSent && FinishEventTag.IsValid())
	{
		bFinishEventSent = true;

		if (AActor* Avatar = GetAvatarActorFromActorInfo())
		{
			FGameplayEventData Payload;
			Payload.EventTag = FinishEventTag;
			Payload.Instigator = Avatar;
			Payload.Target = PendingTarget.Get();
			UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Avatar, FinishEventTag, Payload);
		}
	}

	PendingTarget.Reset();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UCS_BlackHoleAbility::HandleMontageCompleted()
{
	bMontageFinished = true;
	TryFinishAbility();
}

void UCS_BlackHoleAbility::HandleMontageInterrupted()
{
	bMontageFinished = true;

	// 还没生成就被打断 = 施法失败，取消技能（EndAbility 会清掉生成定时器）
	if (!bBlackHoleSpawned)
	{
		if (IsActive())
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		}
		return;
	}

	TryFinishAbility();
}

void UCS_BlackHoleAbility::HandleMontageCancelled()
{
	HandleMontageInterrupted();
}

void UCS_BlackHoleAbility::HandleSpawnDelayFinished()
{
	SpawnBlackHole();
}

void UCS_BlackHoleAbility::SpawnBlackHole()
{
	if (bBlackHoleSpawned)
	{
		return;
	}
	bBlackHoleSpawned = true;

	UWorld* World = GetWorld();
	APawn* Target = PendingTarget.Get();

	if (!World || !BlackHoleClass || !Target)
	{
		if (!BlackHoleClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("[黑洞技能] BlackHoleClass 未设置，技能没有生成任何东西"));
		}
		TryFinishAbility();
		return;
	}

	// 用脚底而不是胶囊中心：黑洞是贴地放的
	FVector SpawnLocation = Target->GetActorLocation();
	if (const ACharacter* TargetCharacter = Cast<ACharacter>(Target))
	{
		if (const UCapsuleComponent* Capsule = TargetCharacter->GetCapsuleComponent())
		{
			SpawnLocation.Z -= Capsule->GetScaledCapsuleHalfHeight();
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetAvatarActorFromActorInfo();
	SpawnParams.Instigator = Cast<APawn>(GetAvatarActorFromActorInfo());
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_BlackHoleActor* BlackHole = World->SpawnActor<ACS_BlackHoleActor>(
		BlackHoleClass,
		SpawnLocation,
		FRotator::ZeroRotator,
		SpawnParams);

	if (BlackHole)
	{
		// 施法者用于伤害归因，同时把它排除在吸附目标之外
		BlackHole->SetCaster(GetAvatarActorFromActorInfo());
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[黑洞技能] 黑洞 Actor 生成失败（%s）"), *BlackHoleClass->GetName());
	}

	TryFinishAbility();
}

APawn* UCS_BlackHoleAbility::ResolveTarget(const FGameplayEventData* TriggerEventData) const
{
	// 事件里显式带了目标就优先用（例如以后改成打行为树当前锁定的目标）
	// 注意 FGameplayEventData::Target 是 TObjectPtr<const AActor>，Cast 会返回 const 指针
	if (TriggerEventData && TriggerEventData->Target)
	{
		if (APawn* EventTarget = Cast<APawn>(const_cast<AActor*>(TriggerEventData->Target.Get())))
		{
			return EventTarget;
		}
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return nullptr;
	}

	// 默认打玩家：这是 Boss 专门针对玩家的远程魔法
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(Avatar, 0))
	{
		if (APawn* PlayerPawn = PC->GetPawn())
		{
			return PlayerPawn;
		}
	}

	return UGameplayStatics::GetPlayerPawn(Avatar, 0);
}

void UCS_BlackHoleAbility::TryFinishAbility()
{
	// 两个都可能更晚完成：黑洞生成 at SpawnDelay，蒙太奇可能更长
	if (!bBlackHoleSpawned)
	{
		return;
	}

	if (CastMontage && !bMontageFinished)
	{
		return;
	}

	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}
