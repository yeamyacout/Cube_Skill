// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/CS_GameInstance.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Misc/PackagePath.h"
#include "MoviePlayer.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Misc/ConfigCacheIni.h"
#include "UI/CS_LoadingScreenWidget.h"

#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Colors/SColorBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSLoadingFlow, Log, All);

namespace
{
	/** 预加载依赖包的上限，防止某个资产把整个项目都拖进来 */
	constexpr int32 MaxPreloadPackages = 4000;

	/** 加载超时（秒）：超过这个时间无论进度如何都强制切关，绝不把玩家卡在加载界面 */
	constexpr double LoadingTimeoutSeconds = 30.0;

	/** 进度轮询间隔（秒） */
	constexpr float LoadingPollInterval = 0.05f;
}


UCS_GameInstance::UCS_GameInstance()
{
	// 关卡显示名的默认值：GameInstance 是纯 C++ 类，没有地方在编辑器里配，
	// 所以内置一份，用户在 BP_GameInstance 里加同名 key 就能覆盖。
	LevelDisplayNames.Add(TEXT("L_CursedPlateau3"), NSLOCTEXT("CSLevel", "L_CursedPlateau3", "诅咒高原"));
	LevelDisplayNames.Add(TEXT("L_DwarvenThrone1"), NSLOCTEXT("CSLevel", "L_DwarvenThrone1", "雷霆王座"));
	LevelDisplayNames.Add(TEXT("L_DarkCastle2"), NSLOCTEXT("CSLevel", "L_DarkCastle2", "猩红炼狱"));
	LevelDisplayNames.Add(TEXT("L_MainMenu"), NSLOCTEXT("CSLevel", "L_MainMenu", "主菜单"));
	LevelDisplayNames.Add(TEXT("TestMap"), NSLOCTEXT("CSLevel", "TestMap", "最终试炼"));

	// 加载界面控件原先只按字符串路径在 BeginLoadingScreen 里 LoadClass，
	// 这条路径对 cooker 不可见 → WBP_LoadingScreen 不进包 → 打包版永远没有加载界面。
	// 在 CDO 上显式引用一次，cook 就能把它（及其依赖）带进包。
	static ConstructorHelpers::FClassFinder<UCS_LoadingScreenWidget> LoadingScreenFinder(
		TEXT("/Game/UI/Loading/WBP_LoadingScreen"));
	if (LoadingScreenFinder.Succeeded())
	{
		LoadingScreenWidgetClass = LoadingScreenFinder.Class;
	}
}


void UCS_GameInstance::Init()
{
	Super::Init();

	// MoviePlayer 的关闭时机引擎不保证，自己兜一层：
	// 新地图加载完就强制收掉黑屏，避免打包后卡在纯黑画面。
	FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UCS_GameInstance::HandlePostLoadMap);
}


void UCS_GameInstance::Shutdown()
{
	// 全局委托不解绑的话，GameInstance 销毁后引擎还会往 this 上调，
	// 属于典型的"退出游戏时偶发崩溃"来源。
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);

	Super::Shutdown();
}


void UCS_GameInstance::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (IGameMoviePlayer* MoviePlayer = GetMoviePlayer())
	{
		if (MoviePlayer->IsInitialized() && MoviePlayer->IsMovieCurrentlyPlaying())
		{
			MoviePlayer->StopMovie();
		}
	}
}


void UCS_GameInstance::SavePlayerState(const FCSSavedPlayerState& InState)
{
	SavedPlayerState = InState;

	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 已保存玩家状态：血量 %.1f / %.1f，方块 %d 个"),
		SavedPlayerState.Health, SavedPlayerState.MaxHealth, SavedPlayerState.UnlockedCubeClasses.Num());
}


void UCS_GameInstance::ClearPlayerState()
{
	SavedPlayerState = FCSSavedPlayerState();

	// 能力进度也是"玩家进度"的一部分：回到主界面 / 开新游戏时必须一起清。
	// 切关卡不清这里——那正是要保留的东西，所以只能在这个"放弃进度"的入口清。
	SavedAbilityState = FCSSavedAbilityState();

	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 已清空玩家状态（含能力进度）"));
}

void UCS_GameInstance::ClearCheckpoint()
{
	CheckpointData = FCSCheckpointData();
	UE_LOG(LogTemp, Log, TEXT("[关卡流程] 已清空读档点"));
}


