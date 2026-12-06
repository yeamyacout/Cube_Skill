#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "CS_ScreenEffectComponent.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/**
 * 一种元素受击效果的完整定义
 *
 * 一个 Tag 一条：视觉资产、时长、摆放全在这里。
 * 想接雷电、中毒、冰冻，在组件的 Effects 数组里加一条即可，C++ 不用改。
 */
USTRUCT(BlueprintType)
struct FCS_ScreenEffectDef
{
	GENERATED_BODY()

	/** 效果标识，元素源通知过来的 Tag 对上才生效 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FGameplayTag EffectTag;

	/**
	 * 挂在相机镜头前的 Niagara 特效。
	 *
	 * 注意：资产里的每个发射器都要开 Local Space，否则相机一移动粒子会被落在原地。
	 * 留空则该元素只记录状态、不显示画面。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	TObjectPtr<UNiagaraSystem> FXSystem;

	/** 相对相机的位置偏移（cm）。X 朝镜头正前方，Y 向右，Z 向上 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FVector Offset = FVector(60.f, 0.f, -25.f);

	/** 相对相机的旋转。想让特效从画面底部往上窜就给负 Pitch */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FRotator Rotation = FRotator::ZeroRotator;

	/** 整体缩放。挡多少视野基本靠它和偏移调 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FVector Scale = FVector(1.f);

	/**
	 * 特效时长（秒）：最后一次被命中之后，继续喷发多久。
	 *
	 * 到点不再产生新粒子，Niagara 会把已经喷出来的烧完再自然消失，
	 * 所以肉眼看到的拖尾会比这个值稍长一点。
	 * 一直站在持续区域里（SetSustained true）时不受它限制，会一直喷。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect",
		meta = (ClampMin = "0.0", Units = "s"))
	float Duration = 1.5f;

	/**
	 * 强度参数名（float，0~1）。资产里没有这个参数时写入会被静默忽略。
	 * 留空则只做「激活 / 停止」。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CS|ScreenEffect")
	FName IntensityParam = TEXT("User.Intensity");
};

/**
 * UCS_ScreenEffectComponent - 玩家身上的元素受击效果驱动
 *
 * 两种触发方式：
 *   · SetSustained(Tag, true/false) —— 火墙这类「站进去持续烧」的，进出各调一次；
 *   · AddExposure(Tag)             —— 喷火、火球、雷电这类「命中一下」的，每次命中刷新时长。
 *
 * 画面表现：按 Effects 表，每个元素各自在相机镜头前挂一个 Niagara 特效。
 * 命中后保持喷发该元素的 Duration 秒，到点 Deactivate，已有粒子自己散掉。
 * 多种元素同时命中时各自显示，互不覆盖。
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
	 * 命中一次：把该元素的持续时长刷新满。
	 *
	 * @param DurationOverride 负数表示用 Effects 表里这一条的 Duration
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void AddExposure(FGameplayTag EffectTag, float DurationOverride = -1.f);

	/**
	 * 持续状态：true = 正在里面（一直喷发）；false = 离开（开始算时长）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void SetSustained(FGameplayTag EffectTag, bool bInside);

	/** 立刻清掉所有效果（复活、传送、过场用） */
	UFUNCTION(BlueprintCallable, Category = "CS|ScreenEffect")
	void ClearAllEffects();

	/**
	 * 静态便捷入口：省掉调用方 Cast + FindComponentByClass
	 *
	 * 元素源本来就只认识 ACS_PlayerCharacter*，用这两个函数各一行就能接上。
	 * 目标身上没有本组件时静默返回，可以放心传任意 Actor。
	 */
	static void AddExposureTo(AActor* Target, FGameplayTag EffectTag, float DurationOverride = -1.f);
	static void SetSustainedOn(AActor* Target, FGameplayTag EffectTag, bool bInside);

	/** 效果定义表。每种元素一条：Tag + 特效资产 + 时长 + 摆放 */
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

		/** SustainedCount > 0 的缓存，方便 Tick 快速判断 */
		bool bSustained = false;

		/** 当前是否处在激活状态，避免每帧重复 Activate/Deactivate */
		bool bFXActive = false;

		/**
		 * 有几个持续源正压在这个元素上。
		 *
		 * 用计数而不是布尔：毒气区是会重叠的（两发毒气弹落在一起很常见），
		 * 玩家退出其中一个时不该立刻熄灭——只有全部退完才算真的离开。
		 */
		int32 SustainedCount = 0;
	};

	/** 按 Tag 查定义 */
	const FCS_ScreenEffectDef* FindDef(const FGameplayTag& EffectTag) const;

	/**
	 * 确保该元素的 Niagara 组件已创建并挂在相机上。
	 * 相机会在开局就位，所以 BeginPlay 里提前建好，第一次命中不卡顿。
	 */
	UNiagaraComponent* EnsureCameraFX(const FCS_ScreenEffectDef& Def);

	/** 把挂载树的组件重新拉回相机（父组件被销毁时自愈） */
	void ReattachCameraFX(UNiagaraComponent* Comp, const FCS_ScreenEffectDef& Def);

	/** 开 / 关某个元素的特效，只在状态真的变化时动 Niagara */
	void SetCameraFXActive(const FCS_ScreenEffectDef& Def, FCSActiveScreenEffect& State, bool bActive);

	/** 没有活跃效果时关掉 Tick，省性能 */
	void RefreshTickState();

	TMap<FGameplayTag, FCSActiveScreenEffect> ActiveEffects;

	/** 每个元素一个 Niagara 组件，运行时按需创建 */
	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<UNiagaraComponent>> CameraFXComps;
};
