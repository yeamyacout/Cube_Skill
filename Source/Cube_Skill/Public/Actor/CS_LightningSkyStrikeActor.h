#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_LightningSkyStrikeActor.generated.h"

class UCameraShakeBase;
class UNiagaraComponent;
class UNiagaraSystem;
class UParticleSystem;
class UParticleSystemComponent;
class USceneComponent;
class UStaticMeshComponent;

/**
 * 天雷预警 + 落雷（合成一个 Actor，避免圈和打击各管各的）。
 *
 * 阶段：跟随玩家脚底 → 锁定并高亮 → LockDelay 后落雷伤害 → 自毁。
 * 特效与火墙一致：Cascade / Niagara 双槽，谁配了播谁，都能配就一起播。
 */
UCLASS()
class CUBE_SKILL_API ACS_LightningSkyStrikeActor : public AActor
{
	GENERATED_BODY()

public:
	ACS_LightningSkyStrikeActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 开始跟随目标（通常是玩家）。 */
	UFUNCTION(BlueprintCallable, Category = "CS|SkyStrike")
	void StartFollowing(AActor* InTarget);

	/**
	 * 锁定当前圈位置并高亮，LockDelay 后落雷。
	 * 升空到顶时由 Notify 调用一次。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|SkyStrike")
	void LockAndArm();

	/** 是否已经锁定（或已打击），Notify 打断时用。 */
	UFUNCTION(BlueprintPure, Category = "CS|SkyStrike")
	bool HasLocked() const { return bLocked; }

	/** 取消并销毁（升空中被打断、尚未锁定时）。 */
	UFUNCTION(BlueprintCallable, Category = "CS|SkyStrike")
	void CancelStrike();

protected:
	void UpdateFollowLocation();
	void ApplyTelegraphScale();
	void SetTelegraphHighlight(bool bHighlight);
	void ActivateTelegraphFX();
	void ExecuteStrike();
	void ClearTimers();
	bool IsPlayerVictim(const AActor* OtherActor) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|SkyStrike")
	TObjectPtr<USceneComponent> StrikeRoot;

	/** 地面预警圈；默认引擎 Plane，蓝图可换 Mesh/材质。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|SkyStrike")
	TObjectPtr<UStaticMeshComponent> TelegraphMesh;

	/** 是否显示 Plane 网格；只靠 Niagara/Cascade 预警时请关掉。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike")
	bool bShowTelegraphMesh = true;

	/** 旧 Cascade 预警；组件上填 Template。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|SkyStrike|FX")
	TObjectPtr<UParticleSystemComponent> TelegraphCascadeFX;

	/** Niagara 预警；组件上填 Niagara System Asset。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|SkyStrike|FX")
	TObjectPtr<UNiagaraComponent> TelegraphFX;

	/**
	 * 预警特效相对 StrikeRadius 的额外缩放。
	 * 最终组件 Scale ≈ (StrikeRadius / 100) * TelegraphFXScale。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|FX", meta = (ClampMin = "0.01"))
	float TelegraphFXScale = 1.f;

	/** 旧 Cascade 落雷（如 P_ky_lightning*）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|FX")
	TObjectPtr<UParticleSystem> StrikeCascadeFX;

	/** Niagara 落雷（如 NS_Lightning_Sphere_*）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|FX")
	TObjectPtr<UNiagaraSystem> StrikeFX;

	/** 落雷特效整体缩放（Cascade / Niagara 共用）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|FX", meta = (ClampMin = "0.01"))
	float StrikeFXScale = 1.f;

	/** 落雷时按距离衰减的镜头震动；默认复用火墙爆炸震动。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|Camera")
	TSubclassOf<UCameraShakeBase> StrikeCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeInnerRadius = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeOuterRadius = 1200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeScale = 1.f;

	/** 落雷半径（cm），同时驱动预警圈大小。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (ClampMin = "1.0", Units = "cm"))
	float StrikeRadius = 200.f;

	/** 锁定后到落雷的等待（秒），可在蓝图改。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (ClampMin = "0.0", Units = "s"))
	float LockDelay = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|Damage", meta = (ClampMin = "0.0"))
	float StrikeDamage = 40.f;

	/** Plane 默认约 100cm，用半径换算本地缩放。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (ClampMin = "1.0", Units = "cm"))
	float TelegraphMeshBaseSize = 100.f;

	/** 跟随/锁定时圈离地高度，避免 z-fight。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (Units = "cm"))
	float GroundOffset = 2.f;

	/** 贴地向下探测长度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (ClampMin = "10.0", Units = "cm"))
	float GroundTraceDistance = 500.f;

	/** 锁定高亮时的均匀缩放倍率（相对跟随态）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike", meta = (ClampMin = "1.0"))
	float HighlightScaleMultiplier = 1.15f;

	/** 落雷特效播完后再销毁的缓冲。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|SkyStrike|FX", meta = (ClampMin = "0.05", Units = "s"))
	float DestroyAfterStrikeDelay = 1.5f;

private:
	TWeakObjectPtr<AActor> FollowTarget;
	FVector LockedLocation = FVector::ZeroVector;
	bool bFollowing = false;
	bool bLocked = false;
	bool bStrikeExecuted = false;
	FTimerHandle LockTimerHandle;
	FTimerHandle DestroyTimerHandle;
};
