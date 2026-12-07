// Fill out your copyright notice in the Description page of Project Settings.


#include "Actor/CS_VictoryCube.h"

#include "Actor/CS_EnemyTriggerBox.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "Player/CS_GameInstance.h"
#include "Player/CS_PlayerController.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCSVictory, Log, All);

ACS_VictoryCube::ACS_VictoryCube()
{
	// 只有开了旋转 / 浮动 / 调试框才需要 Tick，激活时再决定是否打开
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 触发盒直接作为根：摆了位置就等于设了触发区，少一层变换不容易对错
	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);
	TriggerBox->SetBoxExtent(TriggerExtent);

	// QueryOnly：只做检测，绝不参与物理，避免把路过的玩家顶开
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionObjectType(ECC_WorldDynamic);

	// 先全忽略，再单独放开 Pawn：
	// 方块、投射物、其他触发器穿过去都不该误触这个方块
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 重叠事件要求双方都有这个开关；漏了它是最常见的"重叠没反应"原因
	TriggerBox->SetGenerateOverlapEvents(true);

	// 视觉件：纯装饰，不参与任何碰撞（否则会把玩家挡在方块外面）
	CubeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CubeMesh"));
	CubeMesh->SetupAttachment(TriggerBox);
	CubeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CubeMesh->SetGenerateOverlapEvents(false);

	// 要旋转 / 浮动，移动性必须是 Movable；Static 的组件改变换会被引擎拒绝
	CubeMesh->SetMobility(EComponentMobility::Movable);

	// 特效组件先挂好但不自动播放，激活时才播（未激活时整个 Actor 是隐藏的）
	VictoryFXComp = CreateDefaultSubobject<UNiagaraComponent>(TEXT("VictoryFX"));
	VictoryFXComp->SetupAttachment(TriggerBox);
	VictoryFXComp->SetAutoActivate(false);
	VictoryFXComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 默认文案；实际文案由策划在细节面板里改
	VictoryMessage = FText::FromString(TEXT("你击败了本关的 BOSS，旅程到此结束。"));
}

void ACS_VictoryCube::BeginPlay()
{
	Super::BeginPlay();

	// 蓝图里改过的尺寸在这里落地（构造函数里改不了实例值）。
	// 用默认的 bUpdateOverlaps=true：万一玩家出生时就站在方块位置上，
	// 这一次尺寸更新会立刻补一次重叠检测。
	TriggerBox->SetBoxExtent(TriggerExtent);
	TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_VictoryCube::HandleBeginOverlap);

	// 记下网格体的初始相对位置，浮动以它为基准来回摆
	MeshBaseRelativeLocation = CubeMesh->GetRelativeLocation();

	// 先进入"未激活"状态：隐藏 + 关碰撞 + 关 Tick
	PrepareInactiveState();

	// 不需要等 BOSS 的场合（测试关 / 无 BOSS 关卡）：直接出现
	if (!bRequireBossDefeated)
	{
		ActivateCube();
		return;
	}

	// 配了刷怪盒就只看盒子，不需要推断类
	if (!IsValid(BossSpawnBox))
	{
		ResolveBossClassFromScene();
		RegisterConfiguredBossClass();
	}

	// 立刻查一次而不是等第一个定时器回调：
	// 玩家打死 BOSS 后自己也死了的情况下，关卡会重载，
	// 这时候击杀记录已经存在，方块应该一进关就是亮的，不能让玩家再走一趟。
	CheckBossState();

	if (!bCubeActive)
	{
		// 等 BOSS 期间必须开着 Tick：位置要靠每帧缓存，死了那一刻再查就晚了
		SetActorTickEnabled(true);

		GetWorldTimerManager().SetTimer(
			BossCheckTimer, this, &ACS_VictoryCube::CheckBossState, BossCheckInterval, /*bLoop=*/true);
	}
}

void ACS_VictoryCube::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 必须清：Actor 销毁后定时器还挂着会回调到野对象
	GetWorldTimerManager().ClearTimer(BossCheckTimer);

	Super::EndPlay(EndPlayReason);
}

void ACS_VictoryCube::PrepareInactiveState()
{
	SetActorHiddenInGame(true);
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetActorTickEnabled(false);
}

