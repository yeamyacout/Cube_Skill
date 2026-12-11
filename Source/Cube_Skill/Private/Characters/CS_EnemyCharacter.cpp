// Fill out your copyright notice in the Description page of Project Settings.


#include "Characters/CS_EnemyCharacter.h"
#include "Kismet/GameplayStatics.h"

#include "AIController.h"
#include "Actor/CS_EnemyTriggerBox.h"
#include "Animation/AnimInstance.h"
#include "BrainComponent.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "Player/CS_GameInstance.h"
#include "TimerManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CS_ElementComponent.h"
#include "Actor/CS_AbilityPickup.h"
#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Characters/CS_PlayerCharacter.h"
#include "GAS/Abilities/CS_AbilitySystemComponent.h"
#include "GAS/Abilities/CS_HitReact.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NiagaraComponent.h"

// unity build 会把多个 cpp 拼成一个编译单元，日志分类名必须全项目唯一。
DEFINE_LOG_CATEGORY_STATIC(LogCSAbilityGrant, Log, All);


ACS_EnemyCharacter::ACS_EnemyCharacter()
{
	// 击飞状态需要 Tick 来检测落地与超时
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	
	HealthComponent = CreateDefaultSubobject<UCS_HealthComponent>(TEXT("HealthComponent"));

	// 属性容器：火 / 自然 / 毒 / 减速 / 灼烧 / 导电都在这里维护
	ElementComponent = CreateDefaultSubobject<UCS_ElementComponent>(TEXT("ElementComponent"));

	CS_AbilitySystemComponent = CreateDefaultSubobject<UCS_AbilitySystemComponent>("CS_AbilitySystemComponent");
	//设置是否可以复制
	CS_AbilitySystemComponent->SetIsReplicated(true);
	//复制的模式
	CS_AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);

	// 胶囊的 Object Type 设成自定义的「Enemy」通道（ECC_GameTraceChannel1）。
	//
	// 为什么需要：玩家和敌人的胶囊默认都是 ECC_Pawn，各种"只挡敌人不挡玩家"
	// 的需求（坑陷阱盖板、边界围栏）光靠 Pawn 通道根本区分不开。
	// 把敌人胶囊指到独立通道后，那些物件就能只 Block 这个通道。
	//
	// 注意：Object Type 改掉后，原本"对 Pawn 通道 Block"的物件不会再挡敌人，
	// 所以需要挡敌人的地方都要改成对 Enemy 通道响应。
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionObjectType(ECC_GameTraceChannel1);
	}
}

UAbilitySystemComponent* ACS_EnemyCharacter::GetAbilitySystemComponent() const
{
	return CS_AbilitySystemComponent;
}

void ACS_EnemyCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// 在这里记录出生点：比 BeginPlay 更早，AI 控制器还没开始寻路，
	// 拿到的就是地图里摆放的原始位置。
	// （放在 BeginPlay 会记录成"已经开始追玩家"的位置，导致复活位置偏移）
	SpawnLocationCache = GetActorLocation();
	SpawnRotationCache = GetActorRotation();
	bSpawnCacheValid = true;
}

bool ACS_EnemyCharacter::IsSpawnedByTriggerBox() const
{
	/*
	 * 只看自己身上这个标记，绝不能用 Owner。
	 * APawn::PossessedBy（引擎 Pawn.cpp:673）第一行就是 SetOwner(NewController)，
	 * 刷怪盒生成完敌人会立刻 SpawnDefaultController()，Owner 当场被换成 AIController，
	 * 所以"Owner 是刷怪盒"这个判据在 possession 之后 100% 失效。
	 */
	return bSpawnedByTriggerBox;
}


void ACS_EnemyCharacter::MarkSpawnedByTriggerBox()
{
	bSpawnedByTriggerBox = true;
}

void ACS_EnemyCharacter::SetCastingSkill(bool bCasting, UAnimMontage* InCastingMontage)
{
	bIsCastingSkill = bCasting;
	// 只在开启时绑定蒙太奇；关闭时一并清空，避免留下过期引用。
	CastingMontage = bCasting ? InCastingMontage : nullptr;
}

