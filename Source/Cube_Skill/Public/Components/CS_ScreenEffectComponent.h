#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "CS_ScreenEffectComponent.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/**
 * 一种元素受击效果的定义
 *
 * 现在只需要 Tag：视觉统一走相机前的 Niagara，Tag 决定这个元素要不要有反应。
 * 想接雷电、中毒，在组件的 Effects 数组里加一条对应 Tag 即可，C++ 不用改。
 */
USTRUCT(BlueprintType)
struct FCS_ScreenEffectDef
{
	GENERATED_BODY()

	/** 效果标识，火焰源通知过来的 Tag 对上才生效 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FGameplayTag EffectTag;
};

/**
 * UCS_ScreenEffectComponent - 玩家身上的元素受击效果驱动
 *
 * 两种触发方式：
 *   · SetSustained(Tag, true/false) —— 火墙这类「站进去持续烧」的，进出各调一次；
 *   · AddExposure(Tag)             —— 喷火、火球这类「命中一下」的，每次命中刷新时长。
 *
 * 画面表现：在相机镜头前挂一个 Niagara 特效（CameraFXSystem），
 * 命中后保持喷发 CameraFXDuration 秒，到点 Deactivate，已有粒子自己烧完散掉。
 *
 * 内部只做计时。没有活跃效果时自动关 Tick，静止时零开销。
 */
UCLASS(ClassGroup = (CS), meta = (BlueprintSpawnableComponent), DisplayName = "CS 屏幕元素效果")
class CUBE_SKILL_API UCS_ScreenEffectComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCS_ScreenEffectComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * 命中一次：把持续时长刷新满。
	 *
	 * @param DurationOverride 负数表示用 CameraFXDuration
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void AddExposure(FGameplayTag EffectTag, float DurationOverride = -1.f);

	/**
	 * 持续状态：true = 正在火里（一直喷发）；false = 离开（开始算时长）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void SetSustained(FGameplayTag EffectTag, bool bInside);

	/** 立刻清掉所有效果（复活、传送、过场用） */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void ClearAllEffects();

	/**
	 * 静态便捷入口：省掉调用方 Cast + FindComponentByClass
	 *
	 * 火焰源本来就只认识 ACS_PlayerCharacter*，用这两个函数各一行就能接上。
	 */
	static void AddExposureTo(AActor* Target, FGameplayTag EffectTag, float DurationOverride = -1.f);
	static void SetSustainedOn(AActor* Target, FGameplayTag EffectTag, bool bInside);

	// ---------------- 相机前 Niagara 特效 ----------------

	/**
	 * 挂在相机镜头前的 Niagara 特效。
	 *
	 * 注意：资产里的每个发射器都要开 Local Space，否则相机一移动粒子会被落在原地。
	 * 另外偏移 X 别小于相机近裁剪面（默认 10cm），太近会被裁掉。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX")
	TObjectPtr<UNiagaraSystem> CameraFXSystem;

	/** 相对相机的位置偏移（cm）。X 朝镜头正前方，Y 向右，Z 向上。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX")
	FVector CameraFXOffset = FVector(60.f, 0.f, -25.f);

	/** 相对相机的旋转。想让火从画面底部往上窜就给负 Pitch。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX")
	FRotator CameraFXRotation = FRotator::ZeroRotator;

	/**
	 * 整体缩放。挡多少视野基本靠它和上面的偏移调，
	 * 这里不做遮挡判定，缩放拉大就是铺满屏。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX")
	FVector CameraFXScale = FVector(1.f);

	/**
	 * 特效时长（秒）：最后一次被烧到之后，继续喷发多久。
	 *
	 * 到点不再产生新粒子，Niagara 会把已经喷出来的烧完再自然消失，
	 * 所以肉眼看到的拖尾会比这个值稍长一点。
	 * 一直站在火里（SetSustained true）时不受它限制，会一直喷。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX",
		meta = (ClampMin = "0.0", Units = "s"))
	float CameraFXDuration = 1.5f;

	/**
	 * 强度参数名（float，0~1）。资产里没有这个参数时写入会被静默忽略。
	 * 留空则只做「激活 / 停止」。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect|CameraFX")
	FName CameraFXIntensityParam = TEXT("User.Intensity");

	/** 效果定义表。想加新的元素效果就加一条 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	TArray<FCS_ScreenEffectDef> Effects;

	/** 打开后在 Output Log 里打印触发与结束过程 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|ScreenEffect|Debug")
	bool bLogDebug = false;

private:
	/** 一个运行时效果状态 */
	struct FCSActiveScreenEffect
	{
		/** 剩余喷发时长（秒），只在不持续时倒数 */
		float Remaining = 0.f;
		bool bSustained = false;
	};

	/** 这个 Tag 在 Effects 里配过没有 */
	bool HasDef(const FGameplayTag& EffectTag) const;

	/** 懒创建相机前的 Niagara 组件；相机没就绪就下次再试 */
	void EnsureCameraFX();

	/** 开 / 关特效，只在状态真的变化时动 Niagara */
	void SetCameraFXActive(bool bActive);

	/** 没有活跃效果时关掉 Tick，省性能 */
	void RefreshTickState();

	TMap<FGameplayTag, FCSActiveScreenEffect> ActiveEffects;

	/** 相机前的 Niagara 组件，运行时创建 */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> CameraFXComp;

	/** 上一帧是否处于激活状态，避免每帧重复 Activate/Deactivate */
	bool bCameraFXActive = false;
};
