// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_FireSprayTrap.generated.h"

class USphereComponent;
class UBoxComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;

/**
 * 球形喷火机关
 *
 * 一个球体，沿自身 Forward（X 轴）方向喷出火焰，并对长方体范围内的目标造成伤害。
 *
 * 与已有机关的区别：
 *   · FirePillar   —— 地面向上烧的柱状火焰
 *   · FlameTongue  —— 挂在方块上的定向火舌
 *   · 本机关       —— 固定位置的球形喷口，单向喷射，做地牢陷阱用
 *
 * 朝向约定：
 *   喷射方向 = Actor 的 Forward。摆放时旋转机关即可改变喷射方向。
 *
 * 伤害判定：
 *   不用球形范围，改成长方体 —— 因为火焰是一条柱状，用盒子贴得更准。
 *   盒子从球体表面开始、沿 Forward 延伸 DamageBoxLength。
 */
UCLASS()
class CUBE_SKILL_API ACS_FireSprayTrap : public AActor
{
	GENERATED_BODY()

public:
	ACS_FireSprayTrap();

	/** 手动触发一次喷射（可用于蓝图连事件） */
	UFUNCTION(BlueprintCallable, Category = "CS|FireTrap")
	void TriggerSpray();

	/** 立即停止当前喷射 */
	UFUNCTION(BlueprintCallable, Category = "CS|FireTrap")
	void StopSpray();

	/** 当前是否正在喷火 */
	UFUNCTION(BlueprintPure, Category = "CS|FireTrap")
	bool IsSpraying() const { return bSpraying; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 开始一次喷射 */
	void StartSpray();

	/** 把可调参数写进 Niagara */
	void ApplyFXParameters();

	/** 按参数摆放伤害盒（位置 / 尺寸都在这里算） */
	void ApplyDamageBoxLayout();

	/** 取伤害盒内所有目标并结算一次伤害 */
	void ApplySprayDamage();

	// ---------- 组件 ----------

	/** 球形喷口本体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|FireTrap")
	TObjectPtr<USphereComponent> SphereComp;

	/** 球体外观网格 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|FireTrap")
	TObjectPtr<UStaticMeshComponent> SphereMesh;

	/** 火焰特效组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|FireTrap")
	TObjectPtr<UNiagaraComponent> SprayFXComp;

	/** 伤害判定长方体（QueryOnly，只做检测不挡路） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|FireTrap")
	TObjectPtr<UBoxComponent> DamageBox;

	/** 喷射时的光源（可选，增强氛围） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|FireTrap")
	TObjectPtr<UPointLightComponent> SprayLight;

	// ---------- 外观 ----------

	/** 球体半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Appearance", meta = (ClampMin = "5.0", Units = "cm"))
	float SphereRadius = 60.f;

	/** 球体是否显示（纯机关可以隐藏球体，只留火焰） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Appearance")
	bool bShowSphereMesh = true;

	// ---------- 喷射特效 ----------

	/**
	 * 喷射使用的特效
	 *
	 * 默认 NS_Sprayer_Flame：Flamethrower 资源包里的持续型喷射火焰。
	 * 该特效自身循环播放、不会自毁，所以"喷多久"完全由 SprayDuration 控制。
	 * 颜色等外观一律保持特效原样，本类不做任何改写。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX")
	TObjectPtr<UNiagaraSystem> SprayFX;

	/** 特效整体缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX", meta = (ClampMin = "0.01"))
	float FXScale = 1.f;

	/** 喷射距离（cm），对应 Niagara 的 User.Distance */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX", meta = (ClampMin = "10.0", Units = "cm"))
	float SprayDistance = 400.f;

	/** 扩散角倍率（User._SpreadAngleScale），越大喷得越散 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX", meta = (ClampMin = "0.0"))
	float SpraySpread = 1.f;

	/** 是否播放特效自带音效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX")
	bool bEnableAudio = false;

	/** 是否开启喷射光源 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|FX")
	bool bEnableLight = true;

	// ---------- 喷射节奏 ----------

	/** 两次喷射之间停多久（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float SprayInterval = 3.f;

	/** 每次喷射持续多久（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Timing", meta = (ClampMin = "0.1", Units = "s"))
	float SprayDuration = 1.5f;

	/** 启动后多久开始第一次喷射（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float InitialDelay = 0.f;

	/** 是否自动循环喷射（关闭则需要手动 TriggerSpray） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Timing")
	bool bAutoLoop = true;

	// ---------- 伤害长方体 ----------

	/** 伤害盒长度（沿喷射方向，从球体表面往外算） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|DamageBox", meta = (ClampMin = "10.0", Units = "cm"))
	float DamageBoxLength = 400.f;

	/** 伤害盒宽度（横向） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|DamageBox", meta = (ClampMin = "5.0", Units = "cm"))
	float DamageBoxWidth = 150.f;

	/** 伤害盒高度（竖向） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|DamageBox", meta = (ClampMin = "5.0", Units = "cm"))
	float DamageBoxHeight = 150.f;

	/** 让伤害盒长度自动跟随 SprayDistance */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|DamageBox")
	bool bMatchBoxLengthToSpray = true;

	/** 在编辑器/PIE 里画出伤害盒（调位置时用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|DamageBox")
	bool bShowDebugBox = true;

	// ---------- 伤害数值 ----------

	/** 每次结算造成的伤害，0 = 不造成伤害（纯装饰机关） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Damage", meta = (ClampMin = "0.0"))
	float DamagePerTick = 10.f;

	/** 伤害结算间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Damage", meta = (ClampMin = "0.05", Units = "s"))
	float DamageInterval = 0.5f;

	/** 是否伤害敌人 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Damage")
	bool bDamageEnemies = true;

	/** 是否伤害玩家 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FireTrap|Damage")
	bool bDamagePlayer = true;

private:
	/** 是否正在喷火 */
	bool bSpraying = false;

	/** 距下次喷射开始的倒计时 */
	float SprayCooldown = 0.f;

	/** 本次喷射剩余时间 */
	float SprayRemaining = 0.f;

	/** 伤害结算累计时间 */
	float DamageElapsed = 0.f;
};
