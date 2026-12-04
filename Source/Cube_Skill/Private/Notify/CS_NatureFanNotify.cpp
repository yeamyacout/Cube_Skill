#include "Notify/CS_NatureFanNotify.h"

#include "Camera/CS_NatureFanCameraShake.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

UCS_NatureFanNotify::UCS_NatureFanNotify()
{
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> FanFinder(
		TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Attack2.NS_Free_Magic_Attack2"));
	if (FanFinder.Succeeded())
	{
		FanSystem = FanFinder.Object;
	}

	// 扇飞是风压推击，默认就挂自然专用的中频震动。
	FanCameraShake = UCS_NatureFanCameraShake::StaticClass();
}

FString UCS_NatureFanNotify::GetNotifyName_Implementation() const
{
	return TEXT("自然扇飞");
}

void UCS_NatureFanNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	const FVector Origin = OwnerActor->GetActorLocation();
	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	ACS_PlayerCharacter* Player = Cast<ACS_PlayerCharacter>(PlayerPawn);

	// 特效：有玩家就播——敌人与玩家中点，朝向玩家（水平）
	if (FanSystem && Player)
	{
		const FVector PlayerLoc = Player->GetActorLocation();
		const FVector Mid = (Origin + PlayerLoc) * 0.5f;

		FVector ToPlayer = PlayerLoc - Origin;
		ToPlayer.Z = 0.f;
		const FRotator FXRot = ToPlayer.IsNearlyZero()
			? OwnerActor->GetActorRotation()
			: ToPlayer.Rotation();

		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			FanSystem,
			Mid,
			FXRot,
			FVector(FanFXScale),
			true,
			true,
			ENCPoolMethod::AutoRelease,
			true);

#if ENABLE_DRAW_DEBUG
		if (bDrawDebug)
		{
			DrawDebugSphere(World, Mid, 30.f, 12, FColor::Magenta, false, 1.5f, 0, 2.f);
			DrawDebugDirectionalArrow(World, Mid, Mid + FXRot.Vector() * 150.f, 40.f, FColor::Magenta, false, 1.5f, 0, 3.f);
		}
#endif
	}

	// 推力：仅扇形内
	if (!Player || !Player->IsPlayerControlled())
	{
		return;
	}

	FVector Forward = OwnerActor->GetActorForwardVector();
	Forward.Z = 0.f;
	if (!Forward.Normalize())
	{
		return;
	}

	FVector ToPlayer = Player->GetActorLocation() - Origin;
	ToPlayer.Z = 0.f;
	const float DistSq = ToPlayer.SizeSquared();
	const float RangeSq = FMath::Square(FanRange);
	if (DistSq > RangeSq || DistSq <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const FVector ToPlayerDir = ToPlayer.GetSafeNormal();
	const float HalfAngleRad = FMath::DegreesToRadians(FMath::Clamp(FanAngleDegrees, 1.f, 360.f) * 0.5f);
	if (FVector::DotProduct(Forward, ToPlayerDir) < FMath::Cos(HalfAngleRad))
	{
		return;
	}

	const FVector LaunchVel(ToPlayerDir.X * PushSpeed, ToPlayerDir.Y * PushSpeed, 0.f);
	Player->LaunchCharacter(LaunchVel, true, false);

	// 震动放在真被推飞之后：扇形外的玩家不该被震，只有吃到推力才反馈。
	// 专用服务器不渲染画面，跳过。
	if (FanCameraShake && World->GetNetMode() != NM_DedicatedServer)
	{
		const float Inner = FanRange * FMath::Max(CameraShakeInnerRadiusScale, 0.f);
		const float Outer = FanRange * FMath::Max(CameraShakeOuterRadiusScale, 0.f);

		// PlayWorldCameraShake 只对本地玩家生效，并按内外圈线性衰减。
		UGameplayStatics::PlayWorldCameraShake(
			World,
			FanCameraShake,
			Origin,
			Inner,
			FMath::Max(Outer, Inner),
			FMath::Max(CameraShakeScale, 0.f),
			false);
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebug)
	{
		const FVector LeftDir = Forward.RotateAngleAxis(-FanAngleDegrees * 0.5f, FVector::UpVector);
		const FVector RightDir = Forward.RotateAngleAxis(FanAngleDegrees * 0.5f, FVector::UpVector);
		DrawDebugSphere(World, Origin, FanRange, 24, FColor::Emerald, false, 1.5f, 0, 1.5f);
		DrawDebugLine(World, Origin, Origin + LeftDir * FanRange, FColor::Green, false, 1.5f, 0, 2.f);
		DrawDebugLine(World, Origin, Origin + RightDir * FanRange, FColor::Green, false, 1.5f, 0, 2.f);
		DrawDebugLine(World, Origin, Origin + Forward * FanRange, FColor::Yellow, false, 1.5f, 0, 2.f);
		DrawDebugDirectionalArrow(
			World,
			Player->GetActorLocation(),
			Player->GetActorLocation() + ToPlayerDir * 120.f,
			40.f,
			FColor::Cyan,
			false,
			1.5f,
			0,
			3.f);
	}
#endif
}