bool ACS_EnemyCharacter::IsCastingSkill() const
{
	if (!bIsCastingSkill)
	{
		return false;
	}

	// 没绑定蒙太奇（蓝图直接调 SetCastingSkill 的情况）就只看标记本身。
	const UAnimMontage* Montage = CastingMontage.Get();
	if (!Montage)
	{
		return true;
	}

	// 保险：标记还开着，但蒙太奇已经播完 / 被顶掉 / 动画实例换了，
	// 说明这次霸体窗口已经结束，不能再挡受击。
	// 注意别把局部变量命名成 Mesh —— 会和 ACharacter::Mesh 成员同名。
	const USkeletalMeshComponent* SkeletalMesh = GetMesh();
	const UAnimInstance* AnimInstance = SkeletalMesh ? SkeletalMesh->GetAnimInstance() : nullptr;
	return AnimInstance && AnimInstance->Montage_IsPlaying(Montage);
}

void ACS_EnemyCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 保险：蓝图里的胶囊体配置可能把 Object Type 又改回 Pawn，
	// 这里运行时再强制一次，保证"只挡敌人"的物件能识别到敌人。
	// （构造函数里设过一次，但蓝图序列化后会覆盖 C++ 默认值）
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionObjectType(ECC_GameTraceChannel1);
	}

	// 能力发放和 GAS 无关，放在 ASC 判空之前绑定，
	// 免得某些没配 ASC 的小怪即使掉了能力也发不出去。
	if (HealthComponent)
	{
		HealthComponent->OnDeath.AddDynamic(this, &ACS_EnemyCharacter::HandleEnemyDeath);
	}
	
	if(!IsValid(GetAbilitySystemComponent())) return;
	
	//设置ASC的拥有者和化身
	GetAbilitySystemComponent()->InitAbilityActorInfo(this, this);
	
	//判断我这里是不是服务器，只有服务器可以赋予能力 , 下方为服务器端执行的代码
	if(!HasAuthority()) return;

	GiveStartupAbilities();
}


void ACS_EnemyCharacter::HandleEnemyDeath(AActor* DamageCauser)
{
	// 只在服务器生成：客户端自己销毁敌人时不应重复刷出掉落物。
	if (!HasAuthority())
	{
		return;
	}

	// 没配"掉什么"的敌人（小怪）直接跳过。
	// 拾取物类没配也跳过 —— 两者缺任何一个都掉不出东西。
	if (!GrantedAbility || !DeathPickupClass)
	{
		// 只配了一半的情况要报出来，否则会表现为"明明配了却不掉"，
		// 而且没有任何提示，很难查。
		if (GrantedAbility && !DeathPickupClass)
		{
			UE_LOG(LogCSAbilityGrant, Warning,
				TEXT("%s 配了 GrantedAbility（%s）但没配 DeathPickupClass，"
					 "死亡时不会掉任何拾取物。请在蓝图类默认值里指定 BP_AbilityPickup。"),
				*GetName(), *GetNameSafe(GrantedAbility.Get()));
		}
		return;
	}

	// 按伤害归因约定，DamageCauser 是玩家角色而不是控制器
	// （见 ELEMENT.md 3.4）；这里只认玩家角色，别的一律不掉。
	// 保留这个判断是有意的：被环境伤害 / 被别的怪打死不应白送能力。
	const ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(DamageCauser);
	if (!Player)
	{
		return;
	}

	SpawnDeathPickup();
}


