#include "Notify/CS_NatureRootNotify.h"

#include "Actor/CS_NatureRootZone.h"
#include "Characters/CS_PlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

FString UCS_NatureRootNotify::GetNotifyName_Implementation() const
{
	return TEXT("自然扎根");
}

void UCS_NatureRootNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (!IsValid(PlayerPawn))
	{
		return;
	}

	if (const ACS_PlayerCharacter* PlayerChar = Cast<ACS_PlayerCharacter>(PlayerPawn))
	{
		if (PlayerChar->IsNatureRooted())
		{
			return;
		}
	}

	UClass* ZoneClass = RootZoneClass ? RootZoneClass.Get() : ACS_NatureRootZone::StaticClass();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = MeshComp->GetOwner();
	Params.Instigator = Cast<APawn>(MeshComp->GetOwner());

	ACS_NatureRootZone* Zone = World->SpawnActor<ACS_NatureRootZone>(ZoneClass, FTransform::Identity, Params);
	if (!Zone)
	{
		return;
	}

	Zone->StartZone(PlayerPawn, MeshComp->GetOwner());
}
