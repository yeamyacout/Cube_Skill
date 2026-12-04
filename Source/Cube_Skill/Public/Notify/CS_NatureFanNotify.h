#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CS_NatureFanNotify.generated.h"

class UCameraShakeBase;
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

	/** 玩家被推飞那一刻的镜头震动；默认用自然扇飞的专用震动。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Camera")
	TSubclassOf<UCameraShakeBase> FanCameraShake;

	/** 满强度半径 = FanRange * 本值。0 表示贴脸也不额外放大。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeInnerRadiusScale = 0.f;

	/** 衰减到 0 的半径 = FanRange * 本值。取 1.4 是为了扇形边缘仍有可见晃动。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeOuterRadiusScale = 1.4f;

	/** 震动整体强度倍率。 */
	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "CS|NatureFan|Debug")
	bool bDrawDebug = false;
};
