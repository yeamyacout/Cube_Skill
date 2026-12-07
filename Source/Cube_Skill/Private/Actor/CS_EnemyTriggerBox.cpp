// Fill out your copyright notice in the Description page of Project Settings.

#include "Actor/CS_EnemyTriggerBox.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/CS_HealthComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"

ACS_EnemyTriggerBox::ACS_EnemyTriggerBox()
{
	// 只有开了调试绘制才需要 Tick，BeginPlay 里再决定是否打开
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// 触发盒直接作为根：摆了位置就等于设了生成点，少一层变换不容易对错
	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	SetRootComponent(TriggerBox);
	TriggerBox->SetBoxExtent(FVector(150.f, 150.f, 100.f));

	// QueryOnly：只做检测，绝不参与物理，避免把路过的玩家顶开
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionObjectType(ECC_WorldDynamic);

	// 先全忽略，再单独放开 Pawn。
	// 只放开 Pawn 而不放开所有通道，是为了让方块、投射物、其他触发器都穿过去不误触。
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 重叠事件要求双方都有这个开关；漏了它是最常见的"重叠没反应"原因
	TriggerBox->SetGenerateOverlapEvents(true);
}

void ACS_EnemyTriggerBox::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		// 蓝图里改过的尺寸在这里落地（构造函数里改不了实例值）
		TriggerBox->SetBoxExtent(TriggerExtent, false);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ACS_EnemyTriggerBox::HandleBeginOverlap);
	}

	if (bShowDebugShape)
	{
		SetActorTickEnabled(true);
	}

	UE_LOG(LogTemp, Log, TEXT("[刷怪盒] %s 就绪：敌人=%s，范围=%s，延迟=%.1fs"),
		*GetName(),
		EnemyClass ? *EnemyClass->GetName() : TEXT("未配置（不会刷怪）"),
		*TriggerExtent.ToCompactString(),
		SpawnDelay);
}

void ACS_EnemyTriggerBox::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 延迟生成期间被卸载/销毁时必须清掉，否则计时器会在世界外回调
	GetWorldTimerManager().ClearTimer(SpawnTimerHandle);

	UnbindEnemyDeath();

	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.RemoveDynamic(this, &ACS_EnemyTriggerBox::HandleBeginOverlap);
	}

	Super::EndPlay(EndPlayReason);
}

void ACS_EnemyTriggerBox::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if ENABLE_DRAW_DEBUG
	if (bShowDebugShape && TriggerBox)
	{
		// 未触发=橙，已触发=灰：一眼能看出这个盒子还有没有用
		DrawDebugBox(GetWorld(), TriggerBox->GetComponentLocation(),
			TriggerBox->GetUnscaledBoxExtent(), TriggerBox->GetComponentQuat(),
			bTriggered ? FColor::Silver : FColor::Orange,
			/*bPersistentLines=*/false, /*LifeTime=*/0.f, /*DepthPriority=*/0, /*Thickness=*/2.f);
	}
#endif
}

void ACS_EnemyTriggerBox::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (bTriggered)
	{
		return;
	}

	// 只认玩家：敌人自己走进去、方块飞过去都不该触发
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled())
	{
		return;
	}

	TriggerSpawn();
}

bool ACS_EnemyTriggerBox::TriggerSpawn()
{
	if (bTriggered)
	{
		return false;
	}

	if (!EnemyClass)
	{
		// 不标成已触发：蓝图里补上敌人后还能继续用
		UE_LOG(LogTemp, Warning, TEXT("[刷怪盒] %s 的 EnemyClass 未配置，无法生成敌人"), *GetName());
		return false;
	}

	bTriggered = true;

	/*
	 * 立刻关掉碰撞，而不是等生成完再关。
	 *
	 * 开了 SpawnDelay 的话，等待期间玩家可能还在盒子里反复进出，
	 * 不先关掉就会排进多个计时器，最后刷出一串怪。
	 */
	SetActorEnableCollision(false);

	if (SpawnDelay > 0.f)
	{
		GetWorldTimerManager().SetTimer(
			SpawnTimerHandle, this, &ACS_EnemyTriggerBox::SpawnEnemyNow, SpawnDelay, /*bLoop=*/false);
	}
	else
	{
		SpawnEnemyNow();
	}

	return true;
}