void UCS_GameInstance::SaveAbilityState(const FCSSavedAbilityState& InState)
{
	SavedAbilityState = InState;

	// 只统计有解锁记录的格子：临时资产切关后指针会被 GC 置空，
	// 但 AbilityNumber 还在，所以不能靠"指针非空"来数。
	int32 UnlockedCount = 0;
	for (const FCSSavedAbilitySlot& Slot : SavedAbilityState.Slots)
	{
		if (Slot.IsUnlocked())
		{
			++UnlockedCount;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[能力进度] 已记录：解锁 %d 格，选中槽位 %d"),
		UnlockedCount, SavedAbilityState.SelectedSlotIndex);
}


void UCS_GameInstance::ClearAbilityState()
{
	if (!HasAbilityState())
	{
		return;
	}

	SavedAbilityState = FCSSavedAbilityState();
	UE_LOG(LogTemp, Log, TEXT("[能力进度] 已清空（下一关从三格全锁开始）"));
}


void UCS_GameInstance::MarkEnemyKilled(TSubclassOf<AActor> EnemyClass)
{
	if (!EnemyClass)
	{
		return;
	}

	// 显式声明为 BOSS 的类无条件记录。
	// 运行时生成的敌人不在关卡初始快照里，会被下面的"独一份"规则挡掉，
	// 所以必须先看这份声明（传送阵/空气墙在 BeginPlay 里登记）。
	const bool bDeclaredBoss = IsDeclaredBossClass(EnemyClass);

	// 只有"独一份"的类才算 BOSS：小怪死了要重刷，不能记成永久击杀。
	// 关卡初始信息还没采集到的时候不判断（放过），等采集后自然能区分。
	if (!bDeclaredBoss && LevelEnemyClassCounts.Num() > 0)
	{
		const int32* Count = LevelEnemyClassCounts.Find(EnemyClass);
		if (!Count || *Count > 1)
		{
			return;   // 多个同类 = 小怪，不记录
		}
	}

	// 已经记过就不重复记：死亡路径可能被走到多次，
	// 反复打印日志既没用也会刷屏。
	if (KilledEnemyClasses.Contains(EnemyClass))
	{
		return;
	}

	KilledEnemyClasses.Add(EnemyClass);
	UE_LOG(LogTemp, Log, TEXT("[击杀记录] %s 已被永久击杀，之后不再复活"), *EnemyClass->GetName());
}


bool UCS_GameInstance::IsEnemyKilled(TSubclassOf<AActor> EnemyClass) const
{
	return EnemyClass && KilledEnemyClasses.Contains(EnemyClass);
}


void UCS_GameInstance::ClearKilledEnemies()
{
	KilledEnemyClasses.Reset();
	UE_LOG(LogTemp, Log, TEXT("[击杀记录] 已清空"));
}


void UCS_GameInstance::RegisterBossClass(TSubclassOf<AActor> EnemyClass)
{
	if (!EnemyClass)
	{
		return;
	}

	// 幂等：多个传送阵/空气墙可能声明同一个类，重复登记没有意义
	if (DeclaredBossClasses.Contains(EnemyClass))
	{
		return;
	}

	DeclaredBossClasses.Add(EnemyClass);
	UE_LOG(LogTemp, Log, TEXT("[BOSS 类] 已登记 %s：击杀会被记录（不受独一份规则约束）"),
		*EnemyClass->GetName());
}


bool UCS_GameInstance::IsDeclaredBossClass(TSubclassOf<AActor> EnemyClass) const
{
	return EnemyClass && DeclaredBossClasses.Contains(EnemyClass);
}


void UCS_GameInstance::ClearDeclaredBossClasses()
{
	if (DeclaredBossClasses.Num() == 0)
	{
		return;
	}

	DeclaredBossClasses.Reset();
	UE_LOG(LogTemp, Log, TEXT("[BOSS 类] 登记已清空"));
}


void UCS_GameInstance::CaptureLevelEnemyInitStates(const TArray<FCSLevelEnemyInitState>& InStates)
{
	LevelEnemyInitStates = InStates;

	// 顺便统计每个类有几个：只出现一次的就是 BOSS，
	// 后面 MarkEnemyKilled 用这个判断要不要记成"永久击杀"。
	LevelEnemyClassCounts.Reset();
	for (const FCSLevelEnemyInitState& Init : LevelEnemyInitStates)
	{
		if (Init.EnemyClass)
		{
			int32& Count = LevelEnemyClassCounts.FindOrAdd(Init.EnemyClass);
			Count++;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[关卡初始] 已记录 %d 个敌人的初始状态，共 %d 种类"),
		LevelEnemyInitStates.Num(), LevelEnemyClassCounts.Num());
}


void UCS_GameInstance::ClearLevelEnemyInitStates()
{
	LevelEnemyInitStates.Reset();
	UE_LOG(LogTemp, Log, TEXT("[关卡初始] 已清空敌人初始状态"));
}


void UCS_GameInstance::SaveCheckpoint(const FCSCheckpointData& InData)
{
	CheckpointData = InData;

	UE_LOG(LogTemp, Log, TEXT("[读档点] 已保存：位置 %s，血量 %.1f，方块 %d 个"),
		*CheckpointData.PlayerLocation.ToCompactString(),
		CheckpointData.PlayerHealth,
		CheckpointData.UnlockedCubeClasses.Num());
}


// ============================================================
//  关卡切换：加载界面 + 异步预载
// ============================================================

bool UCS_GameInstance::ResolveMapPackageName(const FString& LevelName, FString& OutPackageName)
{
	OutPackageName.Reset();

	if (LevelName.IsEmpty())
	{
		return false;
	}

	// 已经是完整包名（/Game/Map/L_xxx）就直接用
	if (LevelName.StartsWith(TEXT("/")))
	{
		OutPackageName = LevelName;
		return true;
	}

	// 短名（L_DwarvenThrone1）或相对路径（Dark_Castle/Maps/level）：
	// 让引擎按当前挂载点去搜索，和 OpenLevel 内部用的是同一套解析。
	FString FoundPackageName;
	if (FPackageName::SearchForPackageOnDisk(LevelName, &FoundPackageName))
	{
		OutPackageName = FoundPackageName;
		return true;
	}

	return false;
}


void UCS_GameInstance::CollectLevelDependencyPackages(const FString& MapPackageName, TArray<FName>& OutPackages) const
{
	OutPackages.Reset();

	IAssetRegistry* Registry = IAssetRegistry::Get();
	if (!Registry)
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] AssetRegistry 不可用，跳过依赖预载"));
		return;
	}

	// AssetRegistry 的 GetDependencies 只返回"直接依赖"，所以这里自己做广度遍历。
	// 用 Visited 去重，避免同一个包被查两遍。
	TSet<FName> Visited;
	TArray<FName> Pending;

	const FName RootPackage(*MapPackageName);
	Visited.Add(RootPackage);
	Pending.Add(RootPackage);

	while (Pending.Num() > 0 && OutPackages.Num() < MaxPreloadPackages)
	{
		const FName Current = Pending.Pop(EAllowShrinking::No);

		TArray<FName> DirectDependencies;
		if (!Registry->GetDependencies(Current, DirectDependencies, UE::AssetRegistry::EDependencyCategory::Package))
		{
			continue;
		}

		for (const FName& Dependency : DirectDependencies)
		{
			if (Visited.Contains(Dependency))
			{
				continue;
			}
			Visited.Add(Dependency);

			const FString DependencyPath = Dependency.ToString();

			// /Script 是代码模块，/Engine 是引擎内置资源：
			// 它们要么已经在内存里，要么加载极快，算进进度只会让进度条跳得莫名其妙。
			if (DependencyPath.StartsWith(TEXT("/Script/")) || DependencyPath.StartsWith(TEXT("/Engine/")))
			{
				continue;
			}

			OutPackages.Add(Dependency);
			Pending.Add(Dependency);
		}
	}

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[加载] %s 共 %d 个依赖包待预载"), *MapPackageName, OutPackages.Num());
}


