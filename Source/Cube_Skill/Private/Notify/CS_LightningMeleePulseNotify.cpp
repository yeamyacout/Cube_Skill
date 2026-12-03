#include "Notify/CS_LightningMeleePulseNotify.h"

#include "Actor/CS_LightningMeleePulseActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"

void UCS_LightningMeleePulseNotify::Notify(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = OwnerActor ? OwnerActor->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = OwnerActor;
	SpawnParams.Instigator = Cast<APawn>(OwnerActor);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* UseClass = PulseActorClass ? PulseActorClass.Get() : ACS_LightningMeleePulseActor::StaticClass();
	World->SpawnActor<ACS_LightningMeleePulseActor>(
		UseClass,
		OwnerActor->GetActorLocation(),
		OwnerActor->GetActorRotation(),
		SpawnParams);
}

FString UCS_LightningMeleePulseNotify::GetNotifyName_Implementation() const
{
	return TEXT("近身雷电脉冲");
}
