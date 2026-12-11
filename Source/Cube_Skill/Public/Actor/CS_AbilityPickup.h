// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_AbilityPickup.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UCS_CubeAbilityDataAsset;
class UCS_AbilityCollectionComponent;
class ACS_PlayerCharacter;

/**
 * 能力拾取盒
 *
 * 玩家碰到就给一个能力，给完自己消失。
 *
 * ============ 为什么是 Actor 而不是组件 ============
 *
 * 需求是"在关卡里摆一个盒子"，和 ACS_EnemyTriggerBox 完全同构：
 * 一个 UBoxComponent 做触发、一个可选网格体做视觉，摆好位置就能用。
 * 做成组件要多一层注册/归属的复杂度，对纯摆放型需求没有收益。
 *
 * ============ 碰撞为什么这样配 ============
 *
 * 和 CS_EnemyTriggerBox 保持同一套（那套已经在项目里验证过）：
 *   QueryOnly          —— 只检测，绝不参与物理，不会把路过的玩家顶开；
 *   全通道 Ignore      —— 方块、投射物、其他触发器穿过去都不会误触；
 *   只放开 Pawn 的 Overlap —— 只有角色能让它响应；
 *   SetGenerateOverlapEvents(true) —— 漏了它是最常见的"重叠没反应"原因。
 *
 * ============ 能力为什么是"资产 + 编号"两个字段 ============
 *
 * 项目里目前一个 DA 能力资产都没有，只填资产会导致这个盒子里完全配不出能力。
 * 所以留了编号兜底：资产为空时按 1/2/3 造一份内置默认能力，
 * 和调试键（Ctrl+G/H/J）走同一套逻辑，保证零配置也能直接用。
 *
 * 编号同时也是"落到哪个数字键"的唯一依据：能力资产自己的 Slot 只在不填编号时才会被读。
 */
UCLASS()
class CUBE_SKILL_API ACS_AbilityPickup : public AActor
{
	GENERATED_BODY()

public:
	ACS_AbilityPickup();

	/**
	 * 手动给能力（蓝图可调，例如剧情事件直接发而不需要玩家走过来）
	 *
	 * @param Player 目标玩家；为空或没有能力组件时返回 false
	 * @return 是否成功发放（发放成功后本 Actor 会被销毁）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityPickup")
	bool TryPickup(ACS_PlayerCharacter* Player);

	/** 是否已经被拿走了 */
	UFUNCTION(BlueprintPure, Category = "CS|AbilityPickup")
	bool IsPickedUp() const { return bPickedUp; }

	/**
	 * 指定这个拾取物要发放的能力（覆盖蓝图里配的）
	 *
	 * 给"敌人死亡掉落"用：一个 BP_AbilityPickup 蓝图被所有敌人共用，
	 * 具体掉什么能力由掉它的那个敌人决定，不必给每种能力各做一个蓝图子类。
	 *
	 * 必须在 FinishSpawning / BeginPlay 之前调用（配合 SpawnActorDeferred），
	 * 否则 BeginPlay 的配置日志会打印成蓝图里的旧值，排查时会看错。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityPickup")
	void SetAbilityToGrant(UCS_CubeAbilityDataAsset* InAbility);

	/**
	 * 从当前位置竖直落到下方地面，落地后再开始悬浮
	 *
	 * 只给“死在空中”的掉落用。关卡里摆好的拾取物不要调：
	 * 那些已经在目标高度上，再落一次会陷进地板。
	 * 离地不够远（站在地上死）时什么都不做，保持原来的生成高度。
	 *
	 * @param RestHeightAboveGround 落地后盒子中心高出地面多少（cm），和敌人的 DeathPickupHeightOffset 用同一个值
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityPickup")
	void StartDropToGround(float RestHeightAboveGround);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 玩家进入拾取区 */
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	/**
	 * 解析要发放的能力
	 *
	 * @param GrantTarget 让新建的默认能力挂在谁身上
	 *
	 * 这里必须传玩家侧的 Outer，不能传 this：
	 * 本 Actor 发完能力就 Destroy 了，挂在它身上的临时 UObject 会跟着变成垃圾，
	 * 玩家手上立刻就是一个悬空指针（"刚捡到能力就没了"）。
	 */
	UCS_CubeAbilityDataAsset* ResolveAbility(UObject* GrantTarget) const;

