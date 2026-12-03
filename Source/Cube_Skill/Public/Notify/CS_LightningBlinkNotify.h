#pragma once

#include "CoreMinimal.h"
#include "AI/CS_LightningAnchorTeleport.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_LightningBlinkNotify.generated.h"

class UNiagaraSystem;

/**
 * 锚闪：挂在「消失段结束 / 出现段开始」那一帧。
 * Mode 从黑板 BlinkMode（Int）读取，由 BT「设置锚闪模式」写入。
 * 不清理 bMustBlink——Montage 播完后用「改黑板·换位结束」统一清。
 */
UCLASS(meta = (DisplayName = "雷锚闪移"))
class CUBE_SKILL_API UCS_LightningBlinkNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 黑板 Int：0 随机其他 / 1 回当前 / 2 回首锚。 */
	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName BlinkModeKeyName = TEXT("BlinkMode");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName CurrentAnchorIndexKeyName = TEXT("CurrentAnchorIndex");

	/** 传送阵预先锁定的目标锚；有 Pending 时优先用。 */
	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName PendingBlinkAnchorIndexKeyName = TEXT("PendingBlinkAnchorIndex");

	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	FName HasPendingBlinkAnchorKeyName = TEXT("bHasPendingBlinkAnchor");

	/** 黑板没有 BlinkMode 或非法值时的兜底。 */
	UPROPERTY(EditAnywhere, Category = "CS|Blink")
	ECS_LightningTeleportMode FallbackMode = ECS_LightningTeleportMode::RandomOther;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Path", meta = (ClampMin = "0.0"))
	float PathDamage = 25.f;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Path", meta = (ClampMin = "1.0", Units = "cm"))
	float PathRadius = 120.f;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Path")
	TObjectPtr<UNiagaraSystem> PathFX;

	UPROPERTY(EditAnywhere, Category = "CS|Blink|Path", meta = (ClampMin = "0.05", Units = "s"))
	float PathFXDuration = 1.5f;
};
