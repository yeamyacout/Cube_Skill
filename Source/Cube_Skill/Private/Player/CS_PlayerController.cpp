// Fill out your copyright notice in the Description page of Project Settings.


#include "Cube_Skill/Public/Player/CS_PlayerController.h"

#include "Characters/CS_PlayerCharacter.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"
#include "HAL/PlatformTime.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Projectile/CS_CubeProjectile.h"
#include "Projectile/CS_NatureCubeProjectile.h"
#include "Characters/CS_EnemyCharacter.h"
#include "Engine/World.h"
#include "Components/CS_CubeRotationComponent.h"
#include "Components/CS_HealthComponent.h"
#include "Components/CS_AbilityCollectionComponent.h"
#include "Ability/CS_CubeAbilityDataAsset.h"
#include "Components/InputComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/Engine.h"
#include "UObject/UObjectIterator.h"
#include "UI/CS_PauseMenuWidget.h"
#include "UI/CS_HelpWidget.h"
#include "UI/CS_VictoryWidget.h"
#include "UI/CS_AbilityTipWidget.h"
#include "Player/CS_GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/Application/SlateApplication.h"
#include "TimerManager.h"

namespace
{
	bool IsLocalPlayerNatureRooted(const APlayerController* Controller)
	{
		const ACS_PlayerCharacter* Player = Controller
			? Cast<ACS_PlayerCharacter>(Controller->GetPawn())
			: nullptr;
		return Player && Player->IsNatureRooted();
	}

	/**
	 * 调试用：在已加载的能力资产里按槽位找一个
	 *
	 * 跳过 CDO / 原型对象：它们是类默认值，没有真实配置。
	 * 只找到"已加载"的资产——DA 一般被玩家组件或敌人引用，进 PIE 时就已加载。
	 */
	UCS_CubeAbilityDataAsset* FindLoadedAbilityBySlot(int32 SlotIndex)
	{
		for (TObjectIterator<UCS_CubeAbilityDataAsset> It; It; ++It)
		{
			if (It->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				continue;
			}

			if (It->GetSlotIndex() == SlotIndex)
			{
				return *It;
			}
		}

		return nullptr;
	}
}

void ACS_PlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// 只对本机控制器生效：输入模式是视口（Slate）层的东西，服务器端没有意义。
	if (!IsLocalController())
	{
		return;
	}

	// 主菜单在 CS_MainMenuPlayerController::CreateMenuWidget 里调过
	// SetInputMode(FInputModeUIOnly)。它的 ApplyInputMode 除了给 UI 焦点，
	// 还会把 GameViewportClient 的 bIgnoreInput 置为 true。
	//
	// bIgnoreInput 只有 FInputModeGameOnly / FInputModeGameAndUI 才会清掉，
	// 而 GameViewportClient 由 GameInstance 持有，OpenLevel 换关卡时不会重建。
	// 结果就是从主菜单进关卡后，UGameViewportClient::InputKey 会在
	// 把事件交给 Enhanced Input 之前直接 return —— 键盘、鼠标、手柄全部失效。
	//
	// 所以在每次夺舍时显式切回 GameOnly，把标记复位。
	// 放在 OnPossess 而不是 BeginPlay：复活重建 Pawn 时也会走这里。
	SetInputMode(FInputModeGameOnly());
	SetShowMouseCursor(false);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 输入模式已复位为 GameOnly（清除主菜单的 UIOnly）"));
}

void ACS_PlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
	if (IsValid(InputSubsystem))
	{
		for (UInputMappingContext* InputMappingContext : InputMappingContexts)
		{
			InputSubsystem->AddMappingContext(InputMappingContext , 0);
		}
	}
	
	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent);
	if (!IsValid(EnhancedInputComponent)) return;
	
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Triggered, this, &ACS_PlayerController::Jump);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACS_PlayerController::Stopjump);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ACS_PlayerController::Move);
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this,&ACS_PlayerController::Look);
	
	// 方块切换：用 Started 保证按一次只触发一次
	// （Triggered 按住期间每帧都会触发，会导致反复切换）
	EnhancedInputComponent->BindAction(FireCubeAction, ETriggerEvent::Started, this, &ACS_PlayerController::SelectType1);
	EnhancedInputComponent->BindAction(LightCubeAction, ETriggerEvent::Started, this, &ACS_PlayerController::SelectType2);
	EnhancedInputComponent->BindAction(NatchCubeAction, ETriggerEvent::Started, this, &ACS_PlayerController::SelectType3);
	EnhancedInputComponent->BindAction(BeginCubeAction, ETriggerEvent::Started, this, &ACS_PlayerController::ToggleDefaultProjectile);

	// F 键：瞬移到雷电方块位置
	EnhancedInputComponent->BindAction(TeleportAction, ETriggerEvent::Started, this, &ACS_PlayerController::Teleport);
	
	// 左键发射：必须用 Started 而不是 Triggered。
	//   Triggered：按住期间每帧都触发 -> 一次点击可能连发多颗
	//   Started  ：只在按下的瞬间触发一次 -> 正好符合"点一下扔一个"
	EnhancedInputComponent->BindAction(PrimaryAction, ETriggerEvent::Started, this, &ACS_PlayerController::Primary);

	// 调试：K 键自杀，用来验证读档点复活流程
	// 用最原始的按键绑定（不走 Enhanced Input），这样不需要额外建 IA 资产
	if (UInputComponent* RawInput = InputComponent)
	{
		RawInput->BindKey(EKeys::K, IE_Pressed, this, &ACS_PlayerController::DebugKillPlayer);

		// 提示类界面统一用 P 关闭（见 HandleHelpAction），
		// 这里不再单独绑 Tab：多一个关闭键只会让玩家记两套。
	}

	// ---------- 方块翻转 ----------
	// IA 资产路径写死只是兜底：蓝图里配了 FlipRightAction / FlipForwardAction 就以蓝图为准。
	if (!IsValid(FlipRightAction))
	{
		FlipRightAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Player/Input/IA_FlipRight.IA_FlipRight"));
	}
	if (!IsValid(FlipForwardAction))
	{
		FlipForwardAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Player/Input/IA_FlipForward.IA_FlipForward"));
	}

	if (IsValid(FlipRightAction))
	{
		EnhancedInputComponent->BindAction(FlipRightAction, ETriggerEvent::Started, this, &ACS_PlayerController::FlipRight);
	}
	if (IsValid(FlipForwardAction))
	{
		EnhancedInputComponent->BindAction(FlipForwardAction, ETriggerEvent::Started, this, &ACS_PlayerController::FlipForward);
	}

	// 调试键：G/H/J/B/L/U/I/O，开发期直接验证能力解锁 / Gem 显隐 / UI 旋转
	// P 已经从调试键让给"帮助界面"，能力状态打印改到分号
	BindAbilityDebugKeys(InputComponent);

	// ---------- 暂停键（ESC） ----------
	SetupPauseInput(EnhancedInputComponent);

	// ---------- 帮助键（P） ----------
	SetupHelpInput(EnhancedInputComponent);
}


void ACS_PlayerController::SelectProjectileType(int32 Index)
{
	// 优先交给能力组件：解锁与否由它判定，未解锁的槽直接忽略。
	if (UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		Collection->SelectSlot(Index);
		return;
	}

	// 角色没挂组件：退回旧的固定数组行为，保证已有蓝图和测试场景不受影响。
	if (SwitchableProjectiles.IsValidIndex(Index))
	{
		CurrentProjectileIndex = Index;
		LastSpecialProjectileIndex = Index;
		bUsingDefaultProjectile = false;
	}
}


