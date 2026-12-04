#pragma once

#include "CoreMinimal.h"
#include "CS_LightningAnchorTeleport.generated.h"

class ACharacter;
class ACS_LightningAnchorActor;
class UBlackboardComponent;
class UNiagaraSystem;
class UObject;
class UParticleSystem;
class UWorld;

UENUM(BlueprintType)
enum class ECS_LightningTeleportMode : uint8
{
	/** 随机其他锚（打完换位）。 */
	RandomOther UMETA(DisplayName = "随机其他锚"),
	/** 回到当前 Index 对应锚（天雷结束后回锚；找不到则回最近）。 */
	ReturnCurrent UMETA(DisplayName = "回当前锚"),
	/** 回到排序后的第一个锚。 */
	ReturnFirst UMETA(DisplayName = "回首锚"),
};

/**
 * 从黑板的 Int 键读锚闪模式（0=随机其他，1=回当前，2=回首锚）。
 *
 * 定义只保留一份在 CS_LightningAnchorTeleport.cpp：两个 Notify 原先各写一份
 * 匿名命名空间版本，unity build 把两个 .cpp 拼进同一编译单元后撞成 C2084。
 */
CUBE_SKILL_API ECS_LightningTeleportMode CS_ResolveBlinkModeFromBlackboard(
	UBlackboardComponent* Blackboard, FName KeyName, ECS_LightningTeleportMode Fallback);

/** Notify / BT Task 共用的锚闪参数，避免两套实现。 */
struct FCS_LightningBlinkParams
{
	ECS_LightningTeleportMode Mode = ECS_LightningTeleportMode::RandomOther;
	float PathDamage = 25.f;
	float PathRadius = 120.f;
	UNiagaraSystem* PathFX = nullptr;
	float PathFXDuration = 1.5f;
	FName CurrentAnchorIndexKeyName = TEXT("CurrentAnchorIndex");
	/** 传送阵 Notify 预先写入的目标锚；闪移时优先用它，避免随机两次不一致。 */
	FName PendingBlinkAnchorIndexKeyName = TEXT("PendingBlinkAnchorIndex");
	FName HasPendingBlinkAnchorKeyName = TEXT("bHasPendingBlinkAnchor");
	/** 为 true 时清掉 MustBlink；锚闪 Montage 流程请保持 false，由「改黑板」统一清。 */
	bool bClearMustBlink = false;
	FName MustBlinkKeyName = TEXT("bMustBlink");
};

/**
 * 雷锚瞬移共用实现：选锚 → 路径伤害/FX → Teleport → 写黑板。
 */
struct CUBE_SKILL_API FCS_LightningAnchorTeleport
{
	static ACS_LightningAnchorActor* ChooseAnchor(
		ECS_LightningTeleportMode Mode,
		const TArray<ACS_LightningAnchorActor*>& Anchors,
		int32 CurrentIndex,
		const FVector& SelfLocation);

	static ACS_LightningAnchorActor* FindAnchorByIndex(
		const TArray<ACS_LightningAnchorActor*>& Anchors,
		int32 AnchorIndex);

	/** 有 Pending 则用锁定锚，否则按 Mode 选；可选写回 Pending。 */
	static ACS_LightningAnchorActor* ResolveTargetAnchor(
		ACharacter* Character,
		UBlackboardComponent* Blackboard,
		const FCS_LightningBlinkParams& Params,
		bool bWritePending);

	/** 成功返回选中的锚；失败返回 nullptr。 */
	static ACS_LightningAnchorActor* Execute(
		ACharacter* Character,
		UBlackboardComponent* Blackboard,
		const FCS_LightningBlinkParams& Params);

	/** 脚底/锚点传送阵双槽，播一次即可（时长由 Niagara 资产自身决定）。 */
	static void SpawnPortalFX(
		UWorld* World,
		UParticleSystem* CascadeFX,
		UNiagaraSystem* NiagaraFX,
		const FVector& Location,
		float FXScale);
};
