// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_TrailSlowField.generated.h"

class ACS_EnemyCharacter;

/**
 * 轨迹减速场
 *
 * 为什么需要这个 Actor：
 *   自然方块飞行时把绿雾留在【地面】，但方块回收后会被 Destroy()，
 *   以方块为宿主的一切（Tick、定时器、成员数据）都会一起消失。
 *   若不接管，方块一回收，地面上的绿雾就再也不减速了 ——
 *   与"路径留雾、雾会减速"的设计直接冲突。
 *
 * 职责：
 *   · 持有绿雾位置列表，定期逐个做球形 Overlap
 *   · 对范围内的敌人施加减速
 *   · 自身寿命到了就销毁自己
 *
 * 设计取舍：
 *   减速区域是一个个离散的球（每团雾一个），不是一条连续的胶囊体。
 *   原因是雾本身就是按 TrailSpacing 间隔生成的离散点，
 *   用离散球判定与肉眼看到的雾团一一对应，调试时不会"看着在雾里却没减速"。
 */
UCLASS()
class CUBE_SKILL_API ACS_TrailSlowField : public AActor
{
	GENERATED_BODY()

public:
	ACS_TrailSlowField();

	/**
	 * 初始化减速场
	 *
	 * @param InPoints        绿雾的世界坐标列表
	 * @param InRadius        每团雾的减速半径（cm）
	 * @param InSlowRatio     减速比例（0~1，0.5 = 速度减半）
	 * @param InSlowDuration  每次判定施加的减速持续时间（秒）
	 * @param InCheckInterval 检测间隔（秒）
	 * @param InLifetime      减速场自身寿命（秒），到时自动销毁
	 * @param InIgnoreActor   需要排除的 Actor（通常是玩家，避免误伤）
	 */
	void InitField(const TArray<FVector>& InPoints, float InRadius, float InSlowRatio,
		float InSlowDuration, float InCheckInterval, float InLifetime, AActor* InIgnoreActor);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 对所有存活雾气做范围检测并减速 */
	void ApplySlowToEnemiesInField();

	/** 推进已减速敌人的恢复计时，到期的还原原速 */
	void UpdateSlowedEnemies(float DeltaSeconds);

	/**
	 * 单个敌人的减速状态
	 *
	 * 由本减速场自己记录原始速度，而不是每次去读 MaxWalkSpeed 反推 —
	 * 后者在多个系统同时修改速度时会误判，导致永远恢复不回正常速度。
	 */
	struct FEnemySlowState
	{
		/** 被减速前的原始速度 */
		float OriginalSpeed = 0.f;

		/** 本次设置的减速值，用于到期时确认是否仍是自己的修改 */
		float SlowedSpeed = 0.f;

		/** 减速剩余时间（秒） */
		float RemainingTime = 0.f;

		/** 目标移动组件（弱引用，敌人销毁后自动失效） */
		TWeakObjectPtr<class UCharacterMovementComponent> MoveComp;
	};

	/** 当前被本减速场减速的敌人 */
	TMap<TWeakObjectPtr<ACS_EnemyCharacter>, FEnemySlowState> SlowedEnemies;

	/** 绿雾世界坐标 */
	TArray<FVector> Points;

	/** 每团雾的减速半径（cm） */
	float SlowRadius = 150.f;

	/** 减速比例（0~1） */
	float SlowRatio = 0.5f;

	/** 每次判定的减速持续时间（秒） */
	float SlowDuration = 3.f;

	/** 检测间隔（秒） */
	float CheckInterval = 0.5f;

	/** 自身剩余寿命（秒） */
	float RemainingLifetime = 0.f;

	/** 检测累计计时 */
	float ElapsedSinceCheck = 0.f;

	/** 需要排除的 Actor（玩家） */
	TWeakObjectPtr<AActor> IgnoredActor;
};