void ACS_PlayerController::ToggleDefaultProjectile()
{
	// 有组件时，"基础方块 ↔ 上次选中的属性槽"由组件维护，控制器只转发。
	if (UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		Collection->ToggleDefault();
		return;
	}

	// 旧路径：在「初始方块」与「上次特殊方块」之间来回切换
	if (bUsingDefaultProjectile)
	{
		// 当前是初始方块 -> 切回上次的特殊方块
		if (SwitchableProjectiles.IsValidIndex(LastSpecialProjectileIndex))
		{
			CurrentProjectileIndex = LastSpecialProjectileIndex;
			bUsingDefaultProjectile = false;
		}
	}
	else
	{
		// 当前是特殊方块 -> 切回初始方块
		LastSpecialProjectileIndex = CurrentProjectileIndex;
		CurrentProjectileIndex = -1;
		bUsingDefaultProjectile = true;
	}
}


void ACS_PlayerController::DebugKillPlayer()
{
	APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		return;
	}

	UCS_HealthComponent* Health = MyPawn->FindComponentByClass<UCS_HealthComponent>();
	if (!Health)
	{
		UE_LOG(LogTemp, Warning, TEXT("[调试] 玩家没有 HealthComponent，无法自杀"));
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[调试] 手动杀死玩家（K 键），当前血量 %.1f / %.1f"),
		Health->GetHealth(), Health->GetMaxHealth());

	// 直接走 HealthComponent 的 ApplyDamage，绕开 Actor 层的 bCanBeDamaged / 伤害过滤，
	// 保证一定能打死（调试用途，不需要走正常伤害管线）
	Health->ApplyDamage(Health->GetMaxHealth() * 10.f, MyPawn);

	UE_LOG(LogTemp, Log, TEXT("[调试] 伤害后血量 %.1f，已死亡 = %s"),
		Health->GetHealth(), Health->IsDead() ? TEXT("是") : TEXT("否"));
}


void ACS_PlayerController::Teleport()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}

	// F 键：仅当场上方块是雷电方块时生效
	ACS_CubeProjectile* Cube = ActiveProjectile.Get();
	if (!IsValid(Cube) || !Cube->SupportsTeleport())
	{
		return;
	}

	// 调用方块的瞬移逻辑（内部会处理路径闪电、路径伤害和玩家位移）
	Cube->ExecuteTeleport();
}


void ACS_PlayerController::SelectType1()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}
	SelectProjectileType(0);
}

void ACS_PlayerController::SelectType2()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}
	SelectProjectileType(1);
}

void ACS_PlayerController::SelectType3()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}
	SelectProjectileType(2);
}


TSubclassOf<ACS_CubeProjectile> ACS_PlayerController::GetActiveProjectileClass() const
{
	// 有组件时：选中了属性能力就用它配的类；没选中说明是基础白方块。
	if (const UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		const TSubclassOf<ACS_CubeProjectile> SelectedClass = Collection->GetSelectedProjectileClass();
		if (SelectedClass)
		{
			return SelectedClass;
		}

		if (DefaultProjectileClass)
		{
			return DefaultProjectileClass;
		}
		return ProjectileClass;
	}

	// ---------- 没挂组件：旧逻辑原样保留 ----------

	// 初始方块状态：用 DefaultProjectileClass（白色）
	if (bUsingDefaultProjectile)
	{
		if (DefaultProjectileClass)
		{
			return DefaultProjectileClass;
		}
		return ProjectileClass;
	}

	// 特殊方块：用切换列表
	if (SwitchableProjectiles.IsValidIndex(CurrentProjectileIndex))
	{
		if (UClass* Cls = SwitchableProjectiles[CurrentProjectileIndex])
		{
			return Cls;
		}
	}
	return ProjectileClass;
}


int32 ACS_PlayerController::GetCurrentProjectileIndex() const
{
	if (const UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		return Collection->GetSelectedSlotIndex();
	}
	return CurrentProjectileIndex;
}


bool ACS_PlayerController::IsUsingDefaultProjectile() const
{
	if (const UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		return Collection->GetSelectedSlotIndex() < 0;
	}
	return bUsingDefaultProjectile;
}


UCS_AbilityCollectionComponent* ACS_PlayerController::GetAbilityCollection() const
{
	// 组件挂在角色身上（蓝图里 Add Component），控制器只按类型取用。
	// 没挂时返回空：按键会退回旧数组逻辑，这是预期行为，不是错误。
	const APawn* ControlledPawn = GetPawn();
	return ControlledPawn ? ControlledPawn->FindComponentByClass<UCS_AbilityCollectionComponent>() : nullptr;
}


// ==================== 调试键（G/H/J/B/L/U/I/O/;） ====================

void ACS_PlayerController::BindAbilityDebugKeys(UInputComponent* InInputComponent)
{
	if (!InInputComponent)
	{
		return;
	}

	// 调试键：G/H/J 解锁 1/2/3，B 全解锁，L 重置，U/I/O 预览旋转，分号打印状态
	// 注意：K 已被上面的"手动杀死玩家"占用，P 已被帮助界面占用，这两个键不能再碰
	InInputComponent->BindKey(EKeys::G, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::H, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::J, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::B, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::L, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::U, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::I, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::O, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
	InInputComponent->BindKey(EKeys::Semicolon, IE_Pressed, this, &ACS_PlayerController::HandleAbilityDebugKey);
}


void ACS_PlayerController::HandleAbilityDebugKey(FKey Key)
{
	// 右手区块：G/H/J 解锁单个槽，B 全解锁，L 重置；U/I/O 只转 UI，分号打印状态
	if (Key == EKeys::G)
	{
		DebugUnlockAbilitySlot(0);
	}
	else if (Key == EKeys::H)
	{
		DebugUnlockAbilitySlot(1);
	}
	else if (Key == EKeys::J)
	{
		DebugUnlockAbilitySlot(2);
	}
	else if (Key == EKeys::B)
	{
		DebugUnlockAllAbilities();
	}
	else if (Key == EKeys::L)
	{
		DebugResetAbilities();
	}
	else if (Key == EKeys::U)
	{
		DebugPreviewAbilitySlot(0);
	}
	else if (Key == EKeys::I)
	{
		DebugPreviewAbilitySlot(1);
	}
	else if (Key == EKeys::O)
	{
		DebugPreviewAbilitySlot(2);
	}
	else if (Key == EKeys::Semicolon)
	{
		DebugPrintAbilityState();
	}
}


void ACS_PlayerController::DebugUnlockAbilitySlot(int32 SlotIndex)
{
	UCS_AbilityCollectionComponent* Collection = GetAbilityCollection();
	if (!Collection)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CS|Debug] 角色上没有能力集合组件，G/H/J/B 无效。"));
		return;
	}

	// 编号 1/2/3：数组下标 = 编号 - 1，和数字键完全对齐
	const int32 AbilityNumber = SlotIndex + 1;

	// 1) 优先用组件上配的 StartingAbilities：第 N 项就是 N 号能力
	UCS_CubeAbilityDataAsset* Ability = nullptr;
	if (Collection->StartingAbilities.IsValidIndex(SlotIndex))
	{
		Ability = Collection->StartingAbilities[SlotIndex].Get();
	}

	// 2) 没配就扫描已加载的同号资产
	if (!IsValid(Ability))
	{
		Ability = FindLoadedAbilityBySlot(SlotIndex);
	}

	// 3) 还是没有：用代码内置的默认能力兜底，保证零配置下调试键也能用
	const bool bUsedDebugAsset = !IsValid(Ability);
	if (bUsedDebugAsset)
	{
		Ability = UCS_CubeAbilityDataAsset::CreateDefaultAbility(this, AbilityNumber);
	}

	if (!IsValid(Ability))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[CS|Debug] %d 号能力既没有配 DA，也造不出默认资产，解锁失败。"), AbilityNumber);
		return;
	}

	// 解锁会自动选中该能力（组件里的规则），这里不用再手动选
	Collection->GrantAbilityByNumber(AbilityNumber, Ability);

	UE_LOG(LogTemp, Log, TEXT("[CS|Debug] 解锁 %d 号：%s（%s，已自动选中）"),
		AbilityNumber, *GetNameSafe(Ability), bUsedDebugAsset ? TEXT("内置默认能力") : TEXT("项目资产"));
}


