#include "Notify/CS_LightningArcNotify.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Projectile/CS_LightningArcProjectile.h"

void UCS_LightningArcNotify::Notify(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !MeshComp->DoesSocketExist(SocketName))
	{
		return;
	}

	const FVector SpawnLocation = MeshComp->GetSocketLocation(SocketName);

	FVector Direction = FVector::ZeroVector;
	if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		FVector TargetLocation = PlayerPawn->GetActorLocation();
		if (const ACharacter* PlayerCharacter = Cast<ACharacter>(PlayerPawn))
		{
			if (const UCapsuleComponent* Capsule = PlayerCharacter->GetCapsuleComponent())
			{
				TargetLocation.Z += Capsule->GetScaledCapsuleHalfHeight() * ChestHeightScale;
			}
		}
		Direction = TargetLocation - SpawnLocation;
	}

	if (Direction.IsNearlyZero())
	{
		Direction = OwnerActor->GetActorForwardVector();
	}
	Direction = Direction.GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = OwnerActor;
	SpawnParams.Instigator = Cast<APawn>(OwnerActor);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	UClass* UseClass = ProjectileClass ? ProjectileClass.Get() : ACS_LightningArcProjectile::StaticClass();
	ACS_LightningArcProjectile* Projectile = World->SpawnActor<ACS_LightningArcProjectile>(
		UseClass,
		FTransform(Direction.Rotation(), SpawnLocation),
		SpawnParams);
	if (Projectile)
	{
		Projectile->LaunchInDirection(Direction);
	}
}

FString UCS_LightningArcNotify::GetNotifyName_Implementation() const
{
	return TEXT("发射电弧球");
}