void ACS_VictoryCube::ActivateCube()
{
	// 幂等：多处调用（BeginPlay / 定时器 / 蓝图）都安全
	if (bCubeActive)
	{
		return;
	}

	bCubeActive = true;

	/*
	 * 先搬到 BOSS 倒下的地方，再让它出现。
	 *
	 * 顺序不能反：先显示再移动会有一帧"闪现到原位然后跳走"。
	 * bHasCachedDeathLocation 为 false 时（关卡重载 / BOSS 从没刷出来）
	 * 就不动，留在关卡里摆的位置 —— 这是设计好的兜底。
	 */
	if (bHasCachedDeathLocation)
	{
		const FVector TargetLocation = CachedDeathLocation + DeathLocationOffset;
		SetActorLocation(TargetLocation);

		UE_LOG(LogCSVictory, Log, TEXT("[胜利方块] %s 出现在 BOSS 死亡位置 %s"),
			*GetName(), *TargetLocation.ToCompactString());
	}
	else
	{
		UE_LOG(LogCSVictory, Log, TEXT("[胜利方块] %s 没有 BOSS 死亡坐标，出现在摆放位置 %s"),
			*GetName(), *GetActorLocation().ToCompactString());
	}

	SetActorHiddenInGame(false);
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	// 需要动才开 Tick，静止的方块不必每帧算
	SetActorTickEnabled(bRotateMesh || bFloatMesh || bShowDebugShape);

	// 出现特效：组件是常驻的，这里只换资产并播一次
	if (VictoryFX && VictoryFXComp)
	{
		VictoryFXComp->SetAsset(VictoryFX);
		VictoryFXComp->Activate(/*bReset=*/true);
	}

	// 已经不用再轮询了
	GetWorldTimerManager().ClearTimer(BossCheckTimer);

	UE_LOG(LogCSVictory, Log, TEXT("[胜利方块] %s 已出现（BOSS 已被击败）"), *GetName());

	/*
	 * 补一次重叠检测。
	 *
	 * 玩家可能正好站在方块位置上（甚至站在方块里等着它出现）。
	 * SetCollisionEnabled 会触发一次 UpdateOverlaps，但不同版本的派发时机不完全一致，
	 * 这里主动查一遍更稳；TryTriggerVictory 自己有幂等保护，不会重复弹界面。
	 */
	TArray<AActor*> OverlappingActors;
	TriggerBox->GetOverlappingActors(OverlappingActors, ACS_PlayerCharacter::StaticClass());
	for (AActor* OtherActor : OverlappingActors)
	{
		TryTriggerVictory(OtherActor);
	}
}

bool ACS_VictoryCube::HasBossBeenDefeated() const
{
	// 不要求等 BOSS 时，任何时候都算"可以触发"
	if (!bRequireBossDefeated)
	{
		return true;
	}

	// 优先级 1：刷怪盒。最可靠，不依赖类名匹配，也不会被同类小怪干扰
	if (IsValid(BossSpawnBox))
	{
		return BossSpawnBox->HasTriggered() && BossSpawnBox->IsEnemyDefeated();
	}

	// 优先级 2：击杀记录。只认"这个类被永久击杀过"
	if (BossClassCache)
	{
		const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
		return GI && GI->IsEnemyKilled(BossClassCache);
	}

	// 什么都没解析出来：保持关闭。宁可方块不出现，也不要让玩家绕过 BOSS
	return false;
}

void ACS_VictoryCube::CheckBossState()
{
	if (bCubeActive)
	{
		return;
	}

	// 刷怪盒路径：盒子还没触发（BOSS 没刷出来）或 BOSS 还活着，继续等
	if (IsValid(BossSpawnBox))
	{
		if (BossSpawnBox->HasTriggered() && BossSpawnBox->IsEnemyDefeated())
		{
			ActivateCube();
		}
		return;
	}

	// 类还没解析出来：可能是运行时生成的敌人尚未出现，每轮再试一次
	if (!BossClassCache)
	{
		ResolveBossClassFromScene();
		RegisterConfiguredBossClass();

		if (!BossClassCache)
		{
			return;
		}

		UE_LOG(LogCSVictory, Log, TEXT("[胜利方块] 已解析 BOSS 类：%s"), *BossClassCache->GetName());
	}

	if (HasBossBeenDefeated())
	{
		ActivateCube();
	}
}