void ACS_PlayerController::DebugUnlockAllAbilities()
{
	for (int32 Index = 0; Index < 3; ++Index)
	{
		DebugUnlockAbilitySlot(Index);
	}
}


void ACS_PlayerController::DebugResetAbilities()
{
	if (UCS_AbilityCollectionComponent* Collection = GetAbilityCollection())
	{
		Collection->ResetAbilities();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[CS|Debug] 角色上没有能力集合组件，L 无效。"));
	}
}


void ACS_PlayerController::DebugPreviewAbilitySlot(int32 SlotIndex)
{
	// 注意：局部变量不能叫 Player —— APlayerController 有个同名成员（UPlayer），
	// UE 把 C4458（局部变量遮蔽成员）当错误处理。
	if (ACS_PlayerCharacter* PlayerCharacter = Cast<ACS_PlayerCharacter>(GetPawn()))
	{
		// 不看解锁状态，单纯验证旋转动画与角度对不对
		PlayerCharacter->ApplyAbilityVisualSlot(SlotIndex, /*bInstant=*/false);
	}
}


void ACS_PlayerController::DebugPrintAbilityState()
{
	const UCS_AbilityCollectionComponent* Collection = GetAbilityCollection();

	FString Msg;
	if (!Collection)
	{
		Msg = TEXT("没有能力集合组件");
	}
	else
	{
		for (int32 Index = 0; Index < Collection->GetSlotCount(); ++Index)
		{
			const UCS_CubeAbilityDataAsset* Ability = Collection->GetAbilityInSlot(Index);
			if (IsValid(Ability))
			{
				const FString TagText = Ability->AbilityTag.IsValid()
					? Ability->AbilityTag.ToString()
					: GetNameSafe(Ability);
				Msg += FString::Printf(TEXT("[%d]%s "), Index + 1, *TagText);
			}
			else
			{
				Msg += FString::Printf(TEXT("[%d]锁 "), Index + 1);
			}
		}

		Msg += FString::Printf(TEXT("选中=%d"), Collection->GetSelectedSlotIndex());
	}

	UE_LOG(LogTemp, Log, TEXT("[CS|Debug] 能力状态：%s"), *Msg);

	if (GEngine)
	{
		// 固定 key + 覆盖刷新：连按不会在屏幕上堆一串
		GEngine->AddOnScreenDebugMessage(0x5158, 5.f, FColor::Cyan, FString::Printf(TEXT("能力：%s"), *Msg));
	}
}

void ACS_PlayerController::Jump()
{
	if (!IsValid(GetCharacter()) || IsLocalPlayerNatureRooted(this))
	{
		return;
	}
	
	GetCharacter()->Jump();
}

void ACS_PlayerController::Stopjump()
{
	if (!IsValid(GetCharacter())) return;
	
	GetCharacter()->StopJumping();
}

void ACS_PlayerController::Move(const FInputActionValue& Value)
{
	if (!IsValid(GetPawn()) || IsLocalPlayerNatureRooted(this))
	{
		return;
	}
	
	const FVector2D MovementVector = Value.Get<FVector2D>();
	
	const FRotator YawRotation(0.f, GetControlRotation().Yaw, 0.f);
	const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	GetPawn()->AddMovementInput(ForwardDirection, MovementVector.Y);
	GetPawn()->AddMovementInput(RightDirection, MovementVector.X);
}

void ACS_PlayerController::SuppressLookForDeath()
{
	// SetIgnoreLookInput 内部是计数，重复死亡广播不能加两次。
	if (!bLookSuppressedForDeath)
	{
		SetIgnoreLookInput(true);
		bLookSuppressedForDeath = true;
	}

	if (ACharacter* Char = GetCharacter())
	{
		if (SavedYawCharacter.Get() != Char)
		{
			bSavedUseControllerYaw = Char->bUseControllerRotationYaw;
			SavedYawCharacter = Char;
		}

		// 关掉之后 FaceRotation 不再每帧写胶囊朝向，布娃娃就不会被鼠标拧出滚转。
		Char->bUseControllerRotationYaw = false;
	}
}

void ACS_PlayerController::RestoreViewAfterRespawn(float Yaw)
{
	if (bLookSuppressedForDeath)
	{
		SetIgnoreLookInput(false);
		bLookSuppressedForDeath = false;
	}

	// 这一帧里可能还堆着死亡前的鼠标位移，不丢的话会在摆正之后立刻再歪一次。
	RotationInput = FRotator::ZeroRotator;
	SetControlRotation(FRotator(0.f, Yaw, 0.f));

	ACharacter* Char = GetCharacter();
	if (!Char)
	{
		return;
	}

	if (SavedYawCharacter.Get() == Char)
	{
		Char->bUseControllerRotationYaw = bSavedUseControllerYaw;
		SavedYawCharacter = nullptr;
	}

	TInlineComponentArray<UCameraComponent*> Cameras;
	Char->GetComponents(Cameras);
	for (UCameraComponent* Cam : Cameras)
	{
		if (!Cam)
		{
			continue;
		}

		// 手上的展示相机和别的相机不要动，只复位真正跟着控制器的那颗。
		if (!Cam->bUsePawnControlRotation && Cam->GetFName() != TEXT("FollowCamera"))
		{
			continue;
		}

		const FVector RelativeLocation = Cam->GetRelativeLocation();
		Cam->SetRelativeLocationAndRotation(RelativeLocation, FRotator::ZeroRotator);
		Cam->bUsePawnControlRotation = true;
	}
}

void ACS_PlayerController::Look(const FInputActionValue& Value)
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}

	const FVector2D LookAxisVector = Value.Get<FVector2D>();

	AddYawInput(LookAxisVector.X);
	AddPitchInput(LookAxisVector.Y);
}

void ACS_PlayerController::Primary()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}

	ACharacter* MyCharacter = GetCharacter();
	if (!IsValid(MyCharacter)) return;

	// ---------- 0. 前置检查 ----------
	// (a) 场上已有方块 -> 不允许再发射
	//     需求：同一时间只能存在一个方块，回收后才能再次发射。
	//     用弱引用判断：方块回收时会 Destroy()，弱引用自动失效。
	if (ActiveProjectile.IsValid() && IsValid(ActiveProjectile.Get()))
	{
		return;
	}

	// (b) 攻击动画还没播完 -> 不允许再次触发
	//     需求：动画播完才能再发。
	if (bIsAttacking)
	{
		return;
	}

	// ---------- 1. 播放攻击动画 ----------
	// 现在左键不再直接生成方块，而是播放攻击动画，
	// 由动画第 30 帧的 UCS_AttackNotify 触发真正的生成。
	//
	// 若没有配置攻击蒙太奇（AttackMontage 为空），
	// 退回旧的即时投掷行为，保证功能仍可用。
	USkeletalMeshComponent* MeshComp = MyCharacter->GetMesh();
	if (!AttackMontage || !MeshComp || !MeshComp->GetAnimInstance())
	{
		// 没有配置攻击动画 -> 直接生成方块
		SpawnProjectile();
		return;
	}

	bIsAttacking = true;
	bHasThrownThisAttack = false;

	// 绑定"播放结束"回调，用于恢复状态
	AttackMontageEndedDelegate.BindUObject(this, &ACS_PlayerController::HandleAttackMontageEnded);

	const float Duration = MeshComp->GetAnimInstance()->Montage_Play(AttackMontage);

	if (Duration <= 0.f)
	{
		// 播放失败（比如蒙太奇与当前骨架不匹配），直接兜底生成
		bIsAttacking = false;
		SpawnProjectile();
		return;
	}

	MeshComp->GetAnimInstance()->Montage_SetEndDelegate(AttackMontageEndedDelegate, AttackMontage);
}


