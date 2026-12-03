#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_NatureSummonCircle.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;
class APawn;

/**
 * 孢子召唤阵：一阵一只小怪。
 * 播阵法特效 → 地下生成 → 缓慢升起 → 升起完成才可受伤并启动 AI。
 * 上限不靠黑板计数：小怪身上打 MinionTag，在场即可数到，死亡随 Actor 消失，无需回收。
 */
UCLASS()
class CUBE_SKILL_API ACS_NatureSummonCircle : public AActor
{
	GENERATED_BODY()

public:
	ACS_NatureSummonCircle();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 由孢子 Notify 调用。已满员则直接销毁本阵。 */
	UFUNCTION(BlueprintCallable, Category = "CS|Spore")
	void StartSummon(AActor* InSummoner, TSubclassOf<APawn> InMinionClass);

	/** 孢子小怪标记：生成时打上，数存活数量即可判断是否满员。 */
	static const FName MinionTag;

	/** 统计该召唤者名下仍存活的小怪数量。 */
	static int32 CountLivingMinions(const UWorld* World, const AActor* InSummoner);

	/**
	 * 是否还能再召唤一只。
	 *
	 * 上限只从召唤者身上读（ACS_EnemyCharacter::SporeMaxMinions），
	 * Notify / 召唤阵 / BT 服务都调这一处，避免同一数字在多处漂移。
	 */
	static bool CanSummonMore(const UWorld* World, const AActor* InSummoner);

	/** 留空；蓝图里填召唤阵 Niagara。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore|FX")
	TObjectPtr<UNiagaraSystem> CircleSystem;

protected:
	bool TryResolveGround(FVector& OutGroundLocation, const AActor* IgnoreActor = nullptr) const;
	void PlayCircleFX(const FVector& GroundLocation);
	bool SpawnAndBuryMinion(TSubclassOf<APawn> UseClass);
	void EnsureMinionAI(APawn* Minion);
	void BeginRise();
	void FinishRise();
	void SnapMinionToGround(APawn* Minion);
	void ApplyRisingInvulnerability(bool bEnable);
	void ScheduleSelfDestroy();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Spore")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Spore|FX")
	TObjectPtr<UNiagaraComponent> CircleFX;

	/** 默认小怪（Notify 未指定时用）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore")
	TSubclassOf<APawn> DefaultMinionClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore", meta = (ClampMin = "0.1", Units = "s"))
	float RiseDuration = 2.f;

	/** 相对地面下沉深度（cm）；实际还会加上胶囊半高。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore", meta = (ClampMin = "0.0", Units = "cm"))
	float BuryDepth = 80.f;

	/** 升起完成后阵法再停留多久销毁。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore", meta = (ClampMin = "0.0", Units = "s"))
	float CircleLingerAfterRise = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Spore|Debug")
	bool bDrawDebug = false;

	TWeakObjectPtr<AActor> Summoner;
	TWeakObjectPtr<APawn> SpawnedMinion;

	FVector RiseStartLocation = FVector::ZeroVector;
	FVector RiseEndLocation = FVector::ZeroVector;
	float RiseElapsed = 0.f;
	bool bRising = false;
	bool bRiseFinished = false;

	float SavedGravityScale = 1.f;
	bool bSavedCanBeDamaged = true;

	/** 生成时先存下蓝图配的碰撞 profile；升起期间改成 NoCollision，结束时按原值还原。 */
	FName SavedCollisionProfileName = NAME_None;
	bool bSavedMovementTickEnabled = true;
	/** 升起前状态只保存一次，防止二次调用把"已清零的值"当原值存下来。 */
	bool bRisingStateSaved = false;

	FTimerHandle DestroyTimerHandle;
};
