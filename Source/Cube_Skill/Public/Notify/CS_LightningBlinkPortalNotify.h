#pragma once

#include "CoreMinimal.h"
#include "AI/CS_LightningAnchorTeleport.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_LightningBlinkPortalNotify.generated.h"

class UNiagaraSystem;
class UParticleSystem;

/**
 * 锚闪开场：脚底 + 目标雷锚各播传送阵，并把目标锚写入黑板 Pending，
 * 供后续「雷锚闪移」使用，避免随机两次选到不同锚。
 */
UCLASS(meta = (DisplayName = "雷锚传送阵"))
class CUBE_SKILL_API UCS_LightningBlinkPortalNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName BlinkModeKeyName = TEXT("BlinkMode");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName CurrentAnchorIndexKeyName = TEXT("CurrentAnchorIndex");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName PendingBlinkAnchorIndexKeyName = TEXT("PendingBlinkAnchorIndex");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName HasPendingBlinkAnchorKeyName = TEXT("bHasPendingBlinkAnchor");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	ECS_LightningTeleportMode FallbackMode = ECS_LightningTeleportMode::RandomOther;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Portal")
	TObjectPtr<UParticleSystem> PortalCascadeFX;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Portal")
	TObjectPtr<UNiagaraSystem> PortalFX;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Portal", meta = (ClampMin = "0.01"))
	float PortalFXScale = 1.f;

	/** 第二套传送阵 Niagara，同帧在脚底与目标雷锚各播一次。 */
	UPROPERTY(EditAnywhere, Category = "CS|Blink|Portal")
	TObjectPtr<UNiagaraSystem> PortalFX2;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Portal", meta = (ClampMin = "0.01"))
	float PortalFX2Scale = 1.f;
};
