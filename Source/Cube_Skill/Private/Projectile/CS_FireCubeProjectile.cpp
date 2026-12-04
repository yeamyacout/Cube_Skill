// Fill out your copyright notice in the Description page of Project Settings.


#include "Projectile/CS_FireCubeProjectile.h"

#include "Characters/CS_EnemyCharacter.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/ChildActorComponent.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"

DEFINE_LOG_CATEGORY_STATIC(LogCS_Fire, Log, All);


ACS_FireCubeProjectile::ACS_FireCubeProjectile()
{
	// 红色：代表火焰
	CubeColor = FLinearColor(1.f, 0.15f, 0.05f, 1.f);

	// 火焰方块不推敌、不进入模拟物理（FIRE_CUBE.md 的两个固定开关）
	bEnablePhysicsOnImpact = false;
	bEnableEnemyKnockback = false;

	// 撞到任何物体（墙 / 道具 / 敌人身体）立刻收回；只认方块本体的碰撞，
	// 火舌命中不触发收回。
	bRecallOnAnyImpact = true;

	// 碰撞必须开着，否则撞墙/撞敌人都不会有命中事件
	bEnableCollisionDetection = true;

	// 火焰的判定只由火舌负责：关掉基类检测，避免“飞过就挂火”
	bEnableBaseEnemyDetection = false;
}


void ACS_FireCubeProjectile::BeginPlay()
{
	// 蓝图里可能残留旧默认值，运行时再强制一次，保证行为与文档一致
	bEnablePhysicsOnImpact = false;
	bEnableEnemyKnockback = false;
	bEnableBaseEnemyDetection = false;

	// 撞任何物体立刻收回：依赖本体碰撞，所以碰撞检测必须开
	bEnableCollisionDetection = true;
	bRecallOnAnyImpact = true;

	// 需求：飞回来的时候也要喷火；火舌会一直喷到收回时 StopFlame。
	bSprayWhileReturning = true;

	// 基类默认在 250cm 处就销毁；这里压到 1cm，
	// 让火焰方块自己接管“到达玩家附近”的检测（见 CheckRecallHide）。
	RecallAcceptRadius = 1.f;

	Super::BeginPlay();

	// 整个方块转到当前翻转姿态；挂载的火舌跟着一起转
	ApplyFlipRotation();

	OnStateChanged.AddDynamic(this, &ACS_FireCubeProjectile::HandleStateChanged);

	AcquireFlameTongues();

	// 需要每帧检查方块朝向是否变化，变了就重新摆火舌
	SetActorTickEnabled(true);

	UE_LOG(LogCS_Fire, Log,
		TEXT("[火焰] BeginPlay：碰撞=%d 任何碰撞即回收=%d 碰撞组件状态=%d"),
		bEnableCollisionDetection ? 1 : 0,
		bRecallOnAnyImpact ? 1 : 0,
		CollisionComponent ? (int32)CollisionComponent->GetCollisionEnabled() : -1);
}


void ACS_FireCubeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 方块朝向变了就重新对齐火舌。
	// 玩家飞行中旋转方块、或视角俯仰变化都会改变朝向，
	// 若不重新摆，火舌会停留在旧方向（表现为"喷火方向不对"）。
	const FQuat CurrentQuat = GetActorQuat();
	if (CurrentQuat.Equals(LastTongueOrientation, 0.01f))
	{
		return;
	}

	LastTongueOrientation = CurrentQuat;
	RepositionFlameTongues();
}


void ACS_FireCubeProjectile::RepositionFlameTongues()
{
	// 两侧火舌分别朝方块的两个面：用当前朝向重新算轴线
	FVector Axis = FVector::ZeroVector;

	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(GetOwner()))
	{
		if (IsValid(Player->CubeDisplayMesh))
		{
			Axis = Player->CubeDisplayMesh->GetComponentQuat().GetUpVector();
		}
	}

	if (Axis.IsNearlyZero())
	{
		Axis = GetActorUpVector();
	}

	Axis.Z = 0.f;
	Axis = Axis.GetSafeNormal();
	if (Axis.IsNearlyZero())
	{
		Axis = GetActorForwardVector();
		Axis.Z = 0.f;
		Axis = Axis.GetSafeNormal();
	}

	const float HalfCube = FlameMuzzleOffset > 0.f
		? FlameMuzzleOffset
		: 75.f;

	// A 朝 Axis，B 朝 -Axis，与首次生成时一致
	if (IsValid(FlameTongueA))
	{
		FlameTongueA->SetActorLocation(GetActorLocation() + Axis * HalfCube);
		FlameTongueA->SetActorRotation(FRotationMatrix::MakeFromX(Axis).Rotator());
	}

	if (IsValid(FlameTongueB))
	{
		FlameTongueB->SetActorLocation(GetActorLocation() - Axis * HalfCube);
		FlameTongueB->SetActorRotation(FRotationMatrix::MakeFromX(-Axis).Rotator());
	}
}


