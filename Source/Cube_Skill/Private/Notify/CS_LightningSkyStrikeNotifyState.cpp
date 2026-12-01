#include "Notify/CS_LightningSkyStrikeNotifyState.h"

#include "Actor/CS_LightningSkyStrikeActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

UCS_LightningSkyStrikeNotifyState::UCS_LightningSkyStrikeNotifyState()
{
}

AActor* UCS_LightningSkyStrikeNotifyState::FindFollowTarget(ACharacter* Character) const
{
	if (!Character)
	{
		return nullptr;
	}

	if (APlayerController* PC = UGameplayStatics::GetPlayerController(Character, 0))
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			return Pawn;
		}
	}

	return UGameplayStatics::GetPlayerPawn(Character, 0);
}

void UCS_LightningSkyStrikeNotifyState::BeginRise(ACharacter* Character, FCS_LightningSkyStrikeRuntime& State) const
{
	UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Move)
	{
		return;
	}

	State.SavedGravityScale = Move->GravityScale;
	State.SavedMovementMode = static_cast<uint8>(Move->MovementMode.GetValue());
	State.bMovementModified = true;

	FVector Velocity = Move->Velocity;
	Velocity.Z = 0.f;
	Move->Velocity = Velocity;
	Move->GravityScale = 0.f;
	Move->SetMovementMode(MOVE_Flying);
}

void UCS_LightningSkyStrikeNotifyState::ApplyRiseLocation(
	ACharacter* Character,
	const FCS_LightningSkyStrikeRuntime& State,
	float Alpha) const
{
	if (!Character)
	{
		return;
	}

	FVector Loc = State.StartLocation;
	Loc.Z = FMath::Lerp(State.StartLocation.Z, State.StartLocation.Z + HoverHeight, FMath::Clamp(Alpha, 0.f, 1.f));
	Character->SetActorLocation(Loc, true, nullptr, ETeleportType::None);

	if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
	{
		FVector Velocity = Move->Velocity;
		Velocity.Z = 0.f;
		Move->Velocity = Velocity;
	}
}

void UCS_LightningSkyStrikeNotifyState::StartRiseBodyFX(USkeletalMeshComponent* MeshComp, FCS_LightningSkyStrikeRuntime& State) const
{
	if (!MeshComp)
	{
		return;
	}

	const FVector Scale(FMath::Max(RiseFXScale, 0.01f));

	if (RiseCascadeFX)
	{
		UParticleSystemComponent* CascadeComp = UGameplayStatics::SpawnEmitterAttached(
			RiseCascadeFX,
			MeshComp,
			RiseFXSocketName,
			RiseFXLocationOffset,
			RiseFXRotationOffset,
			EAttachLocation::KeepRelativeOffset,
			false);
		if (CascadeComp)
		{
			CascadeComp->SetRelativeScale3D(Scale);
			CascadeComp->bAutoDestroy = true;
			State.RiseCascadeComp = CascadeComp;
		}
	}

	if (RiseFX)
	{
		UNiagaraComponent* NiagaraComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			RiseFX,
			MeshComp,
			RiseFXSocketName,
			RiseFXLocationOffset,
			RiseFXRotationOffset,
			EAttachLocation::KeepRelativeOffset,
			false,
			true);
		if (NiagaraComp)
		{
			NiagaraComp->SetRelativeScale3D(Scale);
			State.RiseNiagaraComp = NiagaraComp;
		}
	}
}

void UCS_LightningSkyStrikeNotifyState::StopRiseBodyFX(FCS_LightningSkyStrikeRuntime& State) const
{
	if (UParticleSystemComponent* CascadeComp = State.RiseCascadeComp.Get())
	{
		CascadeComp->bAutoDestroy = true;
		CascadeComp->DeactivateSystem();
		State.RiseCascadeComp.Reset();
	}

	if (UNiagaraComponent* NiagaraComp = State.RiseNiagaraComp.Get())
	{
		NiagaraComp->DeactivateImmediate();
		NiagaraComp->DestroyComponent();
		State.RiseNiagaraComp.Reset();
	}
}

