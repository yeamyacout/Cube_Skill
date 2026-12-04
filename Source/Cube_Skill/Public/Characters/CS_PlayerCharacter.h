// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "CS_BaseCharacter.h"
#include "CS_PlayerCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class USceneComponent;
class UCS_HealthComponent;
class UCS_CubeRotationComponent;
class UCS_ScreenEffectComponent;

UCLASS()
class CUBE_SKILL_API ACS_PlayerCharacter : public ACS_BaseCharacter
{
	GENERATED_BODY()

public:
	ACS_PlayerCharacter();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 翻转被触发时启动显示刷新（绑定在组件的 OnOrientationChanged 上） */
	UFUNCTION()
	void HandleFlipStarted();

	/** 定时器回调：写一次朝向，动画播完就停表 */
	void UpdateDisplayFromTimer();

	/** 把当前显示朝向写给显示部件 */
	void ApplyDisplayRotation();

	/** 没手动指定显示部件时，按 Tag / 唯一网格自动找 */
	void ResolveDisplayTarget();

public:
	/** 自然扎根：禁移动/输入侧在控制器检查；返回 false 表示已在定身中。 */
	UFUNCTION(BlueprintCallable, Category = "CS|NatureRoot")
	bool ApplyNatureRoot(float Duration);

	UFUNCTION(BlueprintCallable, Category = "CS|NatureRoot")
	void ClearNatureRoot();

	UFUNCTION(BlueprintPure, Category = "CS|NatureRoot")
	bool IsNatureRooted() const { return bIsNatureRooted; }

	/** 定身期间由扎根区每帧调用：清速度，防止击退把人推走。 */
	void ForceNatureRootHold();

	/**
	 * 进入毒气减速。Ratio 与敌人一致：0.5 = 速度减半。
	 * 多块毒区用引用计数；更强减速会覆盖当前倍率。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|NatureGas")
	void EnterNatureGasSlow(float Ratio);

	/** 离开一块毒区；引用归零后按 RecoverySeconds 渐变回原速。 */
	UFUNCTION(BlueprintCallable, Category = "CS|NatureGas")
	void ExitNatureGasSlow(float RecoverySeconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Health")
	TObjectPtr<UCS_HealthComponent> HealthComponent;

	/**
	 * 元素受击效果（被火烧时镜头前喷火）
	 *
	 * 只由火焰/元素源调用，不参与伤害结算。
	 * 特效资产、时长、偏移都在蓝图里的 ScreenEffectComponent 上配。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|ScreenEffect")
	TObjectPtr<UCS_ScreenEffectComponent> ScreenEffectComponent;

	/** 方块翻转组件（BP 里 Add Component 添加，BeginPlay 自动按类型缓存） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|Cube")
	TObjectPtr<UCS_CubeRotationComponent> CubeRotation;

	/**
	 * 承接朝向的显示部件
	 *
	 * 留空时自动找：先找 Tag 为 CubeDisplay 的场景组件，再退到角色上唯一的 StaticMesh。
	 * 要精确控制就在蓝图里指过来（指 cube mesh，不要指负责展示倾斜的 Pivot）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Cube")
	TObjectPtr<USceneComponent> CubeDisplayMesh;

	/** 显示刷新间隔（秒），默认 1/60 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Cube", meta = (ClampMin = "0.001"))
	float DisplayUpdateInterval = 0.016f;

	/**
	 * 临时诊断开关：把翻转显示链路的状态打到屏幕上
	 *
	 * 排查"按键有日志但方块不转"时打开，确认一下几件事：
	 *   Mesh=<null>  → 显示部件没解析出来，问题在 ResolveDisplayTarget
	 *   差=0°        → 部件已经写到位了，问题在别的东西覆盖了相对旋转
	 *   目标一直在变但实际不变 → 定时器/组件 Tick 没在跑
	 * 定位完就关掉。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Cube|Debug")
	bool bDebugFlipDisplay = false;

private:
	/** 打印一次翻转显示链路状态（固定 key，屏幕上只留最新一条） */
	void DebugPrintFlip(const TCHAR* Where);

	int32 FlipDebugTickCount = 0;

	UPROPERTY(VisibleAnywhere , Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;
	
	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** 显示刷新用的定时器；动画结束即清空 */
	FTimerHandle DisplayTimerHandle;

	bool bIsNatureRooted = false;
	uint8 SavedMovementMode = 0;
	FTimerHandle NatureRootTimerHandle;

	/** BeginPlay 记下的走路全速，毒气减速以此为基准，避免叠乘。 */
	float NatureGasBaseWalkSpeed = 500.f;
	int32 NatureGasSlowOverlapCount = 0;
	float NatureGasActiveSlowRatio = 0.f;
	bool bNatureGasRecovering = false;
	float NatureGasRecoveryElapsed = 0.f;
	float NatureGasRecoveryDuration = 0.f;
	float NatureGasRecoveryStartSpeed = 0.f;

	void StopNatureGasRecovery();
	void ApplyNatureGasWalkSpeed(float Ratio);
	void UpdateActorTickForNatureGas();
};
