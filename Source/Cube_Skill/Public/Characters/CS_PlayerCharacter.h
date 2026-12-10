// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "CS_BaseCharacter.h"
#include "CS_PlayerCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class USceneComponent;
class UMeshComponent;
class UStaticMeshComponent;

/** 丢出前某个展示组件自己的隐藏标记。收回时按组件还原，避免把未解锁宝石一起打开。 */
struct FCSHeldCubeHiddenState
{
	TWeakObjectPtr<USceneComponent> Component;
	bool bWasHiddenInGame = false;
};
class UCS_HealthComponent;
class UCS_CubeRotationComponent;
class UCS_AbilityCollectionComponent;
class UCS_CubeAbilityDataAsset;
class UCS_ScreenEffectComponent;
class UNiagaraComponent;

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

	/** 收集展示根和它下面的全部子组件。Cube 自己没有网格，主模型在子级。 */
	void CollectHeldCubeVisuals(USceneComponent* Component, TArray<USceneComponent*>& OutComponents) const;

	/** 没手动指定显示部件时，按 Tag / 唯一网格自动找 */
	void ResolveDisplayTarget();

	/** 能力选中变化：把属性 UI 转到对应面 */
	UFUNCTION()
	void HandleAbilitySelectionChanged(int32 SlotIndex, UCS_CubeAbilityDataAsset* Ability);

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

	/**
	 * 血条方块在蓝图视口里的位置和大小
	 *
	 * 只放一颗。拖它决定满血时游戏里方块的位置，缩放也以它为准。
	 * 血量掉到 0 时，方块从这里沿摄像机向下滚 HealthCubeDrop。
	 * 进游戏后这颗灰方块藏起来。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|HealthCube", meta = (DisplayName = "血条方块"))
	TObjectPtr<UStaticMeshComponent> HealthCubeFull;

	/** 空血时方块相对满血位置往下移多少（摄像机局部，厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|HealthCube", meta = (ClampMin = "0.0", DisplayName = "掉血下移"))
	float HealthCubeDrop = 80.f;

	/**
	 * 血条填充，跟血条方块一样挂在摄像机上。
	 *
	 * 在蓝图里把它拖到方块旁边。沿自己的局部 Z 从底部按血量缩短，
	 * 不再用屏幕像素定位，换分辨率时条和方块不会分开。
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|HealthCube", meta = (DisplayName = "血条填充"))
	TObjectPtr<UStaticMeshComponent> HealthBarFill;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|HealthCube", meta = (DisplayName = "血条填充颜色"))
	FLinearColor HealthBarFillColor = FLinearColor(0.86f, 0.16f, 0.12f, 1.f);

	/** 按当前显示血量缩短填充。0 藏起填充，1 用蓝图里摆好的满血尺寸。 */
	void SetHealthBarPercent(float Percent);

	/**
	 * 丢出期间藏起手上的展示方块，并关掉 E/Q
	 *
	 * Cube 自己往往没有网格，看得见的模型挂在它下面。
	 * 这里会连同所有子组件一起藏；Pan 上的属性圆盘不是它的子组件，不受影响。
	 * 每个组件按自己原来的隐藏标记恢复，未解锁的宝石不会被强制打开。
	 * 丢出前已经按下、还在播的那次翻转会播完；丢出之后的新按键直接丢掉。
	 * 飞行方块销毁（飞回身边）后再打开，朝向就是丢出时已经决定的那一面。
	 */
	void SetHeldCubeVisualSuppressed(bool bSuppressed);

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

	// ============================================================
	//  属性 UI 旋转（方块绕自身 Z 轴转到当前能力的面）
	// ============================================================

	/**
	 * 属性 UI 的旋转枢轴（蓝图里的 Pan）
	 *
	 * 留空时自动找：先找 Tag "AbilityVisual" 的场景组件，再找名字为 Pan 的。
	 * 旋转绕的是它【自己的本地 Z 轴】，蓝图里摆好的 Pitch / Roll 与位置都会保留。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|UI")
	TObjectPtr<USceneComponent> AbilityVisualPivot;

	/**
	 * 每个能力槽对应的目标偏航角（度）
	 *
	 * 索引 0/1/2 = 火 / 雷 / 自然，默认 {0, -120, -240}：
	 *   朝 +X 是火，往左转 120° 是雷，再往左 120°（等价 +120°）是自然。
	 * 角度以蓝图里枢轴的初始姿态为 0 度。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|UI")
	TArray<float> AbilitySlotYaws{ 0.f, -120.f, -240.f };

	/** 转向时长（秒）；<= 0 表示瞬间到位 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|UI", meta = (ClampMin = "0.0", Units = "s"))
	float AbilityTurnDuration = 0.25f;

	/**
	 * 手动把属性 UI 转到某个槽位
	 *
	 * SlotIndex = -1（基础白方块）时保持当前朝向不动：白色方块没有属性面。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|UI")
	void ApplyAbilityVisualSlot(int32 SlotIndex, bool bInstant = false);

	// ---------- 试炼关开局给满能力 ----------

	/**
	 * 进关卡时是否直接解锁全部三个能力
	 *
	 * 最终试炼关专用：那里是纯挑战场景，不该要求玩家先在前面的关卡里刷齐能力。
	 * 只在 CS 能力集合组件已恢复存档状态之后执行，所以"试炼关"自己打开它即可，
	 * 其他关卡保持 false 不受影响。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability")
	bool bUnlockAllAbilitiesOnStart = false;

	/** 把 1/2/3 三个内置能力一次性发给玩家 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability")
	void UnlockAllAbilities(class UCS_AbilityCollectionComponent* Collection);

	// ---------- 方块发光 ----------

	/**
	 * 方块上"发光部件"的网格体（直接拖组件进来）
	 *
	 * 留空时自动找：Tag "AbilityGlow" → 名字 Cube → 名字含 lightcube / light / glow。
	 * 本项目里这个组件实际叫 lightcube，用 M_CubeLight 材质，参数名 GlowColor。
	 * 颜色会写到这个网格体【所有材质槽】，参数名对不上的槽自动忽略，
	 * 所以不需要知道发光材质是第几号槽。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Glow")
	TObjectPtr<UMeshComponent> AbilityGlowMesh;

	/** 发光材质里暴露的颜色参数名（材质编辑器里那个参数的名字） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Glow")
	FName GlowColorParam = TEXT("GlowColor");

	/** 基础白方块（没有任何能力被选中）时的发光颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Glow")
	FLinearColor DefaultGlowColor = FLinearColor::White;

	// ---------- 圆盘上的 Gem ----------

	/**
	 * 每个能力槽对应的 Gem 网格体（索引 0/1/2 = 火 / 雷 / 自然）
	 *
	 * 未解锁时隐藏、解锁时显示；亮度写到该网格体所有材质槽，参数名对不上就忽略。
	 * 留空的格子会按名字自动补：FireGem / ThunderGem / NatureGem。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|UI")
	TArray<TObjectPtr<UMeshComponent>> AbilitySlotGems;

	/** Gem 材质里暴露的亮度（标量）参数名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Gem")
	FName GemBrightnessParam = TEXT("Brightness");

	/** 选中的那颗 Gem 的亮度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Gem")
	float GemSelectedBrightness = 1.f;

	/** 已解锁但未选中的 Gem 亮度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Gem")
	float GemUnlockedBrightness = 0.25f;

	/** 未解锁 Gem 的亮度（可见性已关，这里给 0 更保险） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|Gem")
	float GemLockedBrightness = 0.f;

	/** 按当前解锁状态刷新三颗 Gem 的可见性（蓝图也能手动调） */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|UI")
	void RefreshAbilityGems();

	/** 按当前选中能力刷新方块发光颜色与三颗 Gem 的亮度（蓝图也能手动调） */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Glow")
	void RefreshAbilityVisualColors();

	// ---------- 宝石粒子特效（只有选中那颗才播） ----------

	/**
	 * 三颗宝石的粒子特效组件（索引 0/1/2 = 火 / 雷 / 自然）
	 *
	 * 特效组件本身是在蓝图里挂在宝石下面的，这里只负责开关，不创建任何组件。
	 * 留空的格子会自动到对应宝石的子级里找（兼容 FireGem 与 FireGem1 两种命名），
	 * 所以正常不需要手工填；只有自动找错了才用这里覆盖。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|Ability|GemFX")
	TArray<TObjectPtr<UNiagaraComponent>> AbilitySlotGemFXComps;

	/** 按当前选中能力开关三颗宝石的特效（蓝图也能手动调） */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|GemFX")
	void RefreshAbilityGemFX();

	/**
	 * 调试：把角色上所有网格体、它们的材质槽和暴露出来的参数名打到 Output Log
	 *
	 * BeginPlay 会自动打一次。发光颜色 / Gem 亮度不生效时，先看这段日志：
	 * 里面列出的组件名就是 AbilityGlowMesh 该拖的东西，参数名就是 GlowColorParam 该填的值。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Glow")
	void DebugPrintMaterialComponents();

	// ---------- 第一人称显示 ----------

	/**
	 * 第一人称下不显示自己的头部（骨骼网格）
	 *
	 * 只改本人看到的画面：隐藏骨骼 = 把骨骼缩放写 0，碰撞、动画、游戏逻辑都不动。
	 * 被藏掉的那部分不投影，身体其余部分（手臂、腿、影子）照旧。
	 * 关闭这个开关就是在蓝图里把"第一人称隐藏自身头部"取消勾选。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FirstPerson", meta = (DisplayName = "第一人称隐藏自身头部"))
	bool bHideOwnHeadInFirstPerson = true;

	/**
	 * 要隐藏的骨骼名；留空 = 自动按 head / neck / hair / eye 等关键字找。
	 *
	 * 注意 UE 隐藏骨骼的实现是把骨骼缩放写成 0，子骨骼会一起塌掉：
	 * 填 spine 这类父骨骼会连手臂一起消失，所以默认只藏到头 / 颈这一层。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FirstPerson", meta = (DisplayName = "第一人称隐藏骨骼"))
	TArray<FName> FirstPersonHiddenBones;

	/** 一个骨骼都没匹配到时的兜底：整只网格只对本人隐藏（影子保留，联机时别人仍能看到你） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|FirstPerson", meta = (DisplayName = "没找到骨骼时整只隐藏"))
	bool bHideWholeMeshIfNoBoneMatched = false;

	/** 第一人称隐藏自身头部：按名字匹配骨骼并隐藏。只在本地控制的角色上生效 */
	UFUNCTION(BlueprintCallable, Category = "CS|FirstPerson")
	void ApplyFirstPersonHeadHide();