ACS_AbilityPickup* ACS_EnemyCharacter::SpawnDeathPickup()
{
	UWorld* World = GetWorld();
	if (!World || !DeathPickupClass)
	{
		return nullptr;
	}

	// 掉落点：敌人的"脚底"再往上抬一点。
	// 胶囊原点在中心，尸体倒地后中心可能已经在水平面以下，
	// 直接用 GetActorLocation() 会让拾取盒一半埋进地板、触发区碰不到。
	FVector SpawnLocation = GetActorLocation();
	if (const UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		SpawnLocation.Z -= Capsule->GetScaledCapsuleHalfHeight();
	}
	SpawnLocation.Z += DeathPickupHeightOffset;

	// 朝向不给：拾取物自己在自转，给个零朝向最省事
	const FTransform SpawnTM(FRotator::ZeroRotator, SpawnLocation);

	// SpawnActorDeferred 不接受 FActorSpawnParameters，
	// 归属和碰撞处理都走它自己的参数列表（见下面的调用）。
	ACS_AbilityPickup* Pickup = World->SpawnActorDeferred<ACS_AbilityPickup>(
		DeathPickupClass, SpawnTM, this, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!IsValid(Pickup))
	{
		UE_LOG(LogCSAbilityGrant, Warning,
			TEXT("%s 死亡时生成掉落拾取物失败（%s）。"),
			*GetName(), *GetNameSafe(DeathPickupClass.Get()));
		return nullptr;
	}

	// 在 BeginPlay 之前把能力注入进去：一个 BP_AbilityPickup 蓝图
	// 就能服务所有敌人，掉什么由敌人自己配。
	Pickup->SetAbilityToGrant(GrantedAbility.Get());

	// 必须配对调用，否则 Actor 会停在"构造完成但未 BeginPlay"的畸形状态。
	//
	// 缩放方式要和上面 SpawnActorDeferred 保持一致：FinishSpawning 默认是
	// OverrideRootScale，会把根组件的缩放直接覆盖成 SpawnTM 的 1，
	// 蓝图里把 PickupBox 放大过的实例就会瞬间缩回原始大小。
	Pickup->FinishSpawning(SpawnTM, /*bIsDefaultTransform=*/false, /*InstanceDataCache=*/nullptr,
		ESpawnActorScaleMethod::MultiplyWithRoot);

	// 天雷之类死在半空时，生成点在脚底上方，方块会停在空中。
	// 离地够远才竖直下落，地上死亡的高度差不够，保持原地。
	Pickup->StartDropToGround(DeathPickupHeightOffset);

	UE_LOG(LogCSAbilityGrant, Log, TEXT("%s 死亡，在 %s 掉落拾取物（能力 %s）"),
		*GetName(), *SpawnLocation.ToCompactString(), *GetNameSafe(GrantedAbility.Get()));

	return Pickup;
}


void ACS_EnemyCharacter::GiveStartupAbilities()
{
	if(!IsValid(GetAbilitySystemComponent())) return;

	//循环将技能列表的每个技能 赋予Ability Ability再将技能变成能力规范的形式，最后再将修改后的形式给GAS
	bool bHasHitReact = false;
	for(const auto& Ability : StartupAbilities)
	{
		if (Ability && Ability->IsChildOf(UCS_HitReact::StaticClass()))
		{
			bHasHitReact = true;
		}
		FGameplayAbilitySpec AbilitySpec = FGameplayAbilitySpec(Ability);
		GetAbilitySystemComponent()->GiveAbility(AbilitySpec);
	}

	// 列表里没有受击技能时补上原生类。开局由 ActivateOnGiven 激活。
	// 若蓝图子类已经放进 StartupAbilities，就不再给第二次。
	if (!bHasHitReact)
	{
		GetAbilitySystemComponent()->GiveAbility(FGameplayAbilitySpec(UCS_HitReact::StaticClass()));
	}
}


