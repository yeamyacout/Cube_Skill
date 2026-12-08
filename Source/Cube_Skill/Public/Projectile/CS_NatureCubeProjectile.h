// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "NiagaraSystem.h"
#include "Projectile/CS_CubeProjectile.h"
#include "CS_NatureCubeProjectile.generated.h"

class ACS_EnemyCharacter;
class UNiagaraComponent;

/**
 * 自然方块
 *
 * 三套效果（对应设计文档的三个分支）：
 *   1. 发射神秘气液体 —— 方块飞行时沿途留下轨迹标记，轨迹存活一段时间后消失；
 *      敌人走进轨迹范围会被减速
 *   2. 命中敌人留下自然标记 —— 敌人身上保留自然属性，持续一段时间
 *   3. 命中敌人触发的负面状态 —— 中毒（持续伤害）+ 减速
 *
 * 所有时长、半径、倍率都暴露在蓝图，可直接调整。
 */
UCLASS()
class CUBE_SKILL_API ACS_NatureCubeProjectile : public ACS_CubeProjectile
{
	GENERATED_BODY()

public:
	ACS_NatureCubeProjectile();

	/**
	 * 把手上方块的翻转姿态写进方块自身的旋转
	 *
	 * 这是"两个球永远贴在方块自己的左右面上"的关键：
	 *   球的朝向取自方块自身坐标系的 ±Y，
	 *   所以只要把玩家的翻转结果作用到方块自己的旋转上，
	 *   无论方块飞向世界哪个方向，两球都会跟着方块的面走。
	 *
	 * @param ModelRotation 手上方块相对基准的姿态（来自旋转组件的 DisplayQuat）
	 */
	void ApplyHandCubeRotation(const FQuat& ModelRotation);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 命中敌人时挂上自然属性（毒 / 减速是其载荷） */
	virtual void OnEnemyHitEffect(ACS_EnemyCharacter* Enemy) override;

	/** 状态变化：回收/被阻挡时停掉飞行循环音 */
	UFUNCTION()
	void HandleStateChanged();
	/**
	 * 攻击判定形态：方块【左右两个面】各一个球
	 *
	 * 之前是"以方块为中心的一整圈球"，
	 * 现在改成"贴住左右两个外表面各生成一个球"，
	 * 玩家旋转手中方块即可改变这两个球的朝向，
	 * 与设计中"通过旋转方块决定能力释放朝向"一致。
	 */
	virtual void GetEnemyDetectSpheres(TArray<FDetectSphere>& OutSpheres) const override;

	/** 取方块水平面的半边长（cm），用于把球心推到外表面 */
	float GetCubeHalfExtent() const;

	// ========== 1. 飞行轨迹 ==========

	/** 在方块当前位置留下一个轨迹标记 */
	void SpawnTrailMark();

	/**
	 * 为单个路径点生成普通 Niagara 特效
	 *
	 * 用于绿色雾、吸收类等"每个点一个实例"的特效。
	 */
	void SpawnPointFX(const FVector& Location);

	/**
	 * 在该位置生成一个路径点 Actor
	 *
	 * 该点会登记到 ACS_TrailGroup，
	 * 后续的减速、被雷电激活、激活后僵直全部由轨迹组统一处理。
	 */
	void SpawnTrailMarkActor(const FVector& Location, UNiagaraSystem* FX);

	/** 取得（必要时创建）本颗方块所属的轨迹组 */
	class ACS_TrailGroup* EnsureTrailGroup();

	// ========== 轨迹参数 ==========