void ACS_PlayerController::HandleAttackMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	if (Montage != AttackMontage)
	{
		return;
	}

	// 动画结束（或被中断）后恢复状态，允许下次攻击
	bIsAttacking = false;

	// 若动画被打断且还没到投掷帧，本次攻击视为无效，不生成方块。
	// bHasThrownThisAttack 会在 Notify 里置 true；
	// 这里不需要额外处理，因为没生成就是没生成。
	bHasThrownThisAttack = false;
}


void ACS_PlayerController::OnAttackThrowNotify()
{
	// 只响应本次攻击的第一次通知
	if (!bIsAttacking || bHasThrownThisAttack)
	{
		return;
	}

	// 场上已经有方块就不再生成（双保险）
	if (ActiveProjectile.IsValid() && IsValid(ActiveProjectile.Get()))
	{
		return;
	}

	bHasThrownThisAttack = true;
	SpawnProjectile();
}


void ACS_PlayerController::SpawnProjectile()
{
	ACharacter* MyCharacter = GetCharacter();
	if (!IsValid(MyCharacter)) return;

	// ---------- 1. 从屏幕中心（准星）发射一条射线 ----------
	// 为什么要用 "屏幕中心" 而不是角色朝向？
	//   因为相机是第一人称跟随相机，玩家看到的是准星位置。
	//   用准星射线能实现"瞄准哪打哪"。
	FVector CameraLocation;
	FRotator CameraRotation;
	GetPlayerViewPoint(CameraLocation, CameraRotation);

	const FVector TraceStart = CameraLocation;
	// 射线终点：准星方向延伸 10000 单位（100 米），足够覆盖常见战斗距离
	const FVector TraceEnd = TraceStart + CameraRotation.Vector() * 10000.f;

	// ---------- 2. 射线检测，找出准星指向的点 ----------
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CS_PrimaryTrace), false, MyCharacter);
	// 忽略自身，避免射线打到自己身上

	FHitResult HitResult;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(
		HitResult,
		TraceStart,
		TraceEnd,
		ECC_Visibility,     // 使用可见性通道，与常规瞄准一致
		QueryParams);

	// 命中则朝命中点，未命中则朝射线终点（相当于朝天空/远处打）
	const FVector AimPoint = bHit ? HitResult.ImpactPoint : TraceEnd;

	// ---------- 3. 计算生成位置 ----------
	// 生成点必须脱离玩家身体，否则一出生就与胶囊/相机重叠并立刻判定碰撞。
	const FVector CameraForward = CameraRotation.Vector();
	FVector ProjectileSpawnLoc = CameraLocation + CameraForward * SpawnForwardOffset;

	{
		// 探测距离需覆盖近距离敌人判定范围（3 米）
		const float ProbeDistance = FMath::Max(
			SpawnForwardOffset + SpawnWallClearance,
			CloseRangeEnemyDistance + SpawnWallClearance);
		const FVector ProbeEnd = CameraLocation + CameraForward * ProbeDistance;

		// 只忽略玩家自己，敌人必须能被探测到
		FCollisionQueryParams ProbeParams(SCENE_QUERY_STAT(CS_SpawnProbe), false, MyCharacter);

		// 先用 Pawn 通道探测敌人（胶囊体一定响应），再用 Visibility 兜底场景
		FHitResult ProbeHit;
		const bool bEnemyHit = GetWorld()->LineTraceSingleByChannel(
			ProbeHit, CameraLocation, ProbeEnd, ECC_Pawn, ProbeParams);

		FHitResult SceneHit;
		const bool bSceneHit = !bEnemyHit && GetWorld()->LineTraceSingleByChannel(
			SceneHit, CameraLocation, ProbeEnd, ECC_Visibility, ProbeParams);

		if (bSceneHit)
		{
			ProbeHit = SceneHit;
		}

		if (bEnemyHit || bSceneHit)
		{
			const float ObstacleDist = ProbeHit.Distance;
			const bool bIsEnemy = ProbeHit.GetActor() && ProbeHit.GetActor()->IsA<ACS_EnemyCharacter>();

			// 近距离敌人：方块无法避免重叠，生成在身前并直接命中
			if (bIsEnemy && ObstacleDist <= CloseRangeEnemyDistance)
			{
				ProjectileSpawnLoc = CameraLocation + CameraForward * SpawnMinDistance;
				PendingNearbyEnemy = Cast<ACS_EnemyCharacter>(ProbeHit.GetActor());
			}
			// 场景物体：生成点必须落在障碍之前的空隙里，否则会嵌进墙或墙角
			else
			{
				const float AvailableDist = ObstacleDist - SpawnObstacleGap;
				float ChosenDist = FMath::Min(SpawnForwardOffset, AvailableDist);

				// 放不下最小距离（紧贴墙角）时，生成在极近处让它立刻撞上
				if (ChosenDist < SpawnMinDistance)
				{
					ChosenDist = FMath::Max(SpawnMinDistance * 0.5f, 10.f);
				}

				ProjectileSpawnLoc = CameraLocation + CameraForward * ChosenDist;
				PendingNearbyEnemy = nullptr;
			}
		}
		else
		{
			PendingNearbyEnemy = nullptr;
		}
	}

	// ---------- 4. 计算飞行方向 ----------
	// 从生成点指向准星目标点，这样方块才会真正飞向准星位置
	FVector LaunchDirection = (AimPoint - ProjectileSpawnLoc).GetSafeNormal();
	if (LaunchDirection.IsNearlyZero())
	{
		// 极端情况（目标点和生成点重合）：退回用相机朝向
		LaunchDirection = CameraRotation.Vector();
	}

	// 生成朝向跟随飞行方向
	const FTransform SpawnTransform(CameraRotation, ProjectileSpawnLoc);

	// ---------- 5. 生成并发射立方体 ----------
	// ProjectileClass 若在蓝图里配了（指向方块蓝图子类），就用子类，
	// 这样子类细节面板里改的参数会生效；没配则用 C++ 默认类。
	ACS_CubeProjectile* NewProjectile = ACS_CubeProjectile::SpawnAndLaunch(
		this,
		SpawnTransform,
		LaunchDirection,
		MyCharacter,
		MyCharacter,
		GetActiveProjectileClass());   // 按当前选中的方块类型生成

	// 记录当前方块，用于"只能存在一个"的判断
	if (IsValid(NewProjectile))
	{
		ActiveProjectile = NewProjectile;

		// 手上的展示网格从这一刻起看不见，E/Q 也锁住。
		// 等飞行方块 Destroy（飞回身边、超时或丢失）再恢复，
		// 不在开始回收时恢复，否则回程中会同时看到两块方块。
		NewProjectile->OnDestroyed.AddDynamic(this, &ACS_PlayerController::HandleActiveProjectileDestroyed);
		SuppressHeldCubeVisual();

		// ---------- 把手上方块的翻转写进方块自身朝向 ----------
		// 自然方块的攻击判定挂在"左右两个面"上，两面方向取自方块【自身坐标系】。
		// 所以这里把玩家的翻转姿态直接作用到方块自己的旋转上：
		// 方块朝世界任何方向飞，两个球都会牢牢贴住它自己的左右两个面。
		if (ACS_NatureCubeProjectile* NatureCube = Cast<ACS_NatureCubeProjectile>(NewProjectile))
		{
			if (const UCS_CubeRotationComponent* CubeRotation = GetCubeRotation())
			{
				NatureCube->ApplyHandCubeRotation(CubeRotation->GetDisplayQuat());
			}
		}

		// ---------- 贴脸敌人：直接命中 ----------
		// 发射前的探测如果发现前方很近处有敌人，
		// 这里立刻对方块下"命中"指令，绕过物理碰撞。
		if (ACS_EnemyCharacter* NearEnemy = PendingNearbyEnemy.Get())
		{
			NewProjectile->HitEnemyImmediately(NearEnemy, CameraForward);
		}
	}

	// 用完即清，避免影响下一次发射
	PendingNearbyEnemy = nullptr;
}