void UCS_GameInstance::TravelToLevel(const FString& LevelName)
{
	if (bTravelling)
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] 已在转场中，忽略重复请求"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FString MapPackageName;
	if (!ResolveMapPackageName(LevelName, MapPackageName))
	{
		// 解析失败就退回引擎原生切关：宁可没有加载界面，也不能卡住不动
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] 无法解析关卡名 %s，直接切关"), *LevelName);
		UGameplayStatics::OpenLevel(this, FName(*LevelName));
		return;
	}

	bTravelling = true;
	PendingLevelName = MapPackageName;

	// 清掉上一关登记的 BOSS 类：新关卡里的传送阵/空气墙会在 BeginPlay 重新登记。
	// 不清的话，上一关的配置会残留，可能把下一关里同类的普通怪也当成 BOSS 记录。
	ClearDeclaredBossClasses();

	LoadingStartSeconds = FPlatformTime::Seconds();
	LoadingDisplayedProgress = 0.f;
	LoadingTotalPackages = 0;
	LoadingLoadedPackages = 0;
	bLoadingHadFailure = false;

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[加载] 开始 -> %s"), *MapPackageName);

	BeginLoadingScreen();

	// ---------- 异步预载依赖包 ----------
	// 关键点：这里不加载地图 umap 本身。
	// 预先 LoadPackageAsync 一个 umap 会创建 UWorld 对象，之后 OpenLevel 复用
	// 这个半初始化的 World 容易出问题；只预载依赖则完全没有这个风险，
	// 而收益是等价的——OpenLevel 时绝大部分引用已经在内存里。
	if (bPreloadLevelDependencies)
	{
		TArray<FName> DependencyPackages;
		CollectLevelDependencyPackages(MapPackageName, DependencyPackages);
		LoadingTotalPackages = DependencyPackages.Num();

		for (const FName& PackageName : DependencyPackages)
		{
			FPackagePath PackagePath;
			if (!FPackagePath::TryFromMountedName(PackageName.ToString(), PackagePath))
			{
				// 解析不了的包直接算完成，否则进度永远到不了 100%
				++LoadingLoadedPackages;
				continue;
			}

			FLoadPackageAsyncOptionalParams Params;
			Params.CompletionDelegate = MakeUnique<FLoadPackageAsyncDelegate>(
				FLoadPackageAsyncDelegate::CreateWeakLambda(this,
					[this](const FName&, UPackage*, EAsyncLoadingResult::Type Result)
					{
						// 回调都在游戏线程，直接改成员是安全的
						++LoadingLoadedPackages;
						if (Result != EAsyncLoadingResult::Succeeded)
						{
							bLoadingHadFailure = true;
						}
					}));

			LoadPackageAsync(PackagePath, MoveTemp(Params));
		}
	}

	World->GetTimerManager().SetTimer(
		LoadingPollTimer, this, &UCS_GameInstance::PollLoadingProgress,
		LoadingPollInterval, /*bLoop=*/true);
}