void ACS_EnemyCharacter::StartKnockback(float MaxKnockDuration, bool bRequireLandingToEnd)
{
	// 如果已经在击飞状态，说明上一次没正常结束（可能 EndKnockback 没被调用）。
	// 这种情况下强制重置状态，而不是直接 return ——
	// 否则后续所有推动都会因为这条 return 被完全跳过，
	// 表现为"第一次能推，之后永远推不动"。
	if (bIsKnockedBack)
	{
		EndKnockback();
	}

	bIsKnockedBack = true;
	KnockbackStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	KnockbackMaxDuration = MaxKnockDuration;
	bRequireLandingToEndKnockback = bRequireLandingToEnd;

	// ---------- 1. 彻底停掉 AI ----------
	// 为什么要停 AI：
	//   AI 的 MoveTo 每帧都会通过 AddMovementInput 写入期望速度，
	//   CharacterMovement 再据此重算 Velocity。
	//   这会和我们的推力互相覆盖，表现为"推不动"或"推一下就停"。
	//
	// 仅靠 SetIgnoreMoveInput 有时不够（行为树可能绕过输入直接设速度），
	// 所以这里把 AI 控制器整体暂停。
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		bWasAIPausedBeforeKnockback = true;

		AI->StopMovement();                            // 清掉当前寻路
		AI->ClearFocus(EAIFocusPriority::Gameplay);    // 清除注视目标
		AI->ClearFocus(EAIFocusPriority::Move);
		AI->ClearFocus(EAIFocusPriority::LastFocusPriority);

		// 停掉行为树（BrainComponent），让它不再产生移动请求
		if (UBrainComponent* Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("Knockback"));
		}
	}

	// ---------- 2. 停止旧的速度残留 ----------
	// 注意：这里不再调用 StopMovementImmediately()。
	//   它会直接把 Velocity 清零，导致紧接着 BlastEnemy 里
	//   LaunchCharacter 设置的速度也被覆盖，表现为"敌人完全不动"。
	//   改为只清水平速度，保留垂直速度交给后续逻辑处理。
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// 记录击飞前的重力值，用于后续恢复
		SavedGravityScale = MoveComp->GravityScale;

		// 记录移动参数：推动期间会临时改写它们，结束后要还原
		SavedMaxWalkSpeed = MoveComp->MaxWalkSpeed;
		SavedGroundFriction = MoveComp->GroundFriction;
		SavedBrakingDecelerationWalking = MoveComp->BrakingDecelerationWalking;

		// 记录击飞起始高度，用于限制最大抬升高度
		KnockbackStartHeight = GetActorLocation().Z;
	}

	// ---------- 3. 让 AI 的移动输入彻底失效 ----------
	// AController::SetIgnoreMoveInput 会忽略后续的所有移动输入（包括 AI 的 MoveTo）
	if (AController* Ctrl = GetController())
	{
		Ctrl->SetIgnoreMoveInput(true);
	}

	// ---------- 4. 冻结转向 ----------
	// 光屏蔽移动输入还不够：AI 仍可能通过以下机制转身
	//   · bUseControllerDesiredRotation / bOrientRotationToMovement
	//   · AIController 的 FocusOnActor / SetFocus
	//   · 行为树里的 RotateTo
	//
	// 敌人转身时身体旋转会把正在推它的方块"挤开"，
	// 表现出"推背面推不动，必须等它转身碰到正面才生效"。
	//
	// 处理：击飞期间关闭这两种自动转向，并清除 AI 的注视目标。
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		SavedbUseControllerDesiredRotation = MoveComp->bUseControllerDesiredRotation;
		SavedbOrientRotationToMovement = MoveComp->bOrientRotationToMovement;

		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->bOrientRotationToMovement = false;
	}

	// 清除 AI 的注视目标（避免它继续对着玩家转身）
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->ClearFocus(EAIFocusPriority::Gameplay);
		AI->ClearFocus(EAIFocusPriority::Move);
		AI->ClearFocus(EAIFocusPriority::LastFocusPriority);
	}
}


void ACS_EnemyCharacter::EndKnockback()
{
	if (!bIsKnockedBack)
	{
		return;
	}

	bIsKnockedBack = false;

	// 恢复重力缩放（击飞期间可能被调整过）
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->GravityScale = SavedGravityScale;

		// 恢复转向设置（击飞期间被临时关闭）
		MoveComp->bUseControllerDesiredRotation = SavedbUseControllerDesiredRotation;
		MoveComp->bOrientRotationToMovement = SavedbOrientRotationToMovement;

		// 恢复推动期间被改写的移动参数
		MoveComp->MaxWalkSpeed = SavedMaxWalkSpeed;
		MoveComp->GroundFriction = SavedGroundFriction;
		MoveComp->BrakingDecelerationWalking = SavedBrakingDecelerationWalking;

		// 如果还悬在空中，清掉上升速度，让它自然落下
		FVector Vel = MoveComp->Velocity;
		if (Vel.Z > 0.f)
		{
			Vel.Z = 0.f;
			MoveComp->Velocity = Vel;
		}
	}

	// 清除速度覆盖
	bUseKnockbackVelocityOverride = false;
	KnockbackVelocityOverride = FVector::ZeroVector;

	// 已经死亡时不要把行为树和移动输入开回来，否则击飞超时会把尸体重新拉起来。
	if (HealthComponent && HealthComponent->IsDead())
	{
		return;
	}

	// 僵直还在时同样不要恢复：谁最后结束，谁负责把 AI / 输入恢复
	if (bIsStunned)
	{
		return;
	}

	// 恢复 AI 的移动输入
	if (AController* Ctrl = GetController())
	{
		Ctrl->SetIgnoreMoveInput(false);
	}

	// 重启 AI 行为树
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		if (bWasAIPausedBeforeKnockback)
		{
			if (UBrainComponent* Brain = AI->GetBrainComponent())
			{
				Brain->RestartLogic();
			}
			AI->SetActorTickEnabled(true);
		}
	}
}