bool ACS_PlayerController::HasActiveProjectile() const
{
	return ActiveProjectile.IsValid() && IsValid(ActiveProjectile.Get());
}


ACS_CubeProjectile* ACS_PlayerController::GetActiveProjectile() const
{
	return ActiveProjectile.Get();
}

void ACS_PlayerController::HandleActiveProjectileDestroyed(AActor* DestroyedActor)
{
	// 飞行方块已经没了（飞回身边会 Destroy，超时、卡死、丢主人也一样）。
	// 这时才把手上的展示网格打开，避免回程中出现两块方块。
	if (DestroyedActor == ActiveProjectile.Get() || !ActiveProjectile.IsValid())
	{
		RestoreHeldCubeVisual();
	}
}

void ACS_PlayerController::SuppressHeldCubeVisual()
{
	ACS_PlayerCharacter* PlayerCharacter = Cast<ACS_PlayerCharacter>(GetPawn());
	if (!IsValid(PlayerCharacter))
	{
		return;
	}

	HeldCubeVisualOwner = PlayerCharacter;
	PlayerCharacter->SetHeldCubeVisualSuppressed(true);
}

void ACS_PlayerController::RestoreHeldCubeVisual()
{
	if (ACS_PlayerCharacter* PlayerCharacter = HeldCubeVisualOwner.Get())
	{
		PlayerCharacter->SetHeldCubeVisualSuppressed(false);
	}

	HeldCubeVisualOwner = nullptr;
}

// ==================== 方块翻转 ====================

UCS_CubeRotationComponent* ACS_PlayerController::GetCubeRotation() const
{
	// 组件由角色自己持有（蓝图里 Add Component），控制器只按类型取用。
	// 没挂时返回 nullptr，按键被忽略——这是预期行为，不是错误。
	const APawn* ControlledPawn = GetPawn();
	return ControlledPawn ? ControlledPawn->FindComponentByClass<UCS_CubeRotationComponent>() : nullptr;
}

void ACS_PlayerController::FlipRight()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}

	if (UCS_CubeRotationComponent* CubeRotation = GetCubeRotation())
	{
		CubeRotation->FlipRight();
	}
}

void ACS_PlayerController::FlipForward()
{
	if (IsLocalPlayerNatureRooted(this))
	{
		return;
	}

	if (UCS_CubeRotationComponent* CubeRotation = GetCubeRotation())
	{
		CubeRotation->FlipForward();
	}
}


// ============================================================
//  暂停界面
// ============================================================

void ACS_PlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	// 切出去（alt+tab / 点回编辑器）时自动暂停。
	// 用 Slate 的激活状态而不是窗口焦点事件：它在独立进程和打包后同样有效。
	if (bPauseOnFocusLost)
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(
			this, &ACS_PlayerController::HandleAppActivationChanged);
	}

	// 主菜单点「开始游戏」时置位的自动弹出请求：进关后自动打开帮助。
	// 延后一帧执行：新关卡的 Actor BeginPlay / 检查点复位要先跑完，
	// 一进关就 SetGamePaused 会把它们的初始化流程冻在半路。
	if (UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->ConsumePendingHelpPopup())
		{
			GetWorldTimerManager().SetTimerForNextTick(this, &ACS_PlayerController::OpenPendingHelpUI);
		}
	}

	// 血量 UI：只创建一次并挂到视口。
	// 控件自己负责订阅 HealthComponent 刷新数值，这里不管数值。
	if (!HealthWidgetClass)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[HUD] 没有配置 HealthWidgetClass，血量条不会显示。"
				 "请在 BP_PlayerController 的 CS|HUD 里指定 Widget_BP"));
	}
	else if (!HealthWidget)
	{
		HealthWidget = CreateWidget<UUserWidget>(this, HealthWidgetClass);
		if (HealthWidget)
		{
			HealthWidget->AddToViewport();
			UE_LOG(LogTemp, Log, TEXT("[HUD] 血量 UI 已创建：%s"), *GetNameSafe(HealthWidget));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[HUD] 血量 UI 创建失败，类=%s"),
				*GetNameSafe(HealthWidgetClass.Get()));
		}
	}
}

void ACS_PlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 必须注销：委托是全局单例持有的，不摘掉会在换关卡后留下野指针
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
	}

	// 关卡卸载时飞行方块可能比控制器晚销毁。先摘掉委托再恢复显示，
	// 否则手上的方块会一直藏着，而随后的 OnDestroyed 也找不到这个控制器。
	if (ACS_CubeProjectile* Cube = ActiveProjectile.Get())
	{
		Cube->OnDestroyed.RemoveDynamic(this, &ACS_PlayerController::HandleActiveProjectileDestroyed);
	}
	RestoreHeldCubeVisual();

	Super::EndPlay(EndPlayReason);
}

void ACS_PlayerController::HandleAppActivationChanged(const bool bIsActive)
{
	// 只处理"切出去"，切回来不自动恢复——由玩家自己点继续游戏，避免误操作
	if (bIsActive || !bPauseOnFocusLost)
	{
		return;
	}

	// 模态提示开着时说明游戏已经停了，不用再叠一个暂停菜单
	if (!IsLocalController() || IsPauseMenuOpen() || IsHelpUIOpen() || IsVictoryUIOpen() || IsModalUIOpen())
	{
		return;
	}

	OpenPauseMenu();
}

void ACS_PlayerController::SetupPauseInput(UEnhancedInputComponent* EnhancedInputComponent)
{
	// 蓝图没配就按约定路径兜底
	if (!IsValid(PauseAction))
	{
		PauseAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Player/Input/IA_Pause.IA_Pause"));
	}

	bool bBoundByEnhancedInput = false;

	if (IsValid(PauseAction) && IsValid(EnhancedInputComponent))
	{
		/*
		 * 防呆：暂停键必须在暂停状态下仍然能触发。
		 *
		 * EnhancedPlayerInput.cpp 里：
		 *   if (bGamePaused && !Action->bTriggerWhenPaused) { TriggerState = ETriggerState::None; }
		 * 一旦漏勾这个开关，玩家打开暂停菜单后就再也按不出 ESC，只能强退。
		 * 这里在运行时兜底改一次（只改内存实例，不动磁盘资产）。
		 */
		if (!PauseAction->bTriggerWhenPaused)
		{
			PauseAction->bTriggerWhenPaused = true;
			UE_LOG(LogTemp, Warning,
				TEXT("[CS_PlayerController] IA_Pause 的 bTriggerWhenPaused 为 false，已在运行时强制打开；"
					 "请到编辑器里把这个勾选框保存下来"));
		}

		// 光有 Action 不够，必须真的挂在某个 IMC 上 Enhanced Input 才会派发
		bool bHasMapping = false;
		for (UInputMappingContext* IMC : InputMappingContexts)
		{
			if (IsValid(IMC) && IMC->HasMappingForInputAction(PauseAction))
			{
				bHasMapping = true;
				break;
			}
		}

		if (bHasMapping)
		{
			EnhancedInputComponent->BindAction(
				PauseAction, ETriggerEvent::Started, this, &ACS_PlayerController::HandlePauseAction);
			bBoundByEnhancedInput = true;
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] ESC 暂停键已通过 Enhanced Input 注册"));
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[CS_PlayerController] IA_Pause 没有映射到任何 IMC_Move，暂停键改用原生绑定兜底"));
		}
	}

	/*
	 * 兜底：原生键绑定。
	 *
	 * FInputBinding::bExecuteWhenPaused 默认是 false，必须手动打开，
	 * 否则"暂停之后再按 ESC"收不到——玩家会被锁死在暂停界面里。
	 */
	if (!bBoundByEnhancedInput)
	{
		if (UInputComponent* RawInput = InputComponent)
		{
			FInputKeyBinding& Binding =
				RawInput->BindKey(EKeys::Escape, IE_Pressed, this, &ACS_PlayerController::HandlePauseAction);
			Binding.bExecuteWhenPaused = true;

			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] ESC 暂停键已通过原生绑定注册（bExecuteWhenPaused=true）"));
		}
	}
}

