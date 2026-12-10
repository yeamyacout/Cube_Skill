// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Animation/AnimMontage.h"
#include "CS_PlayerController.generated.h"

struct FInputActionValue;
struct FKey;
class UInputAction;
class UInputMappingContext;
class UInputComponent;
class UEnhancedInputComponent;
class ACharacter;
class ACS_CubeProjectile;
class ACS_PlayerCharacter;
class UCS_CubeRotationComponent;
class UCS_AbilityCollectionComponent;
class ACS_EnemyCharacter;
class UCS_PauseMenuWidget;
class UCS_HelpWidget;
class UCS_VictoryWidget;
class UCS_AbilityTipWidget;
class UCS_CubeAbilityDataAsset;
class UUserWidget;
/**
 * 
 */
UCLASS()
class CUBE_SKILL_API ACS_PlayerController : public APlayerController
{
	GENERATED_BODY()

protected:
	virtual void SetupInputComponent() override;

	/**
	 * 每次夺舍时把输入模式复位成 GameOnly
	 *
	 * 主菜单用的是 FInputModeUIOnly，它会在 GameViewportClient 上留下
	 * bIgnoreInput = true。该标记只有 GameOnly / GameAndUI 会清掉，
	 * 而 GameViewportClient 挂在 GameInstance 上、不随 OpenLevel 重建，
	 * 所以从主菜单进关卡后如果不复位，所有按键都会在
	 * UGameViewportClient::InputKey 里被直接丢弃，表现为角色完全不动。
	 */
	virtual void OnPossess(APawn* InPawn) override;

	/** 注册"切出游戏自动暂停"的监听 */
	virtual void BeginPlay() override;

	/** 注销监听 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	
private:
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input")
	TArray<TObjectPtr<UInputMappingContext>> InputMappingContexts;

	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Move")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Move")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Move")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> PrimaryAction;

	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> FireCubeAction;
	
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> LightCubeAction;
	
	
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> NatchCubeAction;
	
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> BeginCubeAction;

	/** F 键：瞬移到雷电方块位置（仅雷电方块有效） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Ability")
	TObjectPtr<UInputAction> TeleportAction;
	
	/**
	 * 左键发射的方块类
	 *
	 * 默认用 C++ 的 ACS_CubeProjectile。
	 * 如果想在编辑器里实时调方块大小/爆炸力度等参数而不用重新编译，
	 * 就创建一个它的蓝图子类（右键 > Blueprint Class > 搜索 CubeProjectile），
	 * 然后在 BP_PlayerController 里把这个属性指向那个蓝图类。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile")
	TSubclassOf<ACS_CubeProjectile> ProjectileClass;

	// ---------- 方块类型切换 ----------

	/**
	 * 可切换的方块类列表，索引 0/1/2 分别对应数字键 1/2/3
	 *
	 * 留空则一直使用 ProjectileClass。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile|Switch")
	TArray<TSubclassOf<ACS_CubeProjectile>> SwitchableProjectiles;

	/**
	 * 初始方块类（默认白色方块）
	 *
	 * 按 T 键在「初始方块」和「上次选中的特殊方块」之间切换。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile|Switch")
	TSubclassOf<ACS_CubeProjectile> DefaultProjectileClass;

	/** 当前选中的方块索引（-1 = 初始方块）；仅在没挂能力组件时使用 */
	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile|Switch")
	int32 CurrentProjectileIndex = -1;

	/** 上一次选中的特殊方块索引（按 T 回切用）；仅在没挂能力组件时使用 */
	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile|Switch")
	int32 LastSpecialProjectileIndex = 0;

	/** 当前是否处于初始方块状态；仅在没挂能力组件时使用 */
	UPROPERTY(VisibleAnywhere, Category = "CS|Projectile|Switch")
	bool bUsingDefaultProjectile = true;

public:
	/**
	 * 死亡布娃娃期间停掉视角输入
	 *
	 * 鼠标仍会改 ControlRotation，角色又开着 bUseControllerRotationYaw，
	 * FaceRotation 会每帧去拧胶囊。胶囊一带滚转，相机会把补偿写进相对旋转，
	 * 复活后身体摆正了，镜头却还歪着。
	 */
	void SuppressLookForDeath();