void UCS_LightningSkyStrikeNotifyState::RestoreAndLand(ACharacter* Character, FCS_LightningSkyStrikeRuntime& State) const
{
	if (!Character || State.bHasLanded)
	{
		return;
	}

	State.bHasLanded = true;
	StopRiseBodyFX(State);

	// 第一期先回技能开始时的脚下；有锚点系统后再改成回锚
	Character->SetActorLocation(State.StartLocation, false, nullptr, ETeleportType::TeleportPhysics);

	if (State.bMovementModified)
	{
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
		{
			Move->GravityScale = State.SavedGravityScale;
			Move->SetMovementMode(static_cast<EMovementMode>(State.SavedMovementMode));
			FVector Velocity = Move->Velocity;
			Velocity.Z = 0.f;
			Move->Velocity = Velocity;
		}
		State.bMovementModified = false;
	}
}

void UCS_LightningSkyStrikeNotifyState::NotifyBegin(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	ACharacter* Character = Cast<ACharacter>(MeshComp->GetOwner());
	if (!Character)
	{
		return;
	}

	if (FCS_LightningSkyStrikeRuntime* Existing = ActiveStates.Find(MeshComp))
	{
		if (Existing->StrikeActor.IsValid() && !Existing->StrikeActor->HasLocked())
		{
			Existing->StrikeActor->CancelStrike();
		}
		StopRiseBodyFX(*Existing);
		RestoreAndLand(Existing->Character.Get(), *Existing);
		ActiveStates.Remove(MeshComp);
	}

	FCS_LightningSkyStrikeRuntime& State = ActiveStates.FindOrAdd(MeshComp);
	State = FCS_LightningSkyStrikeRuntime{};
	State.Character = Character;
	State.StartLocation = Character->GetActorLocation();
	State.Elapsed = 0.f;
	State.bHasLocked = false;
	State.bHasLanded = false;

	BeginRise(Character, State);
	ApplyRiseLocation(Character, State, 0.f);
	StartRiseBodyFX(MeshComp, State);

	UClass* StrikeClass = SkyStrikeActorClass
		? SkyStrikeActorClass.Get()
		: ACS_LightningSkyStrikeActor::StaticClass();

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = Character;
	Params.Instigator = Character;

	ACS_LightningSkyStrikeActor* Strike = World->SpawnActor<ACS_LightningSkyStrikeActor>(
		StrikeClass,
		State.StartLocation,
		FRotator::ZeroRotator,
		Params);
	if (Strike)
	{
		Strike->StartFollowing(FindFollowTarget(Character));
		State.StrikeActor = Strike;
	}
}

void UCS_LightningSkyStrikeNotifyState::NotifyTick(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	FCS_LightningSkyStrikeRuntime* State = ActiveStates.Find(MeshComp);
	if (!State || !State->Character.IsValid())
	{
		return;
	}

	if (State->bHasLanded)
	{
		return;
	}

	State->Elapsed += FrameDeltaTime;
	const float RiseTime = FMath::Max(RiseDuration, 0.01f);
	const float HoldTime = FMath::Max(HoverHoldDuration, 0.f);

	if (State->Elapsed < RiseTime)
	{
		const float Alpha = FMath::Clamp(State->Elapsed / RiseTime, 0.f, 1.f);
		ApplyRiseLocation(State->Character.Get(), *State, Alpha);
		return;
	}

	// 最高点：钉住高度，并锁定地面圈（只一次）
	ApplyRiseLocation(State->Character.Get(), *State, 1.f);
	if (!State->bHasLocked && State->StrikeActor.IsValid())
	{
		State->StrikeActor->LockAndArm();
		State->bHasLocked = true;
	}

	// 悬停结束再落回；落雷仍由 Actor.LockDelay 独立计时
	const float HoldElapsed = State->Elapsed - RiseTime;
	if (HoldElapsed >= HoldTime)
	{
		RestoreAndLand(State->Character.Get(), *State);
	}
}

void UCS_LightningSkyStrikeNotifyState::NotifyEnd(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	if (FCS_LightningSkyStrikeRuntime* State = ActiveStates.Find(MeshComp))
	{
		if (State->StrikeActor.IsValid() && !State->StrikeActor->HasLocked())
		{
			State->StrikeActor->CancelStrike();
		}

		RestoreAndLand(State->Character.Get(), *State);
		ActiveStates.Remove(MeshComp);
	}

	Super::NotifyEnd(MeshComp, Animation, EventReference);
}

FString UCS_LightningSkyStrikeNotifyState::GetNotifyName_Implementation() const
{
	return TEXT("天雷落击");
}