	/** 轨迹标记使用的特效（发射神秘气液体） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	TObjectPtr<UNiagaraSystem> TrailFX;

	/** 轨迹标记存活时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.1", Units = "s"))
	float TrailLifetime = 5.f;

	/** 相邻两个轨迹标记的最小间距（cm），越小轨迹越连贯 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "1.0", Units = "cm"))
	float TrailSpacing = 80.f;

	/**
	 * 轨迹特效相对飞行路径的位置偏移（cm，世界方向）
	 *
	 * 这类瘴气特效的【原点在雾的底边】，粒子从曲线往上飘成长，
	 * 直接把飞行路径当曲线点会让雾整体"压在"方块下方，看起来偏低。
	 * 想抬高就加 Z（比如 60~120），想左右挪就调 X/Y。
	 * 对样条模式和逐点模式同时生效。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (Units = "cm"))
	FVector TrailFXOffset = FVector(0.f, 0.f, 0.f);

	/** 轨迹标记的缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.01"))
	float TrailFXScale = 1.f;

	/**
	 * 整条路径被触发后，换成这个特效
	 *
	 * 只有【没勾颜色覆盖】时才会用到：此时改成双组件交叉淡化 ——
	 * 新系统挂到同一个 Actor 上，旧组件只 Deactivate 让粒子自然排空，
	 * 所以不会再出现"中间空一段"。
	 *
	 * 要求：这个特效必须也依赖样条（NS_Spline_* 系列），否则会退回逐点生成。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	TObjectPtr<UNiagaraSystem> PathTriggeredFX;

	/**
	 * 触发后是否只改颜色（推荐开启）
	 *
	 * 路径特效换了系统就意味着"旧粒子清空 + 新系统重新攒满"，
	 * 中间必然空一段。而多数"换特效"其实只是换颜色，
	 * 这时直接覆盖 User.Tint 即可无缝过渡：粒子一个都不中断。
	 *
	 * 开启后 PathTriggeredFX 不再生效。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	bool bOverridePathTint = false;

	/** 触发后的路径颜色（对应 Niagara 的 User.Tint），仅 bOverridePathTint 开启时生效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (EditCondition = "bOverridePathTint"))
	FLinearColor PathTriggeredTint = FLinearColor(0.095f, 0.f, 1.f, 1.f);

	/**
	 * 交叉淡化的过渡时长（秒）
	 *
	 * 仅在不勾颜色覆盖、且 PathTriggeredFX 是另一个系统时生效。
	 * 旧组件在这个时间后销毁，它的残余粒子按资产里的粒子寿命自然消散；
	 * 所以这个值最好 >= 该资产的粒子寿命，否则旧粒子会被硬切掉。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (ClampMin = "0.0", Units = "s"))
	float PathTransitionDuration = 3.f;

	/**
	 * 路径触发特效的缩放
	 *
	 * 作用于样条特效组件本身；若资产内部用绝对尺寸参数控制大小，
	 * 这里可能看不出变化，此时改资产里的 User 参数。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.01"))
	float PathTriggeredFXScale = 1.f;

	// ---------- 被雷电触发后【叠加】的附加特效 ----------

	/**
	 * 雷触发整条轨迹时，额外叠在路径上的特效
	 *
	 * 与"改颜色 / 换系统"是并存的另一层：原来的自然路径照常保留，
	 * 只有被雷电碰过的轨迹才会多出这一套，没被碰过的路径保持原样。
	 * 要求：它必须依赖样条数据接口（NS_Spline_* 那类）才会沿整条路径生成；
	 * 不依赖样条的系统请留给逐点生成或改用 PathTriggeredFX。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	TObjectPtr<UNiagaraSystem> PathExtraFX;

	/** 附加特效的组件缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (EditCondition = "PathExtraFX", ClampMin = "0.01"))
	float PathExtraFXScale = 1.f;

	/**
	 * 附加特效的左右偏移（cm）
	 *
	 * 0  = 沿路径居中生成一份；
	 * >0 = 路径左右两侧各生成一份（±偏移），两边同时存在。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (EditCondition = "PathExtraFX", ClampMin = "0.0", Units = "cm"))
	float PathExtraFXSideOffset = 0.f;

	/** 是否给附加特效覆盖 User.Tint（资产里必须有这个颜色参数，否则静默不生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (EditCondition = "PathExtraFX"))
	bool bOverridePathExtraTint = false;

	/** 附加特效的颜色（对应 Niagara 的 User.Tint） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail",
		meta = (EditCondition = "bOverridePathExtraTint"))
	FLinearColor PathExtraTint = FLinearColor::White;

	/**
	 * 是否覆盖样条特效的外观参数
	 *
	 * 默认【关闭】：NS_Spline_MiasmaBoil 的参数是归一化量纲
	 * （Extent 默认 0.05、_Size 默认 100），按 cm 硬塞会让雾直接看不见。
	 * 只有确认知道这些参数的语义时才打开。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	bool bOverrideSplineFXParams = false;

	/**
	 * 轨迹特效的发射球面半径
	 *
	 * 仅逐点模式（不依赖样条的特效）或开启 bOverrideSplineFXParams 时生效。
	 * 瘴气这类样条特效的 User.Extent 是归一化值，不要按 cm 填。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0.01"))
	float TrailFXExtent = 0.05f;

	/** 轨迹特效亮度（User._Brightness），默认值偏暗 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "0"))
	float TrailFXBrightness = 2.f;

	/**
	 * 是否整条路径共用一个样条特效（默认开启）
	 *
	 * 注意：瘴气系统(NS_Spline_MiasmaBoil / MiasmaBoil1)内部 7 个发射器都用
	 * SampleSplinePositionByUnitDistanceWS 取位置，拿不到样条时采样恒为
	 * (0,0,0)，粒子会全部堆在【世界原点】。所以这类特效必须由自带
	 * SplineComponent 的蓝图（TrailSplineVFXClass）承载，不能逐点生成。
	 *
	 * 只有确认某个特效【不】依赖样条（如普通球形喷雾）时，
	 * 才关掉它走逐点生成，每个路径点一个独立实例。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	bool bUseSplineTrail = true;

	/**
	 * 轨迹的样条特效蓝图
	 *
	 * 默认用 BP_SplineVFX_MiasmaBoil（瘴气）。
	 * 仅当 bUseSplineTrail 开启时使用。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail")
	TSubclassOf<AActor> TrailSplineVFXClass;

	/** 轨迹减速的生效半径（cm），会传给轨迹组作为判定半径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail", meta = (ClampMin = "1.0", Units = "cm"))
	float TrailSlowRadius = 150.f;

	/**
	 * 轨迹判定球的调试显示持续时间（秒）
	 *
	 * 轨迹组的检测是低频的，若球存活时间太短会闪烁断续，
	 * 给一个明显大于检测间隔的值让球持续可见。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Trail|Debug", meta = (ClampMin = "0.05", Units = "s"))
	float TrailDebugDrawDuration = 3.f;

	// ========== 负面状态参数 ==========

	/** 减速比例（0~1，0.5 = 速度减半） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Slow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SlowRatio = 0.5f;

	/** 命中后的减速持续时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Slow", meta = (ClampMin = "0.1", Units = "s"))
	float SlowDuration = 3.f;

	// ========== 左右两面攻击判定 ==========

	/** 左右两面攻击球的半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "1.0", Units = "cm"))
	float SideSphereRadius = 120.f;

	/** 调整左右两球相对方块外表面的额外外扩距离（cm），0 = 正好贴着表面 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "0.0", Units = "cm"))
	float SideSphereSurfaceGap = 0.f;

	/** 拿不到方块网格时使用的半边长兜底值（cm），引擎默认 Cube 是 100cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|Attack", meta = (ClampMin = "1.0", Units = "cm"))
	float HalfSizeFallback = 50.f;

	// ========== 左右两侧喷毒特效 ==========

	/**
	 * 两侧喷射的特效
	 *
	 * 默认用 FlameThrower 资源包里的 NS_Sprayer_Poison，
	 * 分别挂在方块左右两个面上，朝外喷毒。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray")
	TObjectPtr<UNiagaraSystem> SideSprayFX;

	/** 是否启用两侧喷毒 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray")
	bool bEnableSideSpray = true;

	/** 喷毒特效的喷射距离（cm），对应 Niagara 的 User.Distance */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray", meta = (ClampMin = "1.0", Units = "cm"))
	float SideSprayDistance = 200.f;

