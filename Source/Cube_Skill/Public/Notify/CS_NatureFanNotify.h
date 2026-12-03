#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_NatureFanNotify.generated.h"

class UNiagaraSystem;

/** 自然扇飞：扇形贴地猛推 + 朝玩家的一次性爆发特效。 */
UCLASS(meta = (DisplayName = "自然扇飞"))
class CUBE_SKILL_API UCS_NatureFanNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	UCS_NatureFanNotify();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 扇形总开角（度）。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan", meta = (ClampMin = "1.0", ClampMax = "360.0"))
	float FanAngleDegrees = 120.f;

	/** 扇形半径。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan", meta = (ClampMin = "50.0", Units = "cm"))
	float FanRange = 500.f;

	/** 水平推出速度（猛推）。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan", meta = (ClampMin = "100.0", Units = "cm/s"))
	float PushSpeed = 1800.f;

	/** 一次性爆发；留空则不播。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|FX")
	TObjectPtr<UNiagaraSystem> FanSystem;

	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|FX", meta = (ClampMin = "0.1"))
	float FanFXScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Debug")
	bool bDrawDebug = false;
};