void UCS_GameInstance::BeginLoadingScreen()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!LoadingScreenWidgetClass)
	{
		// 兜底：GameInstance 是纯 C++ 类（不是蓝图），没有地方配资源引用，
		// 所以按约定路径直接找 WBP。找不到才真正降级为"无加载界面"。
		LoadingScreenWidgetClass = LoadClass<UCS_LoadingScreenWidget>(
			nullptr, TEXT("/Game/UI/Loading/WBP_LoadingScreen.WBP_LoadingScreen_C"));
	}

	if (!LoadingScreenWidgetClass)
	{
		UE_LOG(LogCSLoadingFlow, Warning,
			TEXT("[加载] 找不到加载界面控件（/Game/UI/Loading/WBP_LoadingScreen），"
				"将没有加载界面，只在 OpenLevel 时卡一下"));
		return;
	}

	// owner 用 PlayerController：LoadScreen 需要 viewport，而 PC 是唯一稳定能提供它的对象
	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC)
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] 没有 PlayerController，跳过加载界面"));
		return;
	}

	LoadingWidget = CreateWidget<UCS_LoadingScreenWidget>(PC, LoadingScreenWidgetClass);
	if (!LoadingWidget)
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] 创建加载控件失败"));
		return;
	}

	// 关卡短名用于显示（完整包名太长，不适合放在界面上）
	FString DisplayKey = FPackageName::GetShortName(PendingLevelName);
	const FText* ConfiguredName = LevelDisplayNames.Find(DisplayKey);
	LoadingWidget->SetLevelDisplayName(ConfiguredName ? *ConfiguredName : FText::FromString(DisplayKey));
	LoadingWidget->SetLoadingProgress(0.f);

	// ZOrder 取 100：HUD 用 0-9、菜单 10-19，加载界面必须盖在所有东西上面
	LoadingWidget->AddToViewport(100);

	// 相机直接淡到纯黑：这一步在渲染管线里生效，不依赖任何界面背景，
	// 保证加载期间看到的永远是黑，而不是旧关卡残留的画面。
	PC->ClientSetCameraFade(true, FColor::Black, FVector2D(0.f, 1.f), 0.f, false);

	// 新关卡的 PlayerController 起来后用这个标记做淡入，否则会一直黑着
	SetPendingLevelFadeIn(true);

	// 预载期间旧关卡还在运行：不冻结输入的话，玩家能在"加载中"继续走动甚至攻击。
	// 这里只关移动/视角，不去动 GameViewportClient 的输入模式——
	// 那个全局标记一旦改错就会影响下一个关卡（见 CS_PlayerController::OnPossess 的注释）。
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[加载] 加载界面已显示（显示名：%s）"), *DisplayKey);
}