void ACS_FireCubeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RecallHideCheckTimerHandle);
		World->GetTimerManager().ClearTimer(RecallHideTimerHandle);
	}

	DestroyFlameTongues();

	Super::EndPlay(EndPlayReason);
}


FVector ACS_FireCubeProjectile::GetFireAxis() const
{
	// 旋转数据层 / 控制器给了覆盖值就用覆盖值
	if (!FireAxisOverride.IsNearlyZero())
	{
		return FireAxisOverride.GetSafeNormal();
	}

	// 当前翻转方向：从玩家角色身上的旋转组件读「上下」面组所在轴
	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(GetOwner()))
	{
		UCS_CubeRotationComponent* Rotation = Player->CubeRotation;
		if (!Rotation)
		{
			Rotation = Player->FindComponentByClass<UCS_CubeRotationComponent>();
		}

		if (Rotation)
		{
			return Rotation->GetFaceForward(ECS_CubeFaceGroup::UpDown);
		}
	}

	// 兜底：取方块世界 +Z 的主轴，保证结果一定是 ±X / ±Y / ±Z
	const FVector Up = GetActorUpVector();
	if (Up.IsNearlyZero())
	{
		return FVector::UpVector;
	}

	const FVector Abs = Up.GetAbs();
	if (Abs.Z >= Abs.X && Abs.Z >= Abs.Y)
	{
		return FVector(0.f, 0.f, FMath::Sign(Up.Z));
	}
	if (Abs.X >= Abs.Y)
	{
		return FVector(FMath::Sign(Up.X), 0.f, 0.f);
	}
	return FVector(0.f, FMath::Sign(Up.Y), 0.f);
}


void ACS_FireCubeProjectile::SetFireAxisOverride(const FVector& InAxis)
{
	FireAxisOverride = InAxis.GetSafeNormal();
	if (FireAxisOverride.IsNearlyZero())
	{
		return;
	}

	// 不单独改火舌方向：把整个方块旋转到该轴，挂载的火舌自然跟着转
	const FVector CurrentUp = GetActorUpVector().GetSafeNormal();
	if (CurrentUp.IsNearlyZero())
	{
		return;
	}

	const FQuat Delta = FQuat::FindBetweenNormals(CurrentUp, FireAxisOverride);
	SetActorRotation((Delta * GetActorQuat()).GetNormalized());
}


void ACS_FireCubeProjectile::ApplyFlipRotation()
{
	// 和自然方块 ApplyHandCubeRotation 保持同一套逻辑：
	// 保留发射时由相机/玩家决定的世界朝向，再叠加手上方块的翻转。
	// 这样既不会丢掉“玩家基准”，又能让面朝方向和显示方块对应。
	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(GetOwner()))
	{
		FQuat TargetQuat = FQuat::Identity;
		bool bHasTarget = false;

		if (IsValid(Player->CubeDisplayMesh))
		{
			TargetQuat = Player->CubeDisplayMesh->GetComponentQuat();
			bHasTarget = true;
		}
		else
		{
			UCS_CubeRotationComponent* Rotation = Player->CubeRotation;
			if (!Rotation)
			{
				Rotation = Player->FindComponentByClass<UCS_CubeRotationComponent>();
			}

			if (Rotation)
			{
				TargetQuat = Rotation->GetDisplayQuat();
				bHasTarget = true;
			}
		}

		if (bHasTarget)
		{
			// 把俯仰与翻滚清零，只保留水平朝向。
			// 原因：显示方块的朝向带着相机的上下俯仰，
			// 直接套到飞行中的方块上会变成"斜着飞"。
			// 飞行方向由 ProjectileMovement 决定，方块只是视觉载体，
			// 保持水平才符合"方块沿地面平移"的观感。
			FRotator Flat = TargetQuat.Rotator();
			Flat.Pitch = 0.f;
			Flat.Roll = 0.f;

			SetActorRotation(Flat);
		}
	}
}


bool ACS_FireCubeProjectile::IsSpraying() const
{
	return (FlameTongueA && FlameTongueA->IsFlameActive())
		|| (FlameTongueB && FlameTongueB->IsFlameActive());
}


void ACS_FireCubeProjectile::AcquireFlameTongues()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 火舌喷射方向 = 方块上轴在水平面上的投影。
	//
	// 方块本身的俯仰已在 ApplyFlipRotation 里清零，上轴恒为世界竖直方向，
	// 单靠 GetActorUpVector() 无法得到喷射方向。
	// 于是改用"玩家视角下该面的朝向"决定水平方向：
	//   玩家旋转手中方块 → 哪个面朝前 → 火舌就从那面水平喷出。
	FVector Axis = FVector::ZeroVector;

	// 优先沿用玩家显示方块当前的上轴（它包含了翻转结果与相机朝向）
	if (ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(GetOwner()))
	{
		if (IsValid(Player->CubeDisplayMesh))
		{
			Axis = Player->CubeDisplayMesh->GetComponentQuat().GetUpVector();
		}
	}

	// 兜底：用已生成的方块自身朝向
	if (Axis.IsNearlyZero())
	{
		Axis = GetActorUpVector();
	}

	// 压到水平面：只保留 XY，并归一化
	Axis.Z = 0.f;
	Axis = Axis.GetSafeNormal();

	// 退化时（上轴恰好竖直）退回方块正前方
	if (Axis.IsNearlyZero())
	{
		Axis = GetActorForwardVector();
		Axis.Z = 0.f;
		Axis = Axis.GetSafeNormal();
	}

	const float MuzzleOffset = FlameMuzzleOffset > 0.f
		? FlameMuzzleOffset
		: FMath::Max(1.f, CubeSize * 0.5f);

	// 先在 BP 里找已经挂好的火舌，找不到才 Spawn
	TArray<ACS_FlameTongue*> Attached;
	FindAttachedFlameTongues(Attached);

	FlameTongueA = Attached.IsValidIndex(0) ? Attached[0] : nullptr;
	FlameTongueB = Attached.IsValidIndex(1) ? Attached[1] : nullptr;
	bFlameTongueSpawnedA = false;
	bFlameTongueSpawnedB = false;

	// 挂载的火舌：位置、朝向都保留 BP 里的，不再单独改方向。
	// 整个方块旋转时，它们自然跟着转。
	if (FlameTongueA)
	{
		SetupFlameTongue(FlameTongueA, FlameTongueA->GetActorForwardVector(), false);
	}
	if (FlameTongueB)
	{
		SetupFlameTongue(FlameTongueB, FlameTongueB->GetActorForwardVector(), false);
	}

	// 挂载数量不足时，才 Spawn 兜底
	if (!FlameTongueA)
	{
		FlameTongueA = SpawnFlameTongue(Axis, MuzzleOffset);
		bFlameTongueSpawnedA = (FlameTongueA != nullptr);
		SetupFlameTongue(FlameTongueA, Axis, true);
	}

	if (!FlameTongueB)
	{
		FlameTongueB = SpawnFlameTongue(-Axis, MuzzleOffset);
		bFlameTongueSpawnedB = (FlameTongueB != nullptr);
		SetupFlameTongue(FlameTongueB, -Axis, true);
	}

	if (FlameTongueA || FlameTongueB)
	{
		OnFireSprayStarted.Broadcast();
	}
}


void ACS_FireCubeProjectile::FindAttachedFlameTongues(TArray<ACS_FlameTongue*>& OutTongues) const
{
	OutTongues.Reset();

	// 路径 1：BP 里用 ChildActorComponent 挂的
	TArray<UChildActorComponent*> ChildComponents;
	GetComponents<UChildActorComponent>(ChildComponents);
	for (UChildActorComponent* Component : ChildComponents)
	{
		if (!Component)
		{
			continue;
		}

		if (ACS_FlameTongue* Tongue = Cast<ACS_FlameTongue>(Component->GetChildActor()))
		{
			OutTongues.AddUnique(Tongue);
		}
	}

	// 路径 2：直接 Attach 到方块上的 Actor
	TArray<AActor*> AttachedActors;
	GetAttachedActors(AttachedActors);
	for (AActor* Actor : AttachedActors)
	{
		if (ACS_FlameTongue* Tongue = Cast<ACS_FlameTongue>(Actor))
		{
			OutTongues.AddUnique(Tongue);
		}
	}
}


ACS_FlameTongue* ACS_FireCubeProjectile::SpawnFlameTongue(const FVector& Direction, float MuzzleOffset)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	UClass* ClassToSpawn = FlameTongueClass.Get()
		? FlameTongueClass.Get()
		: ACS_FlameTongue::StaticClass();

	const FVector SpawnLocation = GetActorLocation() + Direction * MuzzleOffset;
	const FRotator SpawnRotation = FRotationMatrix::MakeFromX(Direction).Rotator();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = GetInstigator();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_FlameTongue* Tongue = World->SpawnActor<ACS_FlameTongue>(
		ClassToSpawn, SpawnLocation, SpawnRotation, SpawnParams);
	if (!Tongue)
	{
		return nullptr;
	}

	Tongue->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	return Tongue;
}


