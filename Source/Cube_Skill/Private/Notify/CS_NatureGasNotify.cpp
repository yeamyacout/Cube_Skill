#include "Notify/CS_NatureGasNotify.h"

#include "Actor/CS_NatureGasProjectile.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

UCS_NatureGasNotify::UCS_NatureGasNotify()
{
	static ConstructorHelpers::FClassFinder<ACS_NatureGasProjectile> ProjFinder(
		TEXT("/Game/Projectile/Enemy/BP_NatureGasProjectile"));
	if (ProjFinder.Succeeded())
	{
		ProjectileClass = ProjFinder.Class;
	}
}

void UCS_NatureGasNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	if (!MeshComp->DoesSocketExist(SocketName))
	{
		return;
	}

	const FVector SpawnLocation = MeshComp->GetSocketLocation(SocketName);

	// 默认向前；有玩家则瞄准脚底。
	FVector AimLocation = SpawnLocation + OwnerActor->GetActorForwardVector() * 600.f;
	if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		AimLocation = PlayerPawn->GetActorLocation();
		if (const ACharacter* PlayerChar = Cast<ACharacter>(PlayerPawn))
		{
			if (const UCapsuleComponent* Capsule = PlayerChar->GetCapsuleComponent())
			{
				AimLocation.Z -= Capsule->GetScaledCapsuleHalfHeight();
			}
		}
		// 略抬高，避免目标点陷进地面导致贴地擦飞。
		AimLocation.Z += 5.f;
	}

	FActorSpawnParameters Params;
	Params.Owner = OwnerActor;
	Params.Instigator = Cast<APawn>(OwnerActor);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* UseClass = ProjectileClass.Get();
	if (!UseClass)
	{
		UseClass = StaticLoadClass(
			ACS_NatureGasProjectile::StaticClass(),
			nullptr,
			TEXT("/Game/Projectile/Enemy/BP_NatureGasProjectile.BP_NatureGasProjectile_C"));
	}
	if (!UseClass)
	{
		UseClass = ACS_NatureGasProjectile::StaticClass();
	}

	const FRotator SpawnRotation = (AimLocation - SpawnLocation).Rotation();
	ACS_NatureGasProjectile* Projectile = World->SpawnActor<ACS_NatureGasProjectile>(
		UseClass,
		SpawnLocation,
		SpawnRotation,
		Params);
	if (!Projectile)
	{
		return;
	}

	Projectile->LaunchToward(AimLocation);
}

FString UCS_NatureGasNotify::GetNotifyName_Implementation() const
{
	return TEXT("自然毒气投掷");
}