protected:
	/** 新能力解锁：把对应 Gem 打开 */
	UFUNCTION()
	void HandleAbilityGranted(UCS_CubeAbilityDataAsset* Ability);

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

	/** 手上展示方块是否因丢出而被藏起，避免重复开关把原来的隐藏状态写丢 */
	bool bHeldCubeVisualSuppressed = false;

	/** 藏起来之前每个组件自己的 Hidden in Game，收回时逐个还回去 */
	TArray<FCSHeldCubeHiddenState> HeldCubeHiddenStates;

	// ---------- 属性 UI 旋转状态 ----------

	/** 转向动画的定时器；到位即清空 */
	FTimerHandle AbilityTurnTimerHandle;

	/** 本次转向已用时间（秒） */
	float AbilityTurnElapsed = 0.f;

	/** 本次转向的起 / 止角度（度，相对蓝图初始姿态） */
	float AbilityTurnStartYaw = 0.f;
	float AbilityTurnTargetYaw = 0.f;

	/** 逻辑上当前停在哪一面的角度偏移；转向途中再切，就从这里继续 */
	float AbilityVisualCurrentYaw = 0.f;

	/** 蓝图里摆好的初始相对旋转；转向是在它上面叠加"绕本地 Z"的旋转 */
	FRotator AbilityVisualBaseRotation = FRotator::ZeroRotator;

	/** 没手动指定时按 Tag / 名字自动找属性 UI 枢轴 */
	void ResolveAbilityVisualPivot();

	/** 没手动指定时按名字补 Gem 组件（FireGem / ThunderGem / NatureGem） */
	void ResolveAbilityGems();

	/** 没手动指定时按 Tag / 名字自动找发光网格体 */
	void ResolveAbilityGlowMesh();

	// ---------- 宝石特效状态 ----------

	/** 把还没指定的宝石特效组件补齐（去宝石子级里找 Niagara 组件） */
	void ResolveAbilityGemFXComps();

	/** 起播一次转向；bInstant 或时长为 0 时直接到位 */
	void StartAbilityTurn(float TargetYaw, bool bInstant);

	/** 定时器回调：推进一步 */
	void StepAbilityTurn();

	/** 把"角度偏移"写到枢轴上（绕枢轴本地 Z 轴叠加） */
	void CommitAbilityVisualYaw(float YawOffset);

	/** 与方块翻转同一条曲线（quintic），两处观感一致 */
	static float QuinticCurve(float U);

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

	/** 记下填充在蓝图里的满血变换。只记一次，避免缩短之后把缩短结果当成满血。 */
	void CacheHealthBarFillBase();
	void ApplyHealthBarColor(UStaticMeshComponent* BarComponent, const FLinearColor& Color) const;

	bool bHealthBarFillCached = false;
	FVector HealthBarFillBaseLocation = FVector::ZeroVector;
	FVector HealthBarFillBaseScale = FVector::OneVector;
	FQuat HealthBarFillBaseRotation = FQuat::Identity;
	/** 网格局部空间里，底面相对枢轴的 Z。默认立方体是 -50。 */
	float HealthBarFillMeshMinZ = -50.f;
};