bool UCS_GameInstance::IsGameCleared() const
{
	// 懒加载：只有真的要用（主菜单判断入口）时才读一次 ini
	if (!bGameClearedLoaded)
	{
		bGameClearedLoaded = true;
		bGameCleared = GConfig
			? GConfig->GetBoolOrDefault(TEXT("CSProgress"), TEXT("bGameCleared"), false, GGameUserSettingsIni)
			: false;
	}

	return bGameCleared;
}

void UCS_GameInstance::SetGameCleared(bool bCleared)
{
	bGameClearedLoaded = true;

	if (bGameCleared == bCleared)
	{
		return;
	}

	bGameCleared = bCleared;

	// 写 GameUserSettings.ini（打包后也在 Saved 下可写），重启游戏仍然记得
	if (GConfig)
	{
		GConfig->SetBool(TEXT("CSProgress"), TEXT("bGameCleared"), bCleared, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[进度] 通关标记 -> %s"),
		bCleared ? TEXT("已通关") : TEXT("未通关"));
}


bool UCS_GameInstance::IsTrialUnlocked() const
{
	if (!bTrialUnlockedLoaded)
	{
		bTrialUnlockedLoaded = true;
		bTrialUnlocked = GConfig
			? GConfig->GetBoolOrDefault(TEXT("CSProgress"), TEXT("bTrialUnlocked"), false, GGameUserSettingsIni)
			: false;
	}

	return bTrialUnlocked;
}

void UCS_GameInstance::SetTrialUnlocked(bool bUnlocked)
{
	bTrialUnlockedLoaded = true;

	if (bTrialUnlocked == bUnlocked)
	{
		return;
	}

	bTrialUnlocked = bUnlocked;

	if (GConfig)
	{
		GConfig->SetBool(TEXT("CSProgress"), TEXT("bTrialUnlocked"), bUnlocked, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[进度] 最终试炼解锁 -> %s"),
		bUnlocked ? TEXT("已解锁") : TEXT("未解锁"));
}


void UCS_GameInstance::PollLoadingProgress()
{
	const double Now = FPlatformTime::Seconds();
	const float Elapsed = static_cast<float>(Now - LoadingStartSeconds);

	// ---------- 真实进度 ----------
	// 包加载进度最多映射到 0.9：最后 10% 留给"资源就绪 -> 真正切关"这一步。
	// 否则进度条冲到 100% 之后还要等最短显示时间，看起来就是卡死。
	float Progress = 0.f;
	if (LoadingTotalPackages > 0)
	{
		Progress = 0.9f * static_cast<float>(LoadingLoadedPackages) / static_cast<float>(LoadingTotalPackages);
	}

	// ---------- 时间兜底 ----------
	// 依赖很少（或 AssetRegistry 拿不到）时进度会一直是 0，看起来像卡死。
	// 这里用"最短显示时间"把进度铺开：时间到点时至少已经爬到 90%。
	const float SafeMinTime = FMath::Max(MinLoadingScreenTime, 0.1f);
	const float TimeBasedProgress = FMath::Clamp(Elapsed / SafeMinTime, 0.f, 1.f) * 0.9f;
	Progress = FMath::Max(Progress, TimeBasedProgress);

	// 只增不减：包加载可能有乱序完成，进度条倒退会显得像出错
	Progress = FMath::Max(Progress, LoadingDisplayedProgress);
	LoadingDisplayedProgress = Progress;

	if (LoadingWidget)
	{
		LoadingWidget->SetLoadingProgress(Progress);
	}

	// ---------- 完成判定 ----------
	const bool bAllPackagesLoaded = (LoadingTotalPackages <= 0) || (LoadingLoadedPackages >= LoadingTotalPackages);
	const bool bMinTimePassed = Elapsed >= SafeMinTime;
	const bool bTimedOut = (Now - LoadingStartSeconds) >= LoadingTimeoutSeconds;

	if (!bAllPackagesLoaded && !bTimedOut)
	{
		return;
	}

	if (!bMinTimePassed && !bTimedOut)
	{
		return;
	}

	if (bTimedOut && !bAllPackagesLoaded)
	{
		UE_LOG(LogCSLoadingFlow, Warning,
			TEXT("[加载] 超时 %.0f 秒（%d / %d 个包），强制切关"),
			LoadingTimeoutSeconds, LoadingLoadedPackages, LoadingTotalPackages);
	}

	CompleteLoadingAndTravel();
}


void UCS_GameInstance::CompleteLoadingAndTravel()
{
	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(LoadingPollTimer);
	}

	if (LoadingWidget)
	{
		LoadingWidget->SetLoadingProgress(1.f);
	}

	if (bLoadingHadFailure)
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[加载] 有资源加载失败，仍继续切关（失败项会在 OpenLevel 时重试）"));
	}

	if (bUseMoviePlayerFallback)
	{
		SetupMoviePlayerBlackScreen();
	}

	const FString TargetLevel = PendingLevelName;
	UE_LOG(LogCSLoadingFlow, Log, TEXT("[加载] 预载结束，切换关卡 -> %s"), *TargetLevel);

	bTravelling = false;
	PendingLevelName.Reset();

	if (TargetLevel.IsEmpty())
	{
		return;
	}

	// 用完整包名：短名在多目录同名的情况下会解析到错误的地图
	UGameplayStatics::OpenLevel(this, FName(*TargetLevel));

	// 旧世界马上销毁，控件引用留着没有意义；新关卡的加载界面会重新创建
	LoadingWidget = nullptr;
}