FVector ACS_EnemyTriggerBox::ResolveSpawnLocation() const
{
	const FVector Base = GetActorLocation();
	const FVector Offset = GetActorRotation().RotateVector(SpawnLocationOffset);
	FVector Location = Base + Offset;

	if (!bAlignCapsuleToGround || !EnemyClass)
	{
		return Location;
	}

	/*
	 * 从 CDO 读胶囊半高，而不是生成后再挪。
	 *
	 * 先摆到地上再抬，会让胶囊在第一帧就处于穿地状态，
	 * CharacterMovement 的穿透修正会把它弹飞（项目里召唤阵就踩过这个坑）。
	 * CDO 上已经有蓝图配置好的胶囊尺寸，提前算好一次到位。
	 */
	const ACS_EnemyCharacter* DefaultEnemy = EnemyClass->GetDefaultObject<ACS_EnemyCharacter>();
	if (!DefaultEnemy)
	{
		return Location;
	}

	if (const UCapsuleComponent* DefaultCapsule = DefaultEnemy->GetCapsuleComponent())
	{
		Location.Z += DefaultCapsule->GetScaledCapsuleHalfHeight();
	}

	return Location;
}

void ACS_EnemyTriggerBox::SpawnEnemyNow()
{
	UWorld* World = GetWorld();
	if (!World || !EnemyClass)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = GetInstigator();

	// AdjustIfPossibleButAlwaysSpawn：生成点被地形/其他怪占住时挪一下也要刷出来，
	// 否则碰到"盒子贴着墙放"的情况会静默失败
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	const FVector SpawnLocation = ResolveSpawnLocation();
	const FRotator SpawnRotation = GetActorRotation();

	ACS_EnemyCharacter* Enemy = World->SpawnActor<ACS_EnemyCharacter>(
		EnemyClass, SpawnLocation, SpawnRotation, SpawnParams);

	if (!IsValid(Enemy))
	{
		UE_LOG(LogTemp, Error, TEXT("[刷怪盒] %s 生成敌人失败：%s @ %s"),
			*GetName(), *EnemyClass->GetName(), *SpawnLocation.ToCompactString());
		return;
	}

	SpawnedEnemy = Enemy;

	/*
	 * 打上"来自刷怪盒"的标记。
	 * 必须在 EnsureEnemyAI 之前/之后都行，但一定不能靠 Owner 事后反推 ——
	 * 紧接着的 SpawnDefaultController 会把 Owner 换成 AIController。
	 */
	Enemy->MarkSpawnedByTriggerBox();

	/*
	 * 绑定死亡事件 —— 这是唯一可靠的"击败"判定点。
	 *
	 * 不能等复活时再查：UCS_HealthComponent 死亡后不销毁 Actor（尸体还在，
	 * 指针依然有效），而复活流程又会无条件销毁所有敌人（销毁也不等于击败）。
	 * 只有死亡瞬间记下来的结果才是准的。
	 */
	if (UCS_HealthComponent* Health = Enemy->FindComponentByClass<UCS_HealthComponent>())
	{
		Health->OnDeath.AddDynamic(this, &ACS_EnemyTriggerBox::HandleSpawnedEnemyDeath);
	}
	else
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[刷怪盒] %s 生成的敌人没有 HealthComponent，无法判定是否被击败"), *Enemy->GetName());
	}

	EnsureEnemyAI(Enemy);

	UE_LOG(LogTemp, Log, TEXT("[刷怪盒] %s 已生成敌人 %s @ %s"),
		*GetName(), *Enemy->GetName(), *SpawnLocation.ToCompactString());
}