void ACS_PlayerController::HandlePauseAction()
{
	TogglePauseMenu();
}

bool ACS_PlayerController::IsPauseMenuOpen() const
{
	return IsValid(PauseMenuWidget) && PauseMenuWidget->IsInViewport();
}

void ACS_PlayerController::TogglePauseMenu()
{
	if (IsPauseMenuOpen())
	{
		ClosePauseMenu();
	}
	else
	{
		OpenPauseMenu();
	}
}

void ACS_PlayerController::OpenPauseMenu()
{
	if (!IsLocalController() || IsPauseMenuOpen())
	{
		return;
	}

	// 帮助界面开着时不叠暂停菜单：两套界面共用同一个"世界已暂停"状态，
	// 叠在一起后关掉其中一个就会把世界放开，另一个还留在屏幕上。
	// 想暂停就先按 P 关掉帮助。
	if (IsHelpUIOpen() || IsVictoryUIOpen() || IsModalUIOpen())
	{
		return;
	}

	// 切地图期间不许暂停：加载界面靠世界计时器轮询进度，
	// 世界一停加载就永远走不完
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->IsTravelling())
		{
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 正在加载关卡，忽略暂停请求"));
			return;
		}
	}

	if (!PauseMenuWidgetClass)
	{
		UE_LOG(LogTemp, Error,
			TEXT("[CS_PlayerController] PauseMenuWidgetClass 未配置，无法打开暂停界面（请在 BP_PlayerController 里指定 WBP_PauseMenu）"));
		return;
	}

	if (!IsValid(PauseMenuWidget))
	{
		PauseMenuWidget = CreateWidget<UCS_PauseMenuWidget>(this, PauseMenuWidgetClass);

		// 必须在 AddToViewport 之前设置：Slate 控件是在这一步创建的，
		// 之后改 bIsFocusable 不会再生效
		if (IsValid(PauseMenuWidget))
		{
			PauseMenuWidget->SetIsFocusable(true);
		}
	}

	if (!IsValid(PauseMenuWidget))
	{
		return;
	}

	PauseMenuWidget->RefreshMenu();
	PauseMenuWidget->AddToViewport(100);

	ApplyPauseInputMode(true);

	// 放到最后才暂停：保证界面已挂上、输入模式已切好，
	// 不会出现"世界冻住了但按钮还点不动"的一帧
	UGameplayStatics::SetGamePaused(this, true);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 暂停界面已打开，世界已暂停"));
}

void ACS_PlayerController::ClosePauseMenu()
{
	// 先解暂停，再收界面：中途任何一步出问题也不会把世界一直冻着
	UGameplayStatics::SetGamePaused(this, false);

	if (IsValid(PauseMenuWidget))
	{
		PauseMenuWidget->RemoveFromParent();
	}

	ApplyPauseInputMode(false);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 暂停界面已关闭，世界已恢复"));
}

void ACS_PlayerController::RequestResume()
{
	ClosePauseMenu();
}

void ACS_PlayerController::RequestReturnToMainMenu()
{
	/*
	 * 顺序不能换：必须先解除暂停。
	 *
	 * 暂停时 UWorld::Tick 走 LEVELTICK_PauseTick 分支，世界计时器停摆，
	 * 而加载界面正是靠 World->GetTimerManager() 轮询预加载进度的。
	 * 先切地图的话进度永远到不了 100%，玩家会卡在黑屏加载界面。
	 */
	UGameplayStatics::SetGamePaused(this, false);

	if (IsValid(PauseMenuWidget))
	{
		PauseMenuWidget->RemoveFromParent();
	}

	// 胜利界面也从这里进来（按钮直接转发到本函数），
	// 不摘掉的话切关前它会一直挂在视口上
	if (IsValid(VictoryWidget))
	{
		VictoryWidget->RemoveFromParent();
	}

	if (IsValid(HelpWidget))
	{
		HelpWidget->RemoveFromParent();
	}

	ApplyPauseInputMode(false);

	UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>();
	if (IsValid(GI))
	{
		// 「回到主界面」按放弃存档处理：进度、敌人状态、读档点全部清掉
		GI->ClearPlayerState();
		GI->ClearLevelEnemyInitStates();
		GI->ClearKilledEnemies();
		GI->ClearCheckpoint();

		// 音乐也要一起停：音频组件挂在 GameInstance 上，切关不会自动销毁，
		// 不停的话主菜单会继续响着上一关的背景音乐（战斗音乐同理）。
		GI->StopAllMusic();

		GI->TravelToLevel(MainMenuLevelName);
	}
	else
	{
		UGameplayStatics::OpenLevel(this, FName(*MainMenuLevelName));
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 已回到主界面：%s（进度已清空）"), *MainMenuLevelName);
}

void ACS_PlayerController::ApplyPauseInputMode(bool bMenuOpen)
{
	ApplyMenuInputMode(bMenuOpen, bMenuOpen ? PauseMenuWidget.Get() : nullptr);
}

void ACS_PlayerController::ApplyMenuInputMode(bool bOpen, UUserWidget* FocusWidget)
{
	if (bOpen)
	{
		/*
		 * 用 GameAndUI 而不是 UIOnly。
		 *
		 * FInputModeUIOnly 会调用 GameViewportClient.SetIgnoreInput(true)，
		 * 而这个标记只有 GameOnly / GameAndUI 会清掉。GameViewportClient 挂在
		 * GameInstance 上不随关卡重建，一旦漏恢复，退出暂停后角色会完全不能动
		 * （和主菜单那个 bug 同源）。
		 */
		FInputModeGameAndUI Mode;
		if (FocusWidget)
		{
			Mode.SetWidgetToFocus(FocusWidget->TakeWidget());
		}
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		SetInputMode(Mode);

		SetShowMouseCursor(true);

		if (FocusWidget && FocusWidget->IsFocusable())
		{
			// 让界面拿到键盘焦点，以后加手柄导航 / 快捷键都能用
			FocusWidget->SetKeyboardFocus();
		}
	}
	else
	{
		// 恢复成纯游戏输入，同时清掉可能残留的 bIgnoreInput
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
}


// ============================================================
//  帮助界面（P）
// ============================================================

void ACS_PlayerController::SetupHelpInput(UEnhancedInputComponent* EnhancedInputComponent)
{
	// 蓝图没配就按约定路径兜底
	if (!IsValid(HelpAction))
	{
		HelpAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Player/Input/IA_Help.IA_Help"));
	}

	if (!IsValid(HelpAction))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerController] 找不到 IA_Help（/Game/Player/Input/IA_Help），P 键不会生效"));
		return;
	}

	if (!IsValid(EnhancedInputComponent))
	{
		return;
	}

	/*
	 * 防呆：帮助键必须在暂停状态下仍然能触发。
	 *
	 * EnhancedPlayerInput.cpp 里：
	 *   if (bGamePaused && !Action->bTriggerWhenPaused) { TriggerState = ETriggerState::None; }
	 * 打开帮助时世界已经暂停，一旦漏勾这个开关，再按 P 会被引擎直接丢弃，
	 * 玩家就锁死在帮助界面里了。这里在运行时兜底改一次（只改内存实例，不动磁盘资产）。
	 */
	if (!HelpAction->bTriggerWhenPaused)
	{
		HelpAction->bTriggerWhenPaused = true;
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerController] IA_Help 的 bTriggerWhenPaused 为 false，已在运行时强制打开；"
				 "请到编辑器里把这个勾选框保存下来"));
	}

	// 光有 Action 不够，必须真的挂在某个 IMC 上 Enhanced Input 才会派发
	bool bHasMapping = false;
	for (UInputMappingContext* IMC : InputMappingContexts)
	{
		if (IsValid(IMC) && IMC->HasMappingForInputAction(HelpAction))
		{
			bHasMapping = true;
			break;
		}
	}

	if (!bHasMapping)
	{
		// 只走 IA、没有原生兜底，所以这里必须把原因喊出来：
		// 否则"按 P 没反应"只能靠猜
		UE_LOG(LogTemp, Warning,
			TEXT("[CS_PlayerController] IA_Help 没有映射到任何 IMC（请检查 IMC_Move 里的 P -> IA_Help）"));
		return;
	}

	// Started：按下的瞬间派发一次，和 IA_Pause 一致；Triggered 按住期间会每帧触发
	EnhancedInputComponent->BindAction(
		HelpAction, ETriggerEvent::Started, this, &ACS_PlayerController::HandleHelpAction);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] P 帮助键已通过 Enhanced Input 注册"));
}