void ACS_EnemyCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	// 落地即解除击飞锁定，AI 重新接管
	if (bIsKnockedBack)
	{
		EndKnockback();
	}
}


void ACS_EnemyCharacter::SetKnockbackVelocityOverride(const FVector& NewVelocity, bool bEnable)
{
	bUseKnockbackVelocityOverride = bEnable;
	KnockbackVelocityOverride = bEnable ? NewVelocity : FVector::ZeroVector;
}


void ACS_EnemyCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);


	// ============================================================
	//  被推动：每帧强制速度（在 Super::Tick 之后压，覆盖 CalcVelocity 的结果）
	// ============================================================
	//
	// ============ 为什么必须在 Super::Tick 之后 ============
	// CharacterMovementComponent 的 CalcVelocity 在它自己的 Tick 里执行，
	// 会把速度钳制到 MaxWalkSpeed 以内，并按 AI 的输入重算速度。
	// 如果我们在它之前写 Velocity，会被它整个覆盖掉。
	//
	// 本函数第一行就是 Super::Tick(DeltaSeconds)（已经执行完），
	// 所以在这里写 Velocity 是**最后一道写入**，不会被覆盖。
	//
	// ============ 三个必须同时满足的条件 ============
	//   ① MaxWalkSpeed 要足够大（否则下一帧 CalcVelocity 又钳回去）
	//   ② 刹车减速度要清零（否则会立刻刹停）
	//   ③ 每帧都要写（AI 每帧也在写）
	if (bUseKnockbackVelocityOverride && bIsKnockedBack)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			// ① 保证速度上限够高
			const float OverrideSpeed = KnockbackVelocityOverride.Size2D();
			if (MoveComp->MaxWalkSpeed < OverrideSpeed)
			{
				MoveComp->MaxWalkSpeed = OverrideSpeed;
			}

			// ② 去掉刹车
			MoveComp->BrakingDecelerationWalking = 0.f;
			MoveComp->GroundFriction = 0.f;

			// ③ 强制写入速度（保留垂直分量，重力正常）
			const float CurrentZ = MoveComp->Velocity.Z;
			MoveComp->Velocity = FVector(
				KnockbackVelocityOverride.X,
				KnockbackVelocityOverride.Y,
				CurrentZ);

		}
	}

	// 只在击飞状态下才需要检查
	if (!bIsKnockedBack)
	{
		return;
	}

	// ---------- 高度上限限制 ----------
	// 需求：允许向上击飞，但抬升高度不超过 2 米。
	//
	// 做法：每帧检查当前高度相对击飞起点的抬升量，
	//   一旦超过 MaxKnockbackHeight，就把向上速度清零，
	//   角色靠重力自然回落，不会继续升高。
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const float CurrentLift = GetActorLocation().Z - KnockbackStartHeight;

		if (CurrentLift > MaxKnockbackHeight)
		{
			FVector Vel = MoveComp->Velocity;

			// 只清掉向上的分量，保留下落速度（避免角色卡在空中）
			if (Vel.Z > 0.f)
			{
				Vel.Z = 0.f;
				MoveComp->Velocity = Vel;
			}
		}
	}

	// ---------- 超时保护 ----------
	// 正常情况下靠 Landed() 解除；但如果角色被卡在半空、
	// 或落到无法触发 Landed 的地方，这里兜底强制恢复。
	if (GetWorld() && (GetWorld()->GetTimeSeconds() - KnockbackStartTime) > KnockbackMaxDuration)
	{
		EndKnockback();
		return;
	}

	// ---------- 兜底落地检测 ----------
	// 只在"需要落地才解除"时才做这个检测。
	//
	// 为什么需要这个开关：
	//   方块把敌人**水平**推走时，敌人全程贴地，
	//   IsMovingOnGround() 一直为 true，
	//   会在第一帧就解除锁定，AI 立刻把速度拉回去 —— 表现为推不动。
	//   水平推的场景传 bRequireLandingToEnd = false，只靠超时解除。
	if (bRequireLandingToEndKnockback)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			if (MoveComp->IsMovingOnGround())
			{
				EndKnockback();
			}
			else if (GetWorld())
			{
				// 从胶囊体底部向下打一条短射线，判断是否已贴地
				const FVector CapsuleHalf = GetCapsuleComponent()
					? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * FVector::UpVector
					: FVector::ZeroVector;
				const FVector Start = GetActorLocation() - CapsuleHalf + FVector(0.f, 0.f, 5.f);
				const FVector End = Start - FVector(0.f, 0.f, GroundCheckDistance);

				FCollisionQueryParams Params(SCENE_QUERY_STAT(CS_EnemyGroundCheck), false, this);
				FHitResult Hit;
				const bool bGroundBelow = GetWorld()->LineTraceSingleByChannel(
					Hit, Start, End, ECC_Visibility, Params);

				// 贴地且垂直速度不再向上 -> 视为已落地，恢复 AI
				if (bGroundBelow && MoveComp->Velocity.Z <= 1.f)
				{
					EndKnockback();
				}
			}
		}
	}
}