void ACS_EnemyTriggerBox::HandleSpawnedEnemyDeath(AActor* DamageCauser)
{
	// 走到这里说明是本盒生成的敌人血量归零了，之后无论它是被复活流程
	// 销毁还是留着尸体，都不该再刷 —— 记下来就永久失效。
	bEnemyDefeated = true;

	UE_LOG(LogTemp, Log, TEXT("[刷怪盒] %s 生成的敌人已被击败，本盒永久失效"), *GetName());
}

void ACS_EnemyTriggerBox::UnbindEnemyDeath()
{
	if (!IsValid(SpawnedEnemy))
	{
		return;
	}

	// 摘干净：不摘的话盒子销毁后，敌人还活着再死一次就会回调到已销毁的对象
	if (UCS_HealthComponent* Health = SpawnedEnemy->FindComponentByClass<UCS_HealthComponent>())
	{
		Health->OnDeath.RemoveDynamic(this, &ACS_EnemyTriggerBox::HandleSpawnedEnemyDeath);
	}
}

void ACS_EnemyTriggerBox::ForgetSpawnedEnemy()
{
	UnbindEnemyDeath();
	SpawnedEnemy = nullptr;
}

void ACS_EnemyTriggerBox::ResetForRespawn()
{
	// 从没触发过：本来就还是可用的，不用动
	if (!bTriggered)
	{
		return;
	}

	// 已经击败过：永久失效，保持关闭状态
	if (bEnemyDefeated)
	{
		UE_LOG(LogTemp, VeryVerbose, TEXT("[刷怪盒] %s 敌人已击败，复活后不再触发"), *GetName());
		return;
	}

	// ---------- 没击败：清场并复位成可再次触发 ----------

	// 延迟生成途中玩家就死了的话，计时器可能还挂着
	GetWorldTimerManager().ClearTimer(SpawnTimerHandle);

	/*
	 * 清掉残留的旧怪。
	 *
	 * 通常 ResetEnemies() 已经把场景里的敌人全销毁了，这里会命中 IsValid==false 直接跳过。
	 * 但 ResetEnemies 在"没有可用敌人名单"时会提前 return，一只都不销毁，
	 * 那种情况下就得由本盒自己收拾，否则旧怪会和重新刷出来的新怪叠在一起。
	 */
	UnbindEnemyDeath();
	if (IsValid(SpawnedEnemy))
	{
		SpawnedEnemy->Destroy();
	}
	SpawnedEnemy = nullptr;

	// 先复位状态，再开碰撞：开碰撞会触发 UpdateOverlaps，
	// 若玩家复活点正好落在盒内，这次重叠会立刻把怪刷出来
	// （TriggerSpawn 内部有 bTriggered 守卫，不会重复刷）
	bTriggered = false;
	SetActorEnableCollision(true);

	UE_LOG(LogTemp, Log, TEXT("[刷怪盒] %s 敌人未被击败，已复位，玩家再次进入会重新生成"), *GetName());
}

void ACS_EnemyTriggerBox::EnsureEnemyAI(ACS_EnemyCharacter* Enemy)
{
	if (!IsValid(Enemy) || Enemy->GetController())
	{
		return;
	}

	/*
	 * 运行时生成的 Pawn 默认拿不到 AIController。
	 *
	 * APawn 的默认 AutoPossessAI 是 PlacedInWorld，而 SpawnActor 出来的 Pawn
	 * 不属于 PlacedInWorld，所以 PostInitializeComponents 里那次自动接管会跳过。
	 * 不手动补一次，敌人就会站在原地不动。
	 */
	Enemy->SpawnDefaultController();

	if (!Enemy->GetController())
	{
		// SpawnDefaultController 只在 AIControllerClass 非空时才真正动手，
		// 空的时候什么都不做，也不报错，所以这里得自己提醒。
		UE_LOG(LogTemp, Warning,
			TEXT("[刷怪盒] %s 生成的敌人没有 AI Controller，请检查敌人蓝图的 AI Controller Class"),
			*Enemy->GetName());
	}
}