void ACS_PlayerController::HandleHelpAction()
{
	// P 是统一的"关闭键"：任何提示开着时，P 只负责关提示，
	// 不能顺手把帮助面板一起弹出来。
	if (IsAbilityTipOpen())
	{
		HideAbilityTip();
		return;
	}

	if (IsModalUIOpen() && IsValid(ModalWidget))
	{
		// 剧情 / 检查点提示自己也会处理 P，这里只是焦点丢了之后的兜底
		ModalWidget->RemoveFromParent();
		NotifyTipClosed();
		return;
	}

	// 同一个 P 可能先被控件处理掉（Slate 先收到），这里再挡一下，
	// 否则会出现"提示刚关掉、帮助立刻弹出"。
	if (FPlatformTime::Seconds() - LastTipCloseTime < 0.3)
	{
		return;
	}

	ToggleHelpUI();
}

void ACS_PlayerController::NotifyTipClosed()
{
	LastTipCloseTime = FPlatformTime::Seconds();
}

bool ACS_PlayerController::IsHelpUIOpen() const
{
	return IsValid(HelpWidget) && HelpWidget->IsInViewport();
}

void ACS_PlayerController::ToggleHelpUI()
{
	if (IsHelpUIOpen())
	{
		CloseHelpUI();
	}
	else
	{
		OpenHelpUI();
	}
}

void ACS_PlayerController::OpenHelpUI()
{
	if (!IsLocalController() || IsHelpUIOpen())
	{
		return;
	}

	// 暂停菜单开着时不叠帮助界面：两套界面共享同一个"世界已暂停"状态，
	// 关掉其中一个就会把世界放开，另一个还挂在屏幕上。
	if (IsPauseMenuOpen() || IsVictoryUIOpen())
	{
		return;
	}

	// 切地图期间不许暂停：加载界面靠世界计时器轮询进度，世界一停加载就永远走不完
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->IsTravelling())
		{
			UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 正在加载关卡，忽略帮助界面请求"));
			return;
		}
	}

	if (!IsValid(HelpWidget))
	{
		// 没配 HelpWidgetClass 就退回纯 C++ 控件：这条路径不需要任何 WBP 资产，
		// 功能零配置就能用；想换皮肤就在 BP 里指定 WBP 子类。
		UClass* WidgetClass = IsValid(HelpWidgetClass) ? HelpWidgetClass.Get() : UCS_HelpWidget::StaticClass();

		HelpWidget = CreateWidget<UCS_HelpWidget>(this, WidgetClass);

		// 必须在 AddToViewport 之前设置：Slate 控件是在这一步创建的，
		// 之后改 bIsFocusable 不会再生效（和暂停界面同一个坑）
		if (IsValid(HelpWidget))
		{
			HelpWidget->SetIsFocusable(true);
		}
	}

	if (!IsValid(HelpWidget))
	{
		UE_LOG(LogTemp, Error, TEXT("[CS_PlayerController] 帮助界面创建失败"));
		return;
	}

	// ZOrder 取 90：低于暂停菜单（100），高于 HUD（0-9）
	HelpWidget->AddToViewport(90);

	ApplyMenuInputMode(true, HelpWidget);

	// 放到最后才暂停：保证界面已挂上、输入模式已切好，
	// 不会出现"世界冻住了但界面还点不动"的一帧
	UGameplayStatics::SetGamePaused(this, true);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 帮助界面已打开，世界已暂停"));
}

void ACS_PlayerController::CloseHelpUI()
{
	// 先解暂停，再收界面：中途任何一步出问题也不会把世界一直冻着
	UGameplayStatics::SetGamePaused(this, false);

	if (IsValid(HelpWidget))
	{
		HelpWidget->RemoveFromParent();
	}

	// 正常情况下打开帮助时暂停菜单是关着的，这里仍按实际状态收尾，
	// 避免以后改动顺序时留下"界面没了但鼠标还在 / 输入模式还卡在 UI"的状态
	if (IsPauseMenuOpen())
	{
		ApplyMenuInputMode(true, PauseMenuWidget.Get());
	}
	else
	{
		ApplyMenuInputMode(false, nullptr);
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 帮助界面已关闭，世界已恢复"));
}

// ============================================================
//  胜利界面
// ============================================================

bool ACS_PlayerController::IsVictoryUIOpen() const
{
	return IsValid(VictoryWidget) && VictoryWidget->IsInViewport();
}


bool ACS_PlayerController::ShowAbilityTip(UCS_CubeAbilityDataAsset* InAbility)
{
	// 只在本地控制端弹：纯客户端表现
	if (!IsLocalController() || !IsValid(InAbility))
	{
		return false;
	}

	if (!AbilityTipWidgetClass)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[能力说明] 没有配置 AbilityTipWidgetClass，拾取能力时不会弹说明。"
				 "请在 BP_PlayerController 的 CS|AbilityTip 里指定 WBP_AbilityTip"));
		return false;
	}

	// 已经有旧的先收掉：连续捡两个能力时不应该叠两层界面
	HideAbilityTip();

	AbilityTipWidget = CreateWidget<UCS_AbilityTipWidget>(this, AbilityTipWidgetClass);
	if (!IsValid(AbilityTipWidget))
	{
		UE_LOG(LogTemp, Error, TEXT("[能力说明] 界面创建失败，检查 AbilityTipWidgetClass"));
		return false;
	}

	// 必须在 AddToViewport 之前塞数据：NativeConstruct 时就要读到能力
	AbilityTipWidget->SetAbility(InAbility);

	// 提示是模态的：和暂停菜单一样锁游戏、出鼠标。
	// 必须在 AddToViewport 之前设置可聚焦，否则 Slate 建完后键盘焦点抢不到，
	// "任意键关闭"就永远不会触发。
	AbilityTipWidget->SetIsFocusable(true);
	AbilityTipWidget->AddToViewport(90);

	if (!PushModalUI(AbilityTipWidget))
	{
		// 已经有别的菜单/模态界面：这次说明直接放弃，不要留一个点不掉的界面
		HideAbilityTip();
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[能力说明] 已弹出（世界已暂停）：%s"), *GetNameSafe(InAbility));
	return true;
}