	/**
	 * 复活后把视角摆正
	 *
	 * 只保留水平朝向。俯仰和滚转都清掉，相机相对旋转也归零，
	 * 否则死亡时摆镜头留下的滚转会一直跟着。
	 */
	void RestoreViewAfterRespawn(float Yaw);

	/**
	 * 切换到指定索引的方块
	 *
	 * 身上挂了 UCS_AbilityCollectionComponent 时以组件为准：
	 * 该槽未解锁会被忽略（越界同理）；没挂组件才退回旧的 SwitchableProjectiles 数组。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Projectile|Switch")
	void SelectProjectileType(int32 Index);

	/** 当前方块索引（-1 表示初始方块）；有组件时读组件的选中槽 */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile|Switch")
	int32 GetCurrentProjectileIndex() const;

	/** 当前是否使用初始方块；有组件时 = 组件没有选中任何属性槽 */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile|Switch")
	bool IsUsingDefaultProjectile() const;

	/** 取得角色身上的能力集合组件（未挂时返回空，按键退回旧数组逻辑） */
	UFUNCTION(BlueprintPure, Category = "CS|Ability")
	UCS_AbilityCollectionComponent* GetAbilityCollection() const;

	// ---------- 调试键（G/H/J/B/L/U/I/O/P，仅用于开发验证） ----------

	/**
	 * 调试：解锁指定槽位
	 *
	 * 资产来源：先找能力组件 StartingAbilities 里同槽的那一项，
	 * 找不到再扫描内存里已加载的同槽能力资产。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Debug")
	void DebugUnlockAbilitySlot(int32 SlotIndex);

	/** 调试：三个槽全部解锁 */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Debug")
	void DebugUnlockAllAbilities();

	/** 调试：三格全部锁回、选中回到基础白方块（Gem 全部隐藏） */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Debug")
	void DebugResetAbilities();

	/** 调试：直接把属性 UI 转到某槽，不看解锁状态（单独验证旋转动画） */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Debug")
	void DebugPreviewAbilitySlot(int32 SlotIndex);

	/** 调试：把解锁 / 选中状态打到屏幕和 Output Log */
	UFUNCTION(BlueprintCallable, Category = "CS|Ability|Debug")
	void DebugPrintAbilityState();

	/**
	 * 读取已解锁的可切换方块列表
	 *
	 * 给读档点用：复活时要把玩家当时拥有的方块恢复回去。
	 * 不暴露可写引用，避免外部直接改这个数组绕过正常的解锁流程。
	 */
	const TArray<TSubclassOf<ACS_CubeProjectile>>& GetSwitchableProjectiles() const
	{
		return SwitchableProjectiles;
	}

private:
	/** 调试键回调：按 Key 分发（字母调试键共用这一个函数） */
	void HandleAbilityDebugKey(FKey Key);

	/** 注册调试键；F 键不在 IMC 里，走原生键绑定 */
	void BindAbilityDebugKeys(UInputComponent* InInputComponent);

	/** 数字键 1/2/3 切换方块 */
	void SelectType1();
	void SelectType2();
	void SelectType3();

	/** T 键：在初始方块与上次特殊方块之间切换 */
	void ToggleDefaultProjectile();

	/** F 键：瞬移到雷电方块位置 */
	void Teleport();

	/** 取得当前应使用的方块类 */
	TSubclassOf<ACS_CubeProjectile> GetActiveProjectileClass() const;