void ACS_FireCubeProjectile::SetupFlameTongue(ACS_FlameTongue* Tongue, const FVector& Direction, bool bApplyDirection)
{
	if (!Tongue)
	{
		return;
	}

	// 挂载的火舌 bApplyDirection=false：只初始化参数，不覆盖 BP 朝向；
	// 位置也不动，整个方块旋转时它们跟着转。
	Tongue->InitFlameTongue(this, GetInstigatorController(), Direction, FlameSettings, bApplyDirection);

	// 伤害交给方块统一管线条结算，火舌只负责检测与广播
	Tongue->SetApplyDamageDirectly(false);

	Tongue->OnFlameHit.AddDynamic(this, &ACS_FireCubeProjectile::HandleFlameHit);
	Tongue->StartFlame();
}


void ACS_FireCubeProjectile::HandleStateChanged()
{
	UE_LOG(LogCS_Fire, Log, TEXT("[火焰] 状态 → %d"), (int32)State);

	if (State == ECSProjectileState::Recalled)
	{
		StopRecallHideCheck();
		StopSpray();
		return;
	}

	if (State == ECSProjectileState::Returning)
	{
		StartRecallHideCheck();

		// bSprayWhileReturning 关闭时，才在进入 Returning 的瞬间停火
		if (!bSprayWhileReturning)
		{
			StopSpray();
		}
	}
}


void ACS_FireCubeProjectile::StartRecallHideCheck()
{
	bRecallHideStarted = false;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		RecallHideCheckTimerHandle, this, &ACS_FireCubeProjectile::CheckRecallHide,
		FMath::Max(0.005f, RecallHideCheckInterval), true);

	// 立刻检测一次
	CheckRecallHide();
}


void ACS_FireCubeProjectile::StopRecallHideCheck()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RecallHideCheckTimerHandle);
	}
}


void ACS_FireCubeProjectile::CheckRecallHide()
{
	if (bRecallHideStarted)
	{
		return;
	}

	AActor* Target = GetOwner();
	UWorld* World = GetWorld();
	if (!Target || !World)
	{
		return;
	}

	// 和基类一样用水平距离：贴墙/高低差时 3D 距离可能永远到不了
	const FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	const float Dist2D = FVector(ToTarget.X, ToTarget.Y, 0.f).Size();
	if (Dist2D > RecallHideTriggerRadius)
	{
		return;
	}

	bRecallHideStarted = true;
	StopRecallHideCheck();

	// 整个方块（连着火舌 / 粒子）一起沉到地下，
	// 玩家就看不到粒子因为父物体被销毁而瞬间消失的那一下
	const FVector HiddenLocation = GetActorLocation() + FVector(0.f, 0.f, -FMath::Abs(RecallHideDepth));
	SetActorLocation(HiddenLocation, false, nullptr, ETeleportType::TeleportPhysics);

	// 地下没有敌人，停掉判定；粒子已经在屏幕外
	StopSpray();

	World->GetTimerManager().SetTimer(
		RecallHideTimerHandle, this, &ACS_FireCubeProjectile::FinishRecallAfterHide,
		FMath::Max(0.f, RecallHideDelay), false);
}


void ACS_FireCubeProjectile::FinishRecallAfterHide()
{
	// 与基类到达玩家后的默认行为一致：标记已回收并销毁
	bIsReturning = false;
	SetState(ECSProjectileState::Recalled);
	Destroy();
}


void ACS_FireCubeProjectile::HandleFlameHit(ACS_EnemyCharacter* Enemy, bool bFirstHit, float Damage)
{
	if (!Enemy)
	{
		return;
	}

	OnFireHit.Broadcast(Enemy, bFirstHit, Damage);
	OnEmberAttached.Broadcast(Enemy, bFirstHit);

	// 火舌只上报，真正结算走统一管线（玩家归因 + 属性挂载）
	ApplyElementalDamage(MakeElementHit(Enemy, Damage, CSElementTags::Fire()));
}


void ACS_FireCubeProjectile::StopSpray()
{
	if (FlameTongueA)
	{
		FlameTongueA->StopFlame();
	}
	if (FlameTongueB)
	{
		FlameTongueB->StopFlame();
	}
}


void ACS_FireCubeProjectile::DestroyFlameTongues()
{
	// 挂载的火舌属于 ChildActorComponent，不能手动 Destroy，否则组件会留下空引用；
	// 只停火，等方块销毁时由组件一起销毁。
	if (FlameTongueA)
	{
		FlameTongueA->StopFlame();
		if (bFlameTongueSpawnedA)
		{
			FlameTongueA->Destroy();
		}
		FlameTongueA = nullptr;
		bFlameTongueSpawnedA = false;
	}

	if (FlameTongueB)
	{
		FlameTongueB->StopFlame();
		if (bFlameTongueSpawnedB)
		{
			FlameTongueB->Destroy();
		}
		FlameTongueB = nullptr;
		bFlameTongueSpawnedB = false;
	}
}