	/** 喷毒特效的扩散角倍率（User._SpreadAngleScale），越大越散 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray", meta = (ClampMin = "0.0"))
	float SideSpraySpread = 1.f;

	/** 喷毒特效的整体缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray", meta = (ClampMin = "0.01"))
	float SideSprayScale = 1.f;

	/**
	 * 是否播放喷射自带的音效
	 *
	 * 关闭（默认）：方块飞行时不响，避免左右两个喷口同时出声太吵。
	 * 开启：使用资源包里自带的毒液喷射音。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|NatureCube|SideSpray")
	bool bSideSprayAudioEnabled = false;

	/** 左右两侧的喷毒组件（由 BeginPlay 创建，随方块一起销毁） */
	UPROPERTY()
	TObjectPtr<class UNiagaraComponent> SideSprayLeftComp;

	UPROPERTY()
	TObjectPtr<class UNiagaraComponent> SideSprayRightComp;

	/** 生成两侧喷毒特效 */
	void SpawnSideSpray();

	/** 每帧把两侧喷毒同步到方块当前的两个面上 */
	void UpdateSideSprayTransforms();

private:
	/**
	 * 本颗方块生成的轨迹组（弱引用）
	 *
	 * 同一次飞行产生的所有 ACS_TrailMark 都登记到这一个组里，
	 * 方块销毁后组仍独立存活，负责在"电一个点"时广播整条路径。
	 */
	TWeakObjectPtr<class ACS_TrailGroup> ActiveTrailGroup;