	/**
	 * 调试：立即杀死玩家
	 *
	 * 开发期用来验证复活流程（读档点 -> 死亡 -> 黑屏 -> 复活）。
	 * 绑定在 K 键上；正式发布时应移除或只在非 Shipping 下生效。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Debug")
	void DebugKillPlayer();

/** 方块生成点距相机的距离（cm），需让方块脱离玩家身体 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile", meta = (ClampMin = "50.0"))
	float SpawnForwardOffset = 200.f;

/** 探测时额外延伸的距离（cm） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile", meta = (ClampMin = "0.0"))
	float SpawnWallClearance = 110.f;

/** 生成点距相机的最小距离（cm） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile", meta = (ClampMin = "10.0"))
	float SpawnMinDistance = 80.f;

/** 生成点与障碍之间必须保留的间隙（cm），需大于方块碰撞球半径 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile", meta = (ClampMin = "0.0", Units = "cm"))
	float SpawnObstacleGap = 170.f;

/** 近距离敌人的判定距离（cm），命中时绕过物理碰撞直接生效 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Projectile", meta = (ClampMin = "0.0", Units = "cm"))
	float CloseRangeEnemyDistance = 300.f;

	/**
	 * 当前在场的方块（同一时间只允许存在一个）
	 *
	 * 用途：左键发射前检查是否已有方块在场。
	 * 用 TWeakObjectPtr 而不是裸指针，因为方块被回收时会自行销毁，
	 * 弱引用能自动感知"对象没了"，不会野指针崩溃。
	 */
	TWeakObjectPtr<ACS_CubeProjectile> ActiveProjectile;

	// ============================================================
	//  攻击动画相关
	// ============================================================

	/**
	 * 攻击蒙太奇
	 *
	 * 播放后，动画里的 UCS_AttackNotify 会在"投掷帧"通知控制器生成方块。
	 * 留空则左键不播动画，直接生成方块（保留旧的即时投掷行为）。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Attack")
	TObjectPtr<UAnimMontage> AttackMontage;

	/** 是否正在播放攻击动画（用于阻止动画播完前重复触发） */
	bool bIsAttacking = false;

	/**
	 * 本次攻击是否已经生成过方块
	 * 防止动画循环播放或 Notify 重复触发导致一次攻击扔出多个
	 */
	bool bHasThrownThisAttack = false;

	/** 蒙太奇播放结束的回调（放在成员里，避免回调期间被 GC） */
	FOnMontageEnded AttackMontageEndedDelegate;

	/** 蒙太奇被中断时的处理 */
	void HandleAttackMontageEnded(UAnimMontage* Montage, bool bInterrupted);

public:
	/** 当前是否已经有方块在场（有则不允许再次发射） */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	bool HasActiveProjectile() const;

	/** 获取当前在场的方块（可能为空） */
	UFUNCTION(BlueprintPure, Category = "CS|Projectile")
	ACS_CubeProjectile* GetActiveProjectile() const;

	/** 当前是否正在播放攻击动画 */
	UFUNCTION(BlueprintPure, Category = "CS|Attack")
	bool IsAttacking() const { return bIsAttacking; }

	/**
	 * 攻击动画播到"投掷帧"时由 UCS_AttackNotify 调用
	 *
	 * 这是真正生成方块的地方。左键只负责播动画，
	 * 方块由动画进度驱动生成，保证投掷动作与方块飞出对齐。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Attack")
	void OnAttackThrowNotify();

private:
	/** 真正生成并发射方块（相机前方） */
	void SpawnProjectile();

	/** 飞行方块销毁时把手上的展示方块重新显示出来 */
	UFUNCTION()
	void HandleActiveProjectileDestroyed(AActor* DestroyedActor);

	/** 丢出成功后藏起手上的展示网格，并锁住 E/Q */
	void SuppressHeldCubeVisual();

	/** 飞行方块没了（飞回、超时、关卡结束）时恢复手上的展示网格 */
	void RestoreHeldCubeVisual();

	/** 被藏起展示网格的那个角色；复活换成新 Pawn 时不能把显示写到别人身上 */
	TWeakObjectPtr<ACS_PlayerCharacter> HeldCubeVisualOwner;

