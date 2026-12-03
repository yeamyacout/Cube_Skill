#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_NatureRootZone.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;
class ACS_PlayerCharacter;

/**
 * 自然敌人扎根预警区。
 * 生成在玩家脚底：先播预警特效，ArmDelay 后球形 Overlap 碰到玩家则定身 + DoT。
 */
UCLASS()
class CUBE_SKILL_API ACS_NatureRootZone : public AActor
{
	GENERATED_BODY()

public:
	ACS_NatureRootZone();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 由通知调用：锚定玩家脚底，启动预警计时。 */
	UFUNCTION(BlueprintCallable, Category = "CS|NatureRoot")
	void StartZone(APawn* InPlayer, AActor* InDamageCauser);

protected:
	void OnArmDelayElapsed();
	void OnRootDurationElapsed();
	void ApplyDamageTick();
	void StopAllTimers();
	void SwitchToConfirmFX();
	void DrawDebugSphereIfEnabled() const;

	/** 预警球心处半径 Radius 的球体是否与追踪玩家碰撞体重叠。 */
	bool IsPlayerOverlappingSphere() const;

	ACS_PlayerCharacter* ResolvePlayer() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureRoot")
	TObjectPtr<USceneComponent> ZoneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureRoot|FX")
	TObjectPtr<UNiagaraComponent> TelegraphFX;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|NatureRoot|FX")
	TObjectPtr<UNiagaraComponent> ConfirmFX;

	/** 预警特效资产；也可在蓝图里直接填组件 Asset。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot|FX")
	TObjectPtr<UNiagaraSystem> TelegraphSystem;

	/** 定身确认缠绕特效。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot|FX")
	TObjectPtr<UNiagaraSystem> ConfirmSystem;

	/** 预警出现后多久判定是否命中。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot", meta = (ClampMin = "0.0", Units = "s"))
	float ArmDelay = 0.5f;

	/** 判定球半径（相对生成时的球心）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot", meta = (ClampMin = "10.0", Units = "cm"))
	float Radius = 200.f;

	/** 定身与 DoT 持续时间。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot", meta = (ClampMin = "0.05", Units = "s"))
	float RootDuration = 1.f;

	/** 每次跳伤量；默认配合 TickInterval=1 → 每秒 5 点、持续 1 秒共跳一次。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot|Damage", meta = (ClampMin = "0.0"))
	float DamagePerTick = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot|Damage", meta = (ClampMin = "0.05", Units = "s"))
	float DamageTickInterval = 1.f;

	/** 开启后每帧绘制判定球：绿=当前碰到玩家，红=未碰到。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureRoot|Debug")
	bool bDrawDebug = false;

	/** 生成时记下的球心（玩家脚底）。 */
	FVector SphereCenter = FVector::ZeroVector;

	TWeakObjectPtr<APawn> TrackedPlayer;
	TWeakObjectPtr<AActor> DamageCauser;

	bool bRootApplied = false;

	FTimerHandle ArmTimerHandle;
	FTimerHandle RootEndTimerHandle;
	FTimerHandle DamageTimerHandle;
};