void ACS_VictoryCube::ResolveBossClassFromScene()
{
	if (BossClassCache)
	{
		return;
	}

	// ---------- 1. 细节面板显式配置的类：优先级最高 ----------
	// 这条路径不要求场景里存在实例，所以运行时生成的 BOSS 也适用
	if (BossClass)
	{
		BossClassCache = BossClass;
		return;
	}

	// ---------- 2. 场景里拖入的 BOSS 实例：只用来反推它的类 ----------
	if (IsValid(BossActor))
	{
		BossClassCache = BossActor->GetClass();
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// ---------- 3. 独一份规则：初始快照里只出现一次的类当作 BOSS ----------
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->HasLevelEnemyInitStates())
		{
			TMap<UClass*, int32> ClassCounts;
			for (const FCSLevelEnemyInitState& Init : GI->GetLevelEnemyInitStates())
			{
				UClass* InitClass = Init.EnemyClass ? Init.EnemyClass.Get() : nullptr;
				if (InitClass)
				{
					ClassCounts.FindOrAdd(InitClass)++;
				}
			}

			for (const TPair<UClass*, int32>& Pair : ClassCounts)
			{
				if (Pair.Value == 1)
				{
					BossClassCache = Pair.Key;
					UE_LOG(LogCSVictory, Warning,
						TEXT("[胜利方块] 按独一份规则推断 BOSS 类：%s。"
							 "建议在细节面板显式填 BossClass，避免关卡里只有一只小怪时推断错。"),
						*Pair.Key->GetName());
					return;
				}
			}
		}
	}

	// ---------- 4. 最后兜底：场景里的第一个敌人 ----------
	TArray<AActor*> FoundEnemies;
	UGameplayStatics::GetAllActorsOfClass(World, ACS_EnemyCharacter::StaticClass(), FoundEnemies);
	if (FoundEnemies.Num() > 0)
	{
		BossClassCache = FoundEnemies[0]->GetClass();
		UE_LOG(LogCSVictory, Warning,
			TEXT("[胜利方块] 推断不出 BOSS 类，兜底取第一个敌人的类：%s。"
				 "请在细节面板显式指定 BossClass 或 BossSpawnBox。"),
			*BossClassCache->GetName());
	}
}

void ACS_VictoryCube::RegisterConfiguredBossClass()
{
	// 只登记"显式配置"的类。
	// 推断出来的类不登记：万一推断到的是小怪，登记后杀一只就会被永久记录，
	// 小怪再也不刷新了 —— 这个副作用比"方块不出现"更难查。
	if (!BossClass)
	{
		return;
	}

	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		// 幂等，可以反复调
		GI->RegisterBossClass(BossClass);
	}
}

void ACS_VictoryCube::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
	const FHitResult& SweepResult)
{
	TryTriggerVictory(OtherActor);
}

void ACS_VictoryCube::TryTriggerVictory(AActor* OtherActor)
{
	// 未激活时碰撞是关的，这里再挡一次，防止蓝图手动调了别的路径
	if (!bCubeActive || bVictoryTriggered || !IsValid(OtherActor))
	{
		return;
	}

	// 只认玩家角色：敌人、投射物、方块碰到不应该通关
	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(OtherActor);
	if (!Player)
	{
		return;
	}

	/*
	 * 再校验一次 BOSS 确实已经死了。
	 *
	 * Epic 官方文档明确要求在这一步做校验（Designer 10: Complete the Level），
	 * 否则玩家只要想办法翻墙摸到方块就能跳过整个 BOSS 战。
	 */
	if (bRequireBossDefeated && bVerifyBossOnOverlap && !HasBossBeenDefeated())
	{
		UE_LOG(LogCSVictory, Warning,
			TEXT("[胜利方块] %s 碰到了方块，但 BOSS 还没被击败，忽略"), *Player->GetName());
		return;
	}

	ACS_PlayerController* PC = Cast<ACS_PlayerController>(Player->GetController());
	if (!PC)
	{
		UE_LOG(LogCSVictory, Warning,
			TEXT("[胜利方块] %s 没有 CS_PlayerController，无法打开胜利界面"), *Player->GetName());
		return;
	}

	UE_LOG(LogCSVictory, Log, TEXT("[胜利方块] 玩家 %s 触发通关，打开胜利界面"), *Player->GetName());

	// 只有真的弹出界面了才算触发成功；
	// 失败时保持未触发状态，玩家下次再碰还能重试（例如正在切关）。
	bVictoryTriggered = PC->ShowVictoryUI(VictoryMessage);
}