void ACS_EnemyCharacter::ApplyStun(float Duration)
{
	(void)Duration; // 时长由 ElementComponent 的导电状态推进，这里只负责锁状态

	bIsStunned = true;

	// 击飞期间 AI / 输入已经被锁住，这里只记状态；
	// 恢复交给最后结束的那个系统（见 EndKnockback / EndStun）。
	if (bIsKnockedBack)
	{
		return;
	}

	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->StopMovement();
		AI->ClearFocus(EAIFocusPriority::Gameplay);
		AI->ClearFocus(EAIFocusPriority::Move);
		AI->ClearFocus(EAIFocusPriority::LastFocusPriority);

		if (UBrainComponent* Brain = AI->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("Stun"));
		}
	}

	// 输入锁住后，行为树即使还在跑也发不出移动指令
	if (AController* OwnerController = GetController())
	{
		OwnerController->SetIgnoreMoveInput(true);
	}

	// 僵直不干涉物理位移（击飞照常），只把当前移动停住
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}
}


void ACS_EnemyCharacter::EndStun()
{
	bIsStunned = false;

	// 击飞接管期间不要抢着恢复，等 EndKnockback 按标志位决定
	if (bIsKnockedBack)
	{
		return;
	}

	if (HealthComponent && HealthComponent->IsDead())
	{
		return;
	}

	if (AController* OwnerController = GetController())
	{
		OwnerController->SetIgnoreMoveInput(false);
	}

	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		if (UBrainComponent* Brain = AI->GetBrainComponent())
		{
			Brain->RestartLogic();
		}
	}
}

