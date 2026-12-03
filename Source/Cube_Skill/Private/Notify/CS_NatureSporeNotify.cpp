#include "Notify/CS_NatureSporeNotify.h"

#include "Actor/CS_NatureSummonCircle.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "UObject/ConstructorHelpers.h"

UCS_NatureSporeNotify::UCS_NatureSporeNotify()
{
	static ConstructorHelpers::FClassFinder<APawn> MinionFinder(TEXT("/Game/Character/BP_Enemy2"));
	if (MinionFinder.Succeeded())
	{
		MinionClass = MinionFinder.Class;
	}
}

FString UCS_NatureSporeNotify::GetNotifyName_Implementation() const
{
	return TEXT("自然孢子召唤");
}

void UCS_NatureSporeNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	// 上限只从召唤者身上读；这里提前拦一次，避免白生成一座阵。
	if (!ACS_NatureSummonCircle::CanSummonMore(World, OwnerActor))
	{
		return;
	}

	// 从脚底高度往前放阵，避免以胶囊中心为原点导致整套升起停在半空。
	FVector SpawnLoc = OwnerActor->GetActorLocation();
	if (const ACharacter* OwnerChar = Cast<ACharacter>(OwnerActor))
	{
		if (const UCapsuleComponent* Cap = OwnerChar->GetCapsuleComponent())
		{
			SpawnLoc.Z -= Cap->GetScaledCapsuleHalfHeight();
		}
	}
	SpawnLoc += OwnerActor->GetActorForwardVector() * ForwardOffset;

	UClass* CircleClass = SummonCircleClass ? SummonCircleClass.Get() : ACS_NatureSummonCircle::StaticClass();

	FActorSpawnParameters Params;
	Params.Owner = OwnerActor;
	Params.Instigator = Cast<APawn>(OwnerActor);
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACS_NatureSummonCircle* Circle = World->SpawnActor<ACS_NatureSummonCircle>(
		CircleClass,
		SpawnLoc,
		OwnerActor->GetActorRotation(),
		Params);
	if (!Circle)
	{
		return;
	}

	Circle->StartSummon(OwnerActor, MinionClass);
}