void ACS_VictoryCube::UpdateBossLocationCache(float DeltaSeconds)
{
	ACS_EnemyCharacter* Boss = CachedBossActor.Get();

	/*
	 * 缓存失效（还没刷出来 / 被复活管理器销毁 / 关卡重载）才重新找。
	 *
	 * 加冷却是因为按类查找要 GetAllActorsOfClass 扫全场，
	 * BOSS 还没刷出来的那段时间里每帧扫一次纯属浪费。
	 * 用 BossCheckInterval 和击杀检测保持同一个节奏，不必再开一个配置项。
	 */
	BossSearchCooldown -= DeltaSeconds;
	if (!IsValid(Boss) && BossSearchCooldown <= 0.f)
	{
		BossSearchCooldown = BossCheckInterval;
		Boss = FindLiveBossActor();
		CachedBossActor = Boss;

		// 这个分支故意不 return：找到之后当帧就要记一次坐标
		if (!IsValid(Boss))
		{
			return;
		}
	}

	if (!IsValid(Boss))
	{
		return;
	}

	/*
	 * 断气之后不再记录。
	 *
	 * 尸体还要在地上躺 DeadBodyLifetime 秒，死亡蒙太奇可能带位移；
	 * 继续记下去会把方块带到一具滑走的尸体旁边。
	 * 停在"最后一帧还活着"的位置，才是玩家直觉里的死亡点。
	 */
	if (Boss->HealthComponent && Boss->HealthComponent->IsDead())
	{
		return;
	}

	CachedDeathLocation = Boss->GetActorLocation();
	bHasCachedDeathLocation = true;
}

ACS_EnemyCharacter* ACS_VictoryCube::FindLiveBossActor() const
{
	// 优先级 1：刷怪盒自己刷出来的那只，最准确，也不会误认同类小怪
	if (IsValid(BossSpawnBox))
	{
		return BossSpawnBox->GetSpawnedEnemy();
	}

	// 优先级 2：关卡里显式指定的实例
	if (IsValid(BossActor))
	{
		return BossActor;
	}

	// 优先级 3：按解析出来的类在场景里找。
	// 只在缓存失效时调用（有冷却），不是每帧扫。
	if (BossClassCache)
	{
		if (UWorld* World = GetWorld())
		{
			TArray<AActor*> FoundEnemies;
			UGameplayStatics::GetAllActorsOfClass(World, BossClassCache, FoundEnemies);
			for (AActor* Actor : FoundEnemies)
			{
				if (ACS_EnemyCharacter* Enemy = Cast<ACS_EnemyCharacter>(Actor))
				{
					return Enemy;
				}
			}
		}
	}

	return nullptr;
}

void ACS_VictoryCube::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 还没出现：只负责记 BOSS 坐标，不做任何表现层计算
	if (!bCubeActive)
	{
		UpdateBossLocationCache(DeltaSeconds);
		return;
	}

	if (bFloatMesh)
	{
		// 自己累加时间而不是读世界时间：暂停、切关都能干净重置
		FloatElapsedTime += DeltaSeconds;
		const float OffsetZ = FMath::Sin(FloatElapsedTime * FloatSpeed) * FloatAmplitude;
		CubeMesh->SetRelativeLocation(MeshBaseRelativeLocation + FVector(0.f, 0.f, OffsetZ));
	}

	if (bRotateMesh)
	{
		// 加到当前旋转上而不是赋值：蓝图里给网格体设的初始朝向不会被覆盖
		CubeMesh->AddLocalRotation(FRotator(0.f, RotationSpeed * DeltaSeconds, 0.f));
	}

	if (bShowDebugShape)
	{
		DrawDebugBox(GetWorld(), GetActorLocation(), TriggerBox->GetScaledBoxExtent(),
			FQuat::Identity, FColor::Green, false, -1.f, 0, 1.5f);
	}
}