	// ---------- 组件 ----------

	/** 拾取区（根）：按 ECC_Pawn 做 Overlap，不阻挡任何东西 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|AbilityPickup")
	TObjectPtr<UBoxComponent> PickupBox;

	/** 视觉网格体（可选，蓝图里填）；无碰撞，只负责好看 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|AbilityPickup")
	TObjectPtr<UStaticMeshComponent> PickupMesh;

	// ---------- 配置 ----------

	/**
	 * 要发放的能力资产（蓝图可选）
	 *
	 * 填了就用它；留空则按下面的 AbilityNumber 造一份内置默认能力。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Setup")
	TObjectPtr<UCS_CubeAbilityDataAsset> Ability;

	/**
	 * 能力编号 1/2/3（对应数字键 1/2/3）
	 *
	 * 只在 Ability 留空时生效，用来决定"给哪个能力、落到哪一格"。
	 * 1=火焰 2=雷电 3=自然（见 UCS_CubeAbilityDataAsset::CreateDefaultAbility）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Setup",
		meta = (ClampMin = "1", ClampMax = "3"))
	int32 AbilityNumber = 1;

	/** 拾取区半尺寸（cm）。要比网格体略大一圈，跑过去才不会擦边错过 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Shape",
		meta = (ClampMin = "10.0", Units = "cm"))
	FVector PickupExtent = FVector(80.f, 80.f, 80.f);

	// ---------- 视觉表现 ----------

	/** 网格体是否自转 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual")
	bool bRotateMesh = true;

	/** 自转速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual",
		meta = (EditCondition = "bRotateMesh", ClampMin = "0.0"))
	float RotationSpeed = 60.f;

	/** 网格体是否上下浮动（做成"悬浮光球"的感觉） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual")
	bool bFloatMesh = true;

	/** 浮动幅度（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual",
		meta = (EditCondition = "bFloatMesh", ClampMin = "0.0", Units = "cm"))
	float FloatAmplitude = 12.f;

	/** 浮动速度（弧度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual",
		meta = (EditCondition = "bFloatMesh", ClampMin = "0.0"))
	float FloatSpeed = 2.f;

	/** 空中掉落的下落速度（cm/秒）。只在 StartDropToGround 真正开始落的时候用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual",
		meta = (ClampMin = "0.0", Units = "cm/s"))
	float DropSpeed = 900.f;

	/**
	 * 离地小于这个值就不播下落（cm）
	 *
	 * 地上死亡的生成点本来就在脚底上方几十厘米，再掉一次只是抖一下。
	 * 天雷升空大约 350cm，会超过这个值，方块才会往下掉。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Visual",
		meta = (ClampMin = "0.0", Units = "cm"))
	float DropMinHeight = 80.f;

	/** 在视口里画出拾取区，对位置用（有网格体做视觉时默认关掉，免得画面很乱） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|AbilityPickup|Debug")
	bool bShowDebugShape = false;

private:
	/** 本帧继续往下落；碰到目标高度就结束 */
	void AdvanceDropToGround(float DeltaSeconds);

	/** 落到位：关掉下落。悬浮仍按网格相对位置做，不用重算基准 */
	void FinishDropToGround();

	/**
	 * 是否已经发过能力
	 *
	 * Destroy() 要到帧末才真正生效，同一帧里多个重叠回调（比如角色胶囊 +
	 * 别的东西同时进入）会重复发放，所以用这个标记挡住。
	 */
	bool bPickedUp = false;

	/** 浮动用的基准位置（网格体在本 Actor 下的初始相对位置） */
	FVector MeshBaseRelativeLocation = FVector::ZeroVector;

	/** 浮动用的累计时间（自己累加而不是读世界时间，暂停/切关都能干净重置） */
	float FloatElapsedTime = 0.f;

	/** 正在从空中落到 DropTargetZ。落地前不做网格浮动，避免边掉边晃 */
	bool bDroppingToGround = false;

	/** 落地后 Actor 原点的世界 Z（地面撞击点 + 离地高度） */
	float DropTargetZ = 0.f;
};