void UCS_GameInstance::SetupMoviePlayerBlackScreen()
{
	IGameMoviePlayer* MoviePlayer = GetMoviePlayer();
	if (!MoviePlayer)
	{
		return;
	}

	// PIE 下 MoviePlayer 不会初始化，这是引擎限制（不是错误）。
	// 编辑器里调试时就退化成"加载界面停在 100%"，打包后才有纯黑过渡。
	if (!MoviePlayer->IsInitialized())
	{
		UE_LOG(LogCSLoadingFlow, Verbose, TEXT("[加载] MoviePlayer 未初始化（PIE 下正常），跳过黑屏兜底"));
		return;
	}

	FLoadingScreenAttributes Attributes;
	// 纯黑，不放进度条：进度条已经在加载界面上跑满 100% 了，
	// 这一段只是盖住 OpenLevel 后的世界初始化，越简单越不容易出岔子。
	Attributes.WidgetLoadingScreen = SNew(SColorBlock).Color(FLinearColor::Black);
	Attributes.bWaitForManualStop = false;
	Attributes.bAutoCompleteWhenLoadingCompletes = true;
	Attributes.bMoviesAreSkippable = true;
	Attributes.MinimumLoadingScreenDisplayTime = 0.f;

	MoviePlayer->SetupLoadingScreen(Attributes);

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[加载] 已启用 MoviePlayer 纯黑兜底"));
}


void UCS_GameInstance::ReloadCurrentLevelForRespawn(float FadeOutTime)
{
	// 记录当前关卡名，重载后还是这一关。
	// bRemovePrefixString=true：PIE 下名字会变成 UEDPIE_0_L_xxx，
	// 带着这个前缀去 OpenLevel 会找不到包。
	const FString CurrentLevelName = UGameplayStatics::GetCurrentLevelName(this, /*bRemovePrefixString=*/true);
	if (CurrentLevelName.IsEmpty())
	{
		UE_LOG(LogCSLoadingFlow, Warning, TEXT("[复活] 取不到当前关卡名，无法重载"));
		return;
	}

	// 标记：新关卡起来后要把玩家放到读档点
	bPendingRespawn = true;

	UE_LOG(LogCSLoadingFlow, Log, TEXT("[复活] 重载关卡 %s（重载后复位玩家与全部敌人）"), *CurrentLevelName);

	// 走统一入口：带加载界面 + 异步预载，玩家不会看到一帧空白世界
	TravelToLevel(CurrentLevelName);
}