	/**
	 * 贴脸发射时要直接命中的敌人
	 *
	 * 发射前射线探测到前方很近处有敌人时记录下来，
	 * 方块生成后立即调用 HitEnemyImmediately 对它生效，
	 * 绕过物理碰撞（方块无法避免地与敌人重叠，碰撞检测不到）。
	 */
	TWeakObjectPtr<ACS_EnemyCharacter> PendingNearbyEnemy;

	void Jump();
	void Stopjump();
	void Move(const FInputActionValue &Value);
	void Look(const FInputActionValue &Value);
	void Primary();
	
	

public:
	// ============================================================
	//  方块翻转（E = 右翻，Q = 前翻）
	// ============================================================

	/** E：方块向右翻 90°；蓝图里可覆盖默认 IA */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Cube")
	TObjectPtr<UInputAction> FlipRightAction;

	/** Q：方块向前翻 90°；蓝图里可覆盖默认 IA */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Input|Cube")
	TObjectPtr<UInputAction> FlipForwardAction;

	UFUNCTION(BlueprintCallable, Category = "CS|Cube")
	void FlipRight();

	UFUNCTION(BlueprintCallable, Category = "CS|Cube")
	void FlipForward();

	/** 取得角色身上的方块翻转组件（未挂时返回空，按键被忽略） */
	UFUNCTION(BlueprintPure, Category = "CS|Cube")
	UCS_CubeRotationComponent* GetCubeRotation() const;

	// ============================================================
	//  暂停界面
	// ============================================================

	/** ESC：打开 / 关闭暂停界面 */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void TogglePauseMenu();

	/** 打开暂停界面并暂停世界（已打开则忽略） */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void OpenPauseMenu();

	/** 关闭暂停界面并恢复游戏 */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void ClosePauseMenu();

	/** 「继续游戏」按钮：关闭暂停界面 */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void RequestResume();

	/**
	 * 「回到主界面」按钮
	 *
	 * 顺序很重要：必须先解除暂停再切地图。
	 * 暂停时 UWorld::Tick 走的是 LEVELTICK_PauseTick 分支，世界计时器停摆，
	 * 而加载界面是靠 World->GetTimerManager() 轮询进度的——
	 * 先切地图的话会永远停在加载界面。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Pause")
	void RequestReturnToMainMenu();

	/** 暂停界面是否正开着 */
	UFUNCTION(BlueprintPure, Category = "CS|Pause")
	bool IsPauseMenuOpen() const;

	// ============================================================
	//  帮助界面（P）
	// ============================================================

	/** P：打开 / 关闭帮助界面（打开时世界暂停） */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void ToggleHelpUI();

	/** 打开帮助界面并暂停世界（已打开、暂停菜单开着或正在加载关卡时忽略） */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void OpenHelpUI();

	/** 关闭帮助界面并恢复游戏 */
	UFUNCTION(BlueprintCallable, Category = "CS|Help")
	void CloseHelpUI();

	/** 帮助界面是否正开着 */
	UFUNCTION(BlueprintPure, Category = "CS|Help")
	bool IsHelpUIOpen() const;

	// ============================================================
	//  胜利界面（通关）
	// ============================================================

	/**
	 * 打开胜利界面并暂停世界
	 *
	 * @param InMessage 正文；传空则用控件的默认文案
	 * @return 是否成功打开（暂停菜单/帮助界面开着时会先收掉它们；正在加载时不弹）
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|Victory")
	bool ShowVictoryUI(const FText& InMessage);

	/** 关闭胜利界面并恢复游戏 */
	UFUNCTION(BlueprintCallable, Category = "CS|Victory")
	void HideVictoryUI();

	/** 胜利界面是否正开着 */
	UFUNCTION(BlueprintPure, Category = "CS|Victory")
	bool IsVictoryUIOpen() const;

	/**
	 * 弹出能力说明界面（拾取能力时调）
	 *
	 * 不暂停游戏：拾取是战斗中的常见事件，暂停会打断节奏。
	 * 已经有旧的说明界面时会先关掉再弹新的，避免叠在一起。
	 *
	 * @param InAbility 要展示的能力；为空则什么都不做
	 * @return 是否成功弹出
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	bool ShowAbilityTip(UCS_CubeAbilityDataAsset* InAbility);

	/** 关掉能力说明界面 */
	UFUNCTION(BlueprintCallable, Category = "CS|AbilityTip")
	void HideAbilityTip();

	/** 能力说明界面是否正开着 */
	UFUNCTION(BlueprintPure, Category = "CS|AbilityTip")
	bool IsAbilityTipOpen() const;

	// ============================================================
	//  模态提示（剧情提示 / 能力说明共用）
	// ============================================================

	/**
	 * 把提示界面变成模态：暂停世界 + 显示鼠标 + GameAndUI + 键盘焦点
	 *
	 * 为什么放在控制器统一做：
	 *   暂停状态只能有一份。控件自己 SetGamePaused 的话，一旦界面被外部移除
	 *   （触发盒清理、切关），世界就会永远停着，玩家只能强退。
	 *
	 * @return false = 已经有别的菜单/模态界面开着，调用方应该直接关掉自己
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|UI")
	bool PushModalUI(UUserWidget* Widget);

	/**
	 * 关闭模态
	 *
	 * 只恢复"自己暂停的那一次"：如果进来时世界已经被别的界面暂停，
	 * 这里不会把世界放开（否则那套界面会先失去暂停，鼠标还留在屏幕上）。
	 * 界面本身由调用方 RemoveFromParent。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|UI")
	void PopModalUI(UUserWidget* Widget);

	/** 是否有模态提示开着 */
	UFUNCTION(BlueprintPure, Category = "CS|UI")
	bool IsModalUIOpen() const;

	/**
	 * 记录"刚刚关掉了一个提示"
	 *
	 * P 是统一的关闭键。提示控件自己处理 P 时 Slate 先收到，
	 * 控制器的 Enhanced Input 很可能紧接着又收到同一个 P；
	 * 不记时间戳的话，就会出现"提示刚关掉，帮助面板立刻弹出来"。
	 * 两个提示控件关闭时都会调这里。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|UI")
	void NotifyTipClosed();

protected:
	/** 暂停界面控件类（填 WBP_PauseMenu 生成的类） */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Pause")
	TSubclassOf<UCS_PauseMenuWidget> PauseMenuWidgetClass;

	/**
	 * 血量 UI 控件类（填 Widget_BP 生成的类，或 WBP_HealthBar）
	 *
	 * 留空则不显示血量条。
	 * 控件在 BeginPlay 时创建并挂到视口，之后由控件自己订阅
	 * HealthComponent 的百分比变化，不需要每帧刷新。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|HUD")
	TSubclassOf<class UUserWidget> HealthWidgetClass;

	/** 已创建的血量界面实例 */
	UPROPERTY()
	TObjectPtr<class UUserWidget> HealthWidget;

