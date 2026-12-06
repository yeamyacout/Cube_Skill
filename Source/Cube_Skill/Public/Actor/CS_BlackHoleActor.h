#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/TimerHandle.h"
#include "CS_BlackHoleActor.generated.h"

class ACharacter;
class UCameraShakeBase;
class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;

/** 单个被吸附目标的状态（普通结构，不参与反射，只在本 Actor 内部用）。 */
struct FCSBlackHolePullState
{
	TWeakObjectPtr<ACharacter> Character;
	FVector StartLocation = FVector::ZeroVector;
	FVector TargetLocation = FVector::ZeroVector;
	float Elapsed = 0.f;
	uint8 SavedMovementMode = 0;
	bool bMovementDisabled = false;
};

/**
 * Boss 远程魔法的黑洞本体
 *
 * 生命周期：
 *   1. 由 UCS_BlackHoleAbility 生成在玩家脚底
 *   2. CollapseDelay 秒内是预警期 —— 这期间黑洞不锁定玩家，跑出 PullRadius 就能躲开
 *   3. 到点坍塌：PullRadius 内的玩家先被拉到中心（PullDuration 插值），
 *      拉到位的那一刻才结算伤害
 *   4. DestroyAfterCollapse 后自毁
 *
 * 为什么伤害放在吸附完成时而不是开始时：
 *   需求是"吸到中心点，然后造成伤害"。如果先伤害再吸，
 *   玩家会在被拽的过程中就已经付出血量，手感上像是"打中原地"，
 *   而不是"被黑洞吞进去"。
 */
UCLASS()
class CUBE_SKILL_API ACS_BlackHoleActor : public AActor
{
	GENERATED_BODY()

public:
	ACS_BlackHoleActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** GA 生成后设置施法者：伤害归因给它，同时避免把 Boss 自己吸进来。 */
	UFUNCTION(BlueprintCallable, Category = "CS|BlackHole")
	void SetCaster(AActor* InCaster);

protected:
	/** 坍塌：结算一次吸附 + 伤害，然后安排自毁。 */
	void HandleCollapse();

	/** 只对玩家生效；bAffectEnemies 打开时才有别的目标。死亡目标直接跳过。 */
	bool ShouldAffect(const APawn* Pawn) const;

	/** 锁住目标的移动，开始向中心插值。返回 false 表示移动已被别的系统接管，没吸成。 */
	bool BeginPull(ACharacter* Victim);

	/** 恢复目标的移动模式（吸附结束或被提前销毁时都要调）。 */
	void RestorePullMovement(FCSBlackHolePullState& Pull);

	/** 坍塌伤害只在这里结算一次。 */
	void ApplyCollapseDamage(APawn* Victim);

	/** 生成点向下探地面，防止黑洞浮在玩家胶囊中心的高度上。 */
	void SnapToGround();

	void ActivateFX(UNiagaraComponent* Component, UNiagaraSystem* System, float Scale, bool bReset);
	void PlayCollapseCameraShake();
	void DestroySelf();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|BlackHole")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|BlackHole|FX")
	TObjectPtr<UNiagaraComponent> LoopFX;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|BlackHole|FX")
	TObjectPtr<UNiagaraComponent> CollapseFX;

	/** 预警期的循环特效（黑洞本体）。留空则不播，在蓝图类默认值里配。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|BlackHole|FX")
	TObjectPtr<UNiagaraSystem> LoopFXAsset;

	/** 坍塌瞬间的一次性特效。留空则不播。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|BlackHole|FX")
	TObjectPtr<UNiagaraSystem> CollapseFXAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|FX", meta = (ClampMin = "0.01"))
	float LoopFXScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|FX", meta = (ClampMin = "0.01"))
	float CollapseFXScale = 1.f;

	/** 生成到坍塌的等待（秒）。这段时间就是玩家的躲避窗口。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Time", meta = (ClampMin = "0.0", Units = "s", DisplayName = "坍塌延迟"))
	float CollapseDelay = 1.f;

	/** 坍塌后多久销毁（秒），留时间播完坍塌特效。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Time", meta = (ClampMin = "0.1", Units = "s", DisplayName = "坍塌后销毁延迟"))
	float DestroyAfterCollapse = 1.5f;

	/** 坍塌判定半径（cm），同时决定"躲不躲得掉"。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Pull", meta = (ClampMin = "1.0", Units = "cm", DisplayName = "吸附半径"))
	float PullRadius = 350.f;

	/** 是否把命中的目标拉到中心。关掉就只造成伤害。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Pull")
	bool bPullToCenter = true;

	/** 拉到中心所需时间（秒）。0 = 瞬间传送，没有过程感。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Pull", meta = (ClampMin = "0.0", Units = "s", DisplayName = "吸附时长"))
	float PullDuration = 0.25f;

	/** 是否也影响敌人。默认只打玩家（Boss 的技能目标）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Pull")
	bool bAffectEnemies = false;

	/** 坍塌伤害。整段技能只结算一次。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Damage", meta = (ClampMin = "0.0"))
	float CollapseDamage = 60.f;

	/** 坍塌时的镜头震动；留空不震。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Camera")
	TSubclassOf<UCameraShakeBase> CollapseCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeInnerRadius = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraShakeOuterRadius = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Camera", meta = (ClampMin = "0.0"))
	float CameraShakeScale = 1.f;

	/** 生成时贴地。关掉就停在生成点（例如悬空黑洞）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Ground")
	bool bSnapToGround = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Ground", meta = (ClampMin = "10.0", Units = "cm"))
	float GroundTraceDistance = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Ground", meta = (Units = "cm"))
	float GroundOffset = 2.f;

	/**
	 * 悬浮高度（cm）：在贴地结果之上再抬高这么多
	 *
	 * 黑洞特效的原点通常在地面，贴地会让整个球埋进地下半截。
	 * 这个值就是让球体浮起来的唯一入口：
	 *   - 贴地时：地面高度 + GroundOffset + 本值
	 *   - 关掉贴地时：生成点高度 + 本值
	 * 只改吸附判定的水平范围不变，垂直抬高不影响"吸到中心"的手感。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Ground", meta = (Units = "cm", DisplayName = "悬浮高度"))
	float SpawnHeightOffset = 150.f;

	/** 画出吸附半径，调参时用；打包版本不生效。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|BlackHole|Debug")
	bool bDrawDebugRadius = false;

private:
	FTimerHandle CollapseTimerHandle;
	FTimerHandle DestroyTimerHandle;

	TWeakObjectPtr<AActor> Caster;

	/** 正在被吸的目标。通常只有一个玩家。 */
	TArray<FCSBlackHolePullState> ActivePulls;
};