	/**
	 * 当前生成的瘴气样条特效 Actor
	 *
	 * NS_Spline_MiasmaBoil 的每个发射器都绑定 MySpline 数据接口，
	 * 没有样条就什么都不显示，所以只能"一条路径一个样条特效"，
	 * 不能像普通特效那样每个点单独生成。
	 */
	TWeakObjectPtr<AActor> TrailSplineActor;

	/** 本颗方块飞行经过的路径点（世界坐标），用于重建样条 */
	TArray<FVector> TrailSplinePoints;

	/**
	 * 瘴气样条是否已初始化
	 *
	 * 只允许在第一次建样条时 ReinitializeSystem；
	 * 之后每次新增点只 UpdateSpline，否则飞行中每秒会重建几十次模拟，
	 * 粒子永远来不及积累，画面上一片空白。
	 */
	bool bTrailSplineInitialized = false;

	/**
	 * 样条特效的销毁定时器
	 *
	 * 样条特效整条路径只有一个 Actor，没有"每个点各自到期"的机制，
	 * 必须自己按 TrailLifetime 把它收掉，否则雾迹会一直留在场上。
	 */
	FTimerHandle TrailSplineLifetimeHandle;

	/**
	 * 把样条特效的销毁时间往后推 TrailLifetime
	 *
	 * 每新增一个路径点调用一次：还在飞就续期，停手后整条雾迹一起消失。
	 */
	void RefreshTrailSplineLifetime();

	/**
	 * 把当前收集到的路径点写入瘴气样条
	 *
	 * 每次新增路径点后调用，让瘴气带随飞行逐渐延长。
	 */
	void UpdateTrailSpline();

	/** 从默认蓝图生成瘴气样条 Actor（不存在时创建） */
	AActor* EnsureTrailSplineActor();

	/** 上次生成轨迹标记的位置，用于控制间距 */
	FVector LastTrailLocation = FVector::ZeroVector;

	/** 是否已经生成过第一个轨迹标记 */
	bool bTrailStarted = false;

	/** 方块是否仍在飞行（回收后不再生成轨迹） */
	bool bTrailActive = true;
};