	/** 主界面关卡名 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Pause")
	FString MainMenuLevelName = TEXT("L_MainMenu");

	/** 失去焦点时是否自动暂停 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Pause")
	bool bPauseOnFocusLost = true;

	/** ESC 对应的输入动作；留空则按约定路径加载，再失败就退回原生键绑定 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Pause|Input")
	TObjectPtr<UInputAction> PauseAction;

	/** P 对应的输入动作（IA_Help）；留空则按约定路径 /Game/Player/Input/IA_Help 加载 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Help|Input")
	TObjectPtr<UInputAction> HelpAction;

	/** 暂停界面实例（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UCS_PauseMenuWidget> PauseMenuWidget;

	/**
	 * 帮助界面控件类
	 *
	 * 留空就用纯 C++ 的 UCS_HelpWidget：零配置可用，不依赖 Content 里的 WBP。
	 * 想换皮肤时在蓝图里建 WBP 子类再填到这里。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Help")
	TSubclassOf<UCS_HelpWidget> HelpWidgetClass;

	/** 帮助界面实例（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UCS_HelpWidget> HelpWidget;

	/**
	 * 胜利界面控件类
	 *
	 * 留空就用纯 C++ 的 UCS_VictoryWidget：零配置可用，不依赖 Content 里的 WBP。
	 * 想换皮肤时在蓝图里建 WBP 子类再填到这里。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|Victory")
	TSubclassOf<UCS_VictoryWidget> VictoryWidgetClass;

	/** 胜利界面实例（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UCS_VictoryWidget> VictoryWidget;

	/**
	 * 能力说明界面控件类（填 WBP_AbilityTip 生成的类）
	 *
	 * 留空则不弹说明界面。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "CS|AbilityTip")
	TSubclassOf<UCS_AbilityTipWidget> AbilityTipWidgetClass;

	/** 能力说明界面实例（持有引用，防止被 GC） */
	UPROPERTY()
	TObjectPtr<UCS_AbilityTipWidget> AbilityTipWidget;

	/** 当前模态提示控件（剧情/能力说明共用，保证同时只有一个） */
	UPROPERTY()
	TObjectPtr<UUserWidget> ModalWidget;

	/** 这次模态有没有真的替世界按暂停：已经暂停时不重复暂停，也不负责恢复 */
	bool bModalPausedWorld = false;

	/** 最近一次提示关闭的真时间（秒）：拦住同一个 P 的第二次响应 */
	double LastTipCloseTime = -100.0;

private:
	/** 死亡期间是否已经压住了视角输入。SetIgnoreLookInput 是计数，必须成对解开。 */
	bool bLookSuppressedForDeath = false;

	/** 布娃娃前角色是否跟着控制器转向。复活时还给同一个角色。 */
	bool bSavedUseControllerYaw = false;

	TWeakObjectPtr<ACharacter> SavedYawCharacter;

	/** ESC 回调（Enhanced Input 与原生键绑定共用同一个签名） */
	void HandlePauseAction();

	/**
	 * Tab 键回调：关掉能力说明界面
	 *
	 * 绑在控制器上而不是控件上，避免抢焦点导致角色无法移动。
	 * 说明界面没开时什么都不做。
	 */
	void HandleAbilityTipCloseKey();

	/** 应用内激活状态变化：切出游戏时自动暂停 */
	void HandleAppActivationChanged(const bool bIsActive);

	/** 切换暂停界面所需的输入模式与鼠标光标 */
	void ApplyPauseInputMode(bool bMenuOpen);

	/**
	 * 菜单类界面（暂停 / 帮助）共用的输入模式与鼠标光标
	 *
	 * 两套界面都要"GUI 优先、鼠标可见、世界已暂停"，只有焦点控件不同，
	 * 所以抽成一个函数：改一处两边都生效，不会出现一边能点一边点不动。
	 */
	void ApplyMenuInputMode(bool bOpen, UUserWidget* FocusWidget);

	/** P 键回调（Enhanced Input 的 Started 事件） */
	void HandleHelpAction();

	/**
	 * 注册 P 键
	 *
	 * 和 ESC 一样走 Enhanced Input：键位在 IMC_Move 里配置，
	 * 改键不用重编译。IA_Help 必须勾选 bTriggerWhenPaused，
	 * 否则打开帮助（世界已暂停）后按 P 会被引擎直接丢弃。
	 */
	void SetupHelpInput(UEnhancedInputComponent* EnhancedInputComponent);

	/** 关卡开始时消费 GameInstance 的"自动弹帮助"请求 */
	void OpenPendingHelpUI();

	/** 注册 ESC 绑定（优先 Enhanced Input，缺失时退回原生键） */
	void SetupPauseInput(UEnhancedInputComponent* EnhancedInputComponent);
};