void UCS_GameInstance::TravelToLevelWithFade(const FString& LevelName, float FadeOutTime, float HoldTime)
{
	// 保留旧接口名（已有蓝图在调），实现统一到 TravelToLevel。
	// 原来的 ClientSetCameraFade(bHoldWhenFinished=true) 会在新关卡里留下
	// 永久黑屏（没人负责淡入），这也是主菜单当初不敢用它的原因。
	// 现在黑屏由加载界面负责，所以这两个时间参数不再生效。
	TravelToLevel(LevelName);
}


// ============================================================
//  全局音乐管理
// ============================================================
//
// 合并说明：这一整块来自 main 分支（e37f15d），
// 合并 cheng 时被整文件覆盖丢掉了，而 CS_ArenaBarrier 仍在调用，
// 所以必须补回来。

UAudioComponent* UCS_GameInstance::EnsureMusicComponent(
	TObjectPtr<UAudioComponent>& InOutComp, const TCHAR* CompName, USoundBase* Sound)
{
	// 已经有效就直接用
	if (IsValid(InOutComp) && InOutComp->IsValidLowLevel())
	{
		return InOutComp;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	// SpawnSound2D 必须传真实 Sound：传 nullptr 会直接返回空指针
	// （日志里表现为"创建音乐组件失败"）。
	if (!Sound)
	{
		return nullptr;
	}

	// 关键：创建时音量传 0。
	//
	// SpawnSound2D 会立即以传入的音量开始播放。如果这里传 1.0，
	// 组件就先用满音量响一下，之后我们才 SetVolumeMultiplier(0.4) 拉下来，
	// 听感就是"第一次进关特别大声，之后重启流程音量反而正常"。
	// 传 0 让它静默创建，再由调用方设成目标音量后 Play。
	InOutComp = UGameplayStatics::SpawnSound2D(World, Sound, 0.f, /*VolumeMultiplier=*/0.f, 0.f, nullptr,
		/*bPersistAcrossLevelTransition=*/true, /*bAutoDestroy=*/false);

	// 创建后可能已经在放，先停掉，等调用方设好音量再 Play，
	// 保证任何音量变化都发生在"已停止"状态，不会出现中途音量跳变。
	if (IsValid(InOutComp))
	{
		InOutComp->Stop();
	}

	return InOutComp;
}


void UCS_GameInstance::SetExplorationMusic(USoundBase* Music, float FadeInTime, float Volume)
{
	if (!Music)
	{
		return;
	}

	// 记住资源与音量：BOSS 战结束后要按这个恢复
	CurrentExplorationMusic = Music;
	ExplorationMusicVolume = Volume;

	// 已经为这首曲子建过组件、而且它正在播 —— 说明这次只是重复登记，
	// 把音量对齐到期望值就返回，不要重新 Play。
	// （多个空气墙会在 BeginPlay 里各调一次本函数）
	if (IsValid(ExplorationMusicComp)
		&& ExplorationMusicComp->IsPlaying()
		&& ExplorationMusicComp->Sound == Music)
	{
		// 只有在"当前不在 BOSS 战"时才把音量拉回环境音量，
		// 否则会把 BOSS 战期间的静音状态覆盖掉。
		if (!IsValid(BossBattleMusicComp) || !BossBattleMusicComp->IsPlaying())
		{
			ExplorationMusicComp->SetVolumeMultiplier(Volume);
		}
		return;
	}

	if (UAudioComponent* Comp = EnsureMusicComponent(ExplorationMusicComp, TEXT("ExplorationMusicComp"), Music))
	{
		if (Comp->Sound != Music)
		{
			Comp->SetSound(Music);
		}

		// 直接设目标音量后 Play，不用 FadeIn。
		// 实测 FadeIn 在 SpawnSound2D 出来的组件上会把音量锁死在 0。
		Comp->SetVolumeMultiplier(Volume);
		if (!Comp->IsPlaying())
		{
			Comp->Play();
		}

		UE_LOG(LogTemp, Log, TEXT("[音乐] 环境音乐开始：%s（音量 %.2f，正在播放=%s）"),
			*Music->GetName(), Volume, Comp->IsPlaying() ? TEXT("是") : TEXT("否"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[音乐] 创建环境音乐组件失败"));
	}
}


void UCS_GameInstance::PlayBossBattleMusic(USoundBase* Music, float FadeInTime,
	float FadeOutTime, float Volume)
{
	if (!Music)
	{
		return;
	}

	// 环境音乐退场：真正 Stop 掉，不是设音量 0。
	// 音量设 0 只是让它静音，实例还在跑；之后恢复时再 Play 又会多一个实例，
	// 多个实例同相播放互相干涉，听感就是"音量变小/发虚"。
	if (IsValid(ExplorationMusicComp) && ExplorationMusicComp->IsPlaying())
	{
		ExplorationMusicComp->Stop();
		UE_LOG(LogTemp, Log, TEXT("[音乐] 环境音乐已停止"));
	}

	// 幂等：已经在放同一首 BOSS 音乐就什么都不做。
	// 玩家复活后重新进房、或多个入口联动都会再调一次本函数，
	// 每次都 Play 会叠出多个实例，听感就是音量变小/发虚。
	if (IsValid(BossBattleMusicComp)
		&& BossBattleMusicComp->IsPlaying()
		&& BossBattleMusicComp->Sound == Music)
	{
		return;
	}

	if (UAudioComponent* Comp = EnsureMusicComponent(BossBattleMusicComp, TEXT("BossBattleMusicComp"), Music))
	{
		if (Comp->Sound != Music)
		{
			Comp->SetSound(Music);
		}

		// 关键：先真正 Stop 再设音量，避免多个播放实例叠在一起。
		// Play() 每调一次就多一个实例，只把旧实例音量设 0 并没有停止它，
		// 两个实例同相播放会互相干涉，听感就是"音量变小/发虚"。
		Comp->Stop();
		Comp->SetVolumeMultiplier(Volume);
		Comp->Play();

		UE_LOG(LogTemp, Log, TEXT("[音乐] BOSS 战音乐开始：%s（音量 %.2f，正在播放=%s）"),
			*Music->GetName(), Volume, Comp->IsPlaying() ? TEXT("是") : TEXT("否"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[音乐] 创建 BOSS 音乐组件失败"));
	}
}


void UCS_GameInstance::StopBossBattleMusic(float FadeOutTime, float FadeInTime)
{
	// 幂等保护：当前没有 BOSS 音乐在放，说明已经停过了，直接返回。
	// 多个空气墙会各调一次本函数，重复执行会把环境音乐反复恢复、音量互相踩。
	const bool bBossWasPlaying = IsValid(BossBattleMusicComp) && BossBattleMusicComp->IsPlaying();
	if (!bBossWasPlaying)
	{
		return;
	}

	BossBattleMusicComp->Stop();

	// 环境音乐回来
	if (CurrentExplorationMusic)
	{
		if (UAudioComponent* Comp = EnsureMusicComponent(ExplorationMusicComp, TEXT("ExplorationMusicComp"), CurrentExplorationMusic))
		{
			// 同样先 Stop 再 Play，避免残留实例叠加
			Comp->Stop();
			Comp->SetSound(CurrentExplorationMusic);
			Comp->SetVolumeMultiplier(ExplorationMusicVolume);
			Comp->Play();
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[音乐] BOSS 战结束，环境音乐恢复（音量 %.2f）"), ExplorationMusicVolume);
}

void UCS_GameInstance::StopAllMusic()
{
	// 两个轨道都要停：战斗音乐和背景音乐是各自的 AudioComponent，
	// 只停一个的话另一个会继续响。
	if (IsValid(BossBattleMusicComp))
	{
		BossBattleMusicComp->Stop();
	}

	if (IsValid(ExplorationMusicComp))
	{
		ExplorationMusicComp->Stop();
	}

	// 清掉"当前背景音乐"的记录，避免下次进关卡时
	// StopBossBattleMusic 又把它当成本关的音乐恢复出来
	CurrentExplorationMusic = nullptr;

	UE_LOG(LogTemp, Log, TEXT("[音乐] 已停止所有音乐"));
}