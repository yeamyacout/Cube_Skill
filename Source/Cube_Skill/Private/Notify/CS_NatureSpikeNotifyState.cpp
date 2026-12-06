#include "Notify/CS_NatureSpikeNotifyState.h"

#include "Camera/CS_NatureSpikeCameraShake.h"
#include "Camera/CameraModifier_CameraShake.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

namespace NatureSpikeNotify
{
	/**
	 * 复刻引擎 APlayerCameraManager::CalcRadialShakeScale 的线性衰减（Falloff = 1）。
	 *
	 * 之所以自己算：PlayWorldCameraShake 没有强度参数、也没有时长参数，
	 * 要传 FAddCameraShakeParams::DurationOverride 就只能自己遍历相机管理器。
	 */
	static float CalcRadialShakeScale(const FVector& CamLoc, const FVector& Epicenter,
		float InnerRadius, float OuterRadius)
	{
		if (InnerRadius < OuterRadius)
		{
			float DistPct = ((Epicenter - CamLoc).Size() - InnerRadius) / (OuterRadius - InnerRadius);
			DistPct = 1.f - FMath::Clamp(DistPct, 0.f, 1.f);
			return DistPct;
		}

		// 内外半径相等时退化成硬边界，和引擎行为一致。
		return ((Epicenter - CamLoc).SizeSquared() < FMath::Square(InnerRadius)) ? 1.f : 0.f;
	}

	static float DistPointToSegment2D(const FVector& Point, const FVector& SegA, const FVector& SegB)
	{
		const FVector P(Point.X, Point.Y, 0.f);
		const FVector A(SegA.X, SegA.Y, 0.f);
		const FVector B(SegB.X, SegB.Y, 0.f);
		const FVector AB = B - A;
		const float LenSq = AB.SizeSquared();
		if (LenSq <= KINDA_SMALL_NUMBER)
		{
			return FVector::Dist2D(P, A);
		}

		const float T = FMath::Clamp(FVector::DotProduct(P - A, AB) / LenSq, 0.f, 1.f);
		const FVector Closest = A + AB * T;
		return FVector::Dist2D(P, Closest);
	}
}

UCS_NatureSpikeNotifyState::UCS_NatureSpikeNotifyState()
{
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SpikeFinder(
		TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Attack_Line.NS_Free_Magic_Attack_Line"));
	if (SpikeFinder.Succeeded())
	{
		SpikeSystem = SpikeFinder.Object;
	}

	// 地刺破土是低频厚重震动，默认挂专门的地裂震动。
	SpikeCameraShake = UCS_NatureSpikeCameraShake::StaticClass();
}

FString UCS_NatureSpikeNotifyState::GetNotifyName_Implementation() const
{
	return TEXT("自然地刺");
}

void UCS_NatureSpikeNotifyState::NotifyBegin(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !OwnerActor)
	{
		return;
	}

	// 敌人朝前，不锁玩家
	FVector Dir = OwnerActor->GetActorForwardVector();
	Dir.Z = 0.f;
	if (!Dir.Normalize())
	{
		Dir = FVector::ForwardVector;
	}

	FVector Origin = OwnerActor->GetActorLocation();
	if (const ACharacter* OwnerChar = Cast<ACharacter>(OwnerActor))
	{
		if (const UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent())
		{
			Origin.Z -= Capsule->GetScaledCapsuleHalfHeight();
		}
	}
	Origin += Dir * FrontOffset;

	FCS_NatureSpikeRuntime& State = ActiveSpikes.FindOrAdd(MeshComp);
	State = FCS_NatureSpikeRuntime{};
	State.Origin = Origin;
	State.Dir = Dir;
	State.CoveredDistance = 0.f;
	State.PathDamageCooldown = 0.f;
	State.bTipHitApplied = false;

	// 特效只生成一次；后续 Tick 只推进伤害尖端
	SpawnFXOnce(World, State);

	// 震动只在破土瞬间放一次，不跟 Tick —— 一排地刺是连续破土，
	// 每帧都震会变成持续抖屏。
	PlaySpikeCameraShake(World, State.Origin);
}

void UCS_NatureSpikeNotifyState::PlaySpikeCameraShake(UWorld* World, const FVector& Epicenter) const
{
	if (!SpikeCameraShake || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 以地刺起点为震源，越靠近敌人脚下越强，路径末端衰减。
	const float Inner = MaxLength * FMath::Max(CameraShakeInnerRadiusScale, 0.f);
	const float Outer = FMath::Max(MaxLength * FMath::Max(CameraShakeOuterRadiusScale, 0.f), Inner);
	const float BaseScale = FMath::Max(CameraShakeScale, 0.f);

	if (BaseScale <= 0.f)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->PlayerCameraManager || !PC->IsLocalController())
		{
			continue;
		}

		const float DistScale = NatureSpikeNotify::CalcRadialShakeScale(
			PC->PlayerCameraManager->GetCameraLocation(), Epicenter, Inner, Outer);
		const float FinalScale = DistScale * BaseScale;
		if (FinalScale <= KINDA_SMALL_NUMBER)
		{
			// 圈外的人不该收到一个 0 强度的震动实例（白占一个槽位）。
			continue;
		}

		FAddCameraShakeParams Params;
		Params.Scale = FinalScale;
		if (CameraShakeDuration > 0.f)
		{
			// 只有这里能传时长覆盖；PlayWorldCameraShake 没有这个参数。
			Params.DurationOverride = CameraShakeDuration;
		}

		PC->PlayerCameraManager->StartCameraShake(SpikeCameraShake, Params);
	}
}

void UCS_NatureSpikeNotifyState::NotifyTick(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !OwnerActor)
	{
		return;
	}

	FCS_NatureSpikeRuntime* State = ActiveSpikes.Find(MeshComp);
	if (!State)
	{
		return;
	}

	const float MaxLen = FMath::Max(MaxLength, 10.f);
	State->CoveredDistance = FMath::Min(
		State->CoveredDistance + FMath::Max(AdvanceSpeed, 1.f) * FrameDeltaTime,
		MaxLen);

	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
	if (!Player || !Player->IsPlayerControlled())
	{
		return;
	}

	if (!State->bTipHitApplied && TipDamage > 0.f && IsPlayerNearTip(*State, Player))
	{
		ApplyDamageToPlayer(OwnerActor, Player, TipDamage);
		State->bTipHitApplied = true;
	}

	if (PathDamagePerTick > 0.f && IsPlayerNearPath(*State, Player))
	{
		State->PathDamageCooldown -= FrameDeltaTime;
		if (State->PathDamageCooldown <= 0.f)
		{
			ApplyDamageToPlayer(OwnerActor, Player, PathDamagePerTick);
			State->PathDamageCooldown = FMath::Max(PathDamageInterval, 0.05f);
		}
	}
	else
	{
		State->PathDamageCooldown = 0.f;
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebug)
	{
		const FVector Tip = State->Origin + State->Dir * State->CoveredDistance;
		DrawDebugLine(World, State->Origin, Tip, FColor::Green, false, -1.f, 0, 2.f);
		DrawDebugSphere(World, Tip, HitRadius, 12, FColor::Orange, false, -1.f, 0, 1.5f);
	}
#endif
}

void UCS_NatureSpikeNotifyState::NotifyEnd(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	ActiveSpikes.Remove(MeshComp);
}

void UCS_NatureSpikeNotifyState::SpawnFXOnce(
	UWorld* World,
	const FCS_NatureSpikeRuntime& State) const
{
	if (!World || !SpikeSystem)
	{
		return;
	}

	const FRotator Rot = State.Dir.Rotation() + RotationOffset;

	UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World,
		SpikeSystem,
		State.Origin,
		Rot,
		FVector(FXScale),
		true,
		true,
		ENCPoolMethod::None,
		false);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebug)
	{
		DrawDebugSphere(World, State.Origin, 25.f, 8, FColor::Cyan, false, 1.2f, 0, 1.5f);
		DrawDebugDirectionalArrow(
			World,
			State.Origin,
			State.Origin + State.Dir * 150.f,
			40.f,
			FColor::Cyan,
			false,
			1.2f,
			0,
			3.f);
	}
#endif
}

bool UCS_NatureSpikeNotifyState::IsPlayerNearPath(
	const FCS_NatureSpikeRuntime& State,
	const AActor* Player) const
{
	if (!Player || State.CoveredDistance <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const FVector Tip = State.Origin + State.Dir * State.CoveredDistance;
	return NatureSpikeNotify::DistPointToSegment2D(Player->GetActorLocation(), State.Origin, Tip)
		<= HitRadius;
}

bool UCS_NatureSpikeNotifyState::IsPlayerNearTip(
	const FCS_NatureSpikeRuntime& State,
	const AActor* Player) const
{
	if (!Player)
	{
		return false;
	}

	const FVector Tip = State.Origin + State.Dir * State.CoveredDistance;
	return FVector::Dist2D(Player->GetActorLocation(), Tip) <= HitRadius;
}

void UCS_NatureSpikeNotifyState::ApplyDamageToPlayer(
	AActor* OwnerActor,
	AActor* Player,
	float Damage) const
{
	if (!Player || Damage <= 0.f)
	{
		return;
	}

	AController* InstigatorController = nullptr;
	if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		InstigatorController = OwnerPawn->GetController();
	}

	UGameplayStatics::ApplyDamage(Player, Damage, InstigatorController, OwnerActor, nullptr);
}