void ACS_PlayerController::HideAbilityTip()
{
	if (IsValid(AbilityTipWidget))
	{
		// 先恢复暂停/输入，再移除：顺序反了会留下"界面没了但世界还停着"
		PopModalUI(AbilityTipWidget);
		AbilityTipWidget->RemoveFromParent();
		NotifyTipClosed();
	}

	AbilityTipWidget = nullptr;
}


bool ACS_PlayerController::IsAbilityTipOpen() const
{
	return IsValid(AbilityTipWidget) && AbilityTipWidget->IsInViewport();
}


// ============================================================
//  模态提示（剧情提示 / 能力说明）
// ============================================================

bool ACS_PlayerController::PushModalUI(UUserWidget* Widget)
{
	if (!IsLocalController() || !IsValid(Widget))
	{
		return false;
	}

	// 保险：上一次模态控件被外部销毁却没走 PopModalUI 时，这里先把世界放开，
	// 否则玩家会永久卡在暂停状态，只能强退。
	if (bModalPausedWorld && !IsValid(ModalWidget))
	{
		bModalPausedWorld = false;
		UGameplayStatics::SetGamePaused(this, false);
		ApplyMenuInputMode(false, nullptr);
	}

	// 已经有别的暂停类界面：不叠。叠起来之后谁先关谁把世界放开，另一套就悬空了。
	if (IsPauseMenuOpen() || IsHelpUIOpen() || IsVictoryUIOpen())
	{
		return false;
	}

	// 切关期间世界不能停：加载界面靠世界计时器轮询进度
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->IsTravelling())
		{
			return false;
		}
	}

	// 同一个控件重复 Push：当作已经打开，不能重置"谁负责暂停"的状态
	if (ModalWidget.Get() == Widget)
	{
		return true;
	}

	// 已经有一个模态提示：后来的直接放弃（调用方收到 false 会关掉自己）
	if (IsValid(ModalWidget))
	{
		return false;
	}

	ModalWidget = Widget;
	bModalPausedWorld = !UGameplayStatics::IsGamePaused(this);

	// 顺序和暂停菜单一致：先切输入模式/焦点，再暂停世界，
	// 避免出现"世界冻住了但鼠标还没出来"的一帧。
	ApplyMenuInputMode(true, Widget);

	if (bModalPausedWorld)
	{
		UGameplayStatics::SetGamePaused(this, true);
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 模态提示已打开：%s（本次%s暂停世界）"),
		*GetNameSafe(Widget), bModalPausedWorld ? TEXT("负责") : TEXT("不负责"));
	return true;
}


void ACS_PlayerController::PopModalUI(UUserWidget* Widget)
{
	if (ModalWidget.Get() != Widget)
	{
		// 不是当前模态：可能已经被别的界面接管，不能动暂停/输入，否则会误放开世界
		return;
	}

	ModalWidget = nullptr;

	if (bModalPausedWorld)
	{
		UGameplayStatics::SetGamePaused(this, false);
		bModalPausedWorld = false;
	}

	// 按实际状态收尾：别的菜单还开着就把输入交给它，否则恢复纯游戏输入
	if (IsPauseMenuOpen())
	{
		ApplyMenuInputMode(true, PauseMenuWidget.Get());
	}
	else if (IsHelpUIOpen())
	{
		ApplyMenuInputMode(true, HelpWidget.Get());
	}
	else if (IsVictoryUIOpen())
	{
		ApplyMenuInputMode(true, VictoryWidget.Get());
	}
	else
	{
		ApplyMenuInputMode(false, nullptr);
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 模态提示已关闭：%s"), *GetNameSafe(Widget));
}


bool ACS_PlayerController::IsModalUIOpen() const
{
	return IsValid(ModalWidget) && ModalWidget->IsInViewport();
}


void ACS_PlayerController::HandleAbilityTipCloseKey()
{
	// 没开的时候按 Tab 不该有任何副作用
	if (!IsAbilityTipOpen())
	{
		return;
	}

	HideAbilityTip();

	UE_LOG(LogTemp, Log, TEXT("[能力说明] 按 Tab 关闭"));
}


bool ACS_PlayerController::ShowVictoryUI(const FText& InMessage)
{
	// 只在本地控制端弹：胜利界面是纯客户端表现，服务器上不需要视口
	if (!IsLocalController() || IsVictoryUIOpen())
	{
		return false;
	}

	// 正在切关/加载时不弹：此时屏幕已经被加载界面占着，
	// 再塞一个界面进去会被黑屏挡住，而且切走时容易留下残影
	if (const UCS_GameInstance* GI = GetGameInstance<UCS_GameInstance>())
	{
		if (GI->IsTravelling())
		{
			return false;
		}
	}

	/*
	 * 三套界面共用同一个"世界已暂停"状态，不能叠。
	 * 胜利是终结状态，优先级最高：先收掉暂停菜单 / 帮助界面再弹，
	 * 而不是把这次触发丢掉（丢掉的话方块已经标记过触发，玩家就再也通不了关）。
	 */
	if (IsPauseMenuOpen())
	{
		ClosePauseMenu();
	}
	if (IsHelpUIOpen())
	{
		CloseHelpUI();
	}

	if (!IsValid(VictoryWidget))
	{
		// 没配 WBP 就用纯 C++ 控件：零资产也能跑通整个通关流程
		UClass* WidgetClass = IsValid(VictoryWidgetClass)
			? VictoryWidgetClass.Get()
			: UCS_VictoryWidget::StaticClass();

		VictoryWidget = CreateWidget<UCS_VictoryWidget>(this, WidgetClass);
		if (IsValid(VictoryWidget))
		{
			VictoryWidget->SetIsFocusable(true);
		}
	}

	if (!IsValid(VictoryWidget))
	{
		UE_LOG(LogTemp, Error, TEXT("[CS_PlayerController] 胜利界面创建失败（检查 VictoryWidgetClass）"));
		return false;
	}

	// 先设文案再入视口：纯 C++ 控件的布局是在 NativeConstruct（入视口时）搭的，
	// 文案先存下来，Construct 里会一并应用
	VictoryWidget->SetMessageText(InMessage);
	VictoryWidget->AddToViewport(95);

	// 和暂停菜单同一套输入模式：GameAndUI + 显示鼠标，
	// 这样按钮点得到，同时不会像 UIOnly 那样把输入整段掐掉
	ApplyMenuInputMode(true, VictoryWidget);

	// 界面弹出时冻结世界，符合"通关结算"的表现
	UGameplayStatics::SetGamePaused(this, true);

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 胜利界面已打开，世界已暂停"));
	return true;
}

void ACS_PlayerController::HideVictoryUI()
{
	// 先解暂停，再收界面：中途任何一步出问题也不会把世界一直冻着
	UGameplayStatics::SetGamePaused(this, false);

	if (IsValid(VictoryWidget))
	{
		VictoryWidget->RemoveFromParent();
	}

	// 按实际状态收尾，避免留下"界面没了但鼠标还在 / 输入模式还卡在 UI"
	if (IsPauseMenuOpen())
	{
		ApplyMenuInputMode(true, PauseMenuWidget.Get());
	}
	else if (IsHelpUIOpen())
	{
		ApplyMenuInputMode(true, HelpWidget.Get());
	}
	else
	{
		ApplyMenuInputMode(false, nullptr);
	}

	UE_LOG(LogTemp, Log, TEXT("[CS_PlayerController] 胜利界面已关闭，世界已恢复"));
}

void ACS_PlayerController::OpenPendingHelpUI()
{
	OpenHelpUI();
}