void ACS_EnemyCharacter::ReviveEnemy(const FVector& NewLocation, const FRotator& NewRotation)
{
	// ---------- 1. 血量复活 ----------
	// ResetHealth 会清 bIsDead 标记，并重新打开自动回血 Tick
	if (UCS_HealthComponent* Health = FindComponentByClass<UCS_HealthComponent>())
	{
		Health->ResetHealth();
	}

	// ---------- 1.5 清理残留的击退/僵直状态 ----------
	// 雷电方块电死敌人时会走 ApplyStun -> StartKnockback，
	// 死亡瞬间 bIsKnockedBack 还是 true，之后 EndKnockback 因为"已死亡"
	// 而跳过 AI 恢复那一段，状态就一直卡着。
	// 这里必须先清干净，否则复活后 AI/输入/减速参数都是坏的。
	//
	// 注意顺序：必须在 ResetHealth 之后调用，否则 EndKnockback 里的
	// "已死亡" 守卫会让它直接 return，等于没清。
	if (bIsKnockedBack)
	{
		EndKnockback();
	}
	bUseKnockbackVelocityOverride = false;
	KnockbackVelocityOverride = FVector::ZeroVector;

	// ---------- 2. 回到出生点 ----------
	SetActorLocationAndRotation(NewLocation, NewRotation,
		/*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);

	// ---------- 3. 恢复移动能力 ----------
	// 击退时会切到掉落/类飞行状态，死亡后又没人切回来，
	// 不还原的话敌人会悬空或不响应寻路移动。
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->SetMovementMode(MOVE_Walking);
		MoveComp->StopMovementImmediately();
		MoveComp->GravityScale = SavedGravityScale > 0.f ? SavedGravityScale : 1.f;
	}

	// ---------- 4. 恢复碰撞与可见 ----------
	// 死亡表现可能关掉了这些（例如播放倒地动画时隐藏碰撞），复活必须还原
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);

	// ---------- 5. 重启行为树 ----------
	// 这是"复活后站着不动"的根本原因：
	// 击退时调了 Brain->StopLogic()，它不会自己恢复。
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		if (UBrainComponent* Brain = AI->GetBrainComponent())
		{
			// StopLogic 之后必须用 RestartLogic 才会重新跑行为树
			Brain->RestartLogic();
		}
		AI->SetActorTickEnabled(true);
	}

	// 清掉击退状态残留，避免下一帧又被旧的推力覆盖
	bUseKnockbackVelocityOverride = false;

	// ---------- 6. 恢复受击能力 ----------
	// 这是"复活后打不死"的关键：死亡流程里若把 Actor 设成不可受伤，
	// 光 ResetHealth 复活血量是不够的——伤害在到达 HealthComponent 前就被丢弃。
	SetCanBeDamaged(true);

	UE_LOG(LogTemp, Log, TEXT("[敌人] %s 已复活并恢复 AI"), *GetName());

	// 复活后立刻打印一次状态，用来确认到底是哪一项没恢复好
	if (UCS_HealthComponent* H = FindComponentByClass<UCS_HealthComponent>())
	{
		UE_LOG(LogTemp, Log,
			TEXT("[敌人]   复活状态: 血量 %.0f/%.0f, 已死亡=%s, 碰撞=%s, 隐藏=%s, CanBeDamaged=%s"),
			H->GetHealth(), H->GetMaxHealth(),
			H->IsDead() ? TEXT("是") : TEXT("否"),
			GetActorEnableCollision() ? TEXT("开") : TEXT("关"),
			IsHidden() ? TEXT("是") : TEXT("否"),
			CanBeDamaged() ? TEXT("是") : TEXT("否"));
	}
}

// ==================== 战斗激活 ====================

bool ACS_EnemyCharacter::IsUniqueInLevel() const
{
	// 用关卡初始快照统计同类数量：只有一个的是 BOSS。
	// 和 CS_CheckpointManager 里判断永久击杀用的是同一套规则。
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->HasLevelEnemyInitStates())
		{
			int32 Count = 0;
			for (const FCSLevelEnemyInitState& Init : GI->GetLevelEnemyInitStates())
			{
				if (Init.EnemyClass && Init.EnemyClass.Get() == GetClass())
				{
					Count++;
				}
			}
			return Count == 1;
		}
	}

	return false;
}


void ACS_EnemyCharacter::EnterDormantState()
{
	if (bIsDormant)
	{
		return;
	}

	AAIController* AI = Cast<AAIController>(GetController());
	if (!AI)
	{
		// AI 控制器还没 possession 上来，等下一帧再试
		if (UWorld* World = GetWorld())
		{
			TWeakObjectPtr<ACS_EnemyCharacter> WeakThis(this);
			World->GetTimerManager().SetTimerForNextTick([WeakThis]()
			{
				if (WeakThis.IsValid())
				{
					WeakThis->EnterDormantState();
				}
			});
		}
		return;
	}

	bIsDormant = true;

	// 停掉行为树。用 UBehaviorTreeComponent::StopTree 而不是 UBrainComponent::StopLogic：
	// StopLogic 在基类里是空实现，社区大量反馈"调了没效果"，
	// 只有 BehaviorTreeComponent 上的 StopTree 才真正停。
	if (UBehaviorTreeComponent* BTComp = Cast<UBehaviorTreeComponent>(AI->GetBrainComponent()))
	{
		BTComp->StopTree(EBTStopMode::Forced);
	}

	// 清掉残留的移动意图，避免待命期间因为上一帧的 MoveTo 滑出去
	AI->StopMovement();
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	UE_LOG(LogTemp, Log, TEXT("[敌人] %s 进入待命（AI 已暂停，等待玩家进入存档点）"), *GetName());
}


void ACS_EnemyCharacter::ActivateCombat()
{
	if (!bIsDormant)
	{
		return;
	}

	bIsDormant = false;

	AAIController* AI = Cast<AAIController>(GetController());
	if (!AI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[敌人] %s 激活失败：没有 AI 控制器"), *GetName());
		return;
	}

	// 重新跑起来。StopTree 之后要显式 StartTree，否则 AI 一直保持停住状态。
	if (UBehaviorTreeComponent* BTComp = Cast<UBehaviorTreeComponent>(AI->GetBrainComponent()))
	{
		if (!BTComp->IsRunning())
		{
			BTComp->StartTree(*BTComp->GetCurrentTree());
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[敌人] %s 已激活，开始战斗"), *GetName());
}