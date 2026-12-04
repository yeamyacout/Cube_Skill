// Fill out your copyright notice in the Description page of Project Settings.


#include "Editor/CS_DumpCubeConfigCommandlet.h"

#include "Components/SphereComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "UObject/UnrealType.h"

UCS_DumpCubeConfigCommandlet::UCS_DumpCubeConfigCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}


int32 UCS_DumpCubeConfigCommandlet::Main(const FString& Params)
{
	(void)Params;

	const TCHAR* ClassPaths[] =
	{
		TEXT("/Game/Projectile/BP_FireCube.BP_FireCube_C"),
		TEXT("/Game/Projectile/BP_LightningCube.BP_LightningCube_C"),
		TEXT("/Game/Projectile/BP_NatureCube.BP_NatureCube_C"),
		TEXT("/Game/Projectile/BP_CubeProjectile.BP_CubeProjectile_C")
	};

	for (const TCHAR* ClassPath : ClassPaths)
	{
		UClass* Class = LoadObject<UClass>(nullptr, ClassPath);
		if (!Class)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Dump] 找不到类：%s"), ClassPath);
			continue;
		}

		UObject* CDO = Class->GetDefaultObject();
		UE_LOG(LogTemp, Display, TEXT("[Dump] ===== %s（父类 %s）====="),
			*Class->GetName(), *GetNameSafe(Class->GetSuperClass()));

		auto DumpBool = [Class, CDO](const TCHAR* PropName)
		{
			if (FBoolProperty* Prop = FindFProperty<FBoolProperty>(Class, PropName))
			{
				UE_LOG(LogTemp, Display, TEXT("[Dump]   %s = %d"),
					PropName, Prop->GetPropertyValue_InContainer(CDO) ? 1 : 0);
			}
		};

		auto DumpFloat = [Class, CDO](const TCHAR* PropName)
		{
			if (FFloatProperty* Prop = FindFProperty<FFloatProperty>(Class, PropName))
			{
				UE_LOG(LogTemp, Display, TEXT("[Dump]   %s = %.2f"),
					PropName, Prop->GetPropertyValue_InContainer(CDO));
			}
		};

		DumpBool(TEXT("bEnableCollisionDetection"));
		DumpBool(TEXT("bEnablePhysicsOnImpact"));
		DumpBool(TEXT("bEnableEnemyKnockback"));
		DumpBool(TEXT("bEnableBaseEnemyDetection"));
		DumpBool(TEXT("bRecallOnAnyImpact"));
		DumpBool(TEXT("bIgnoreOwner"));
		DumpFloat(TEXT("RecallDelayAfterHit"));
		DumpFloat(TEXT("CubeSize"));
		DumpFloat(TEXT("InitialSpeed"));
		DumpFloat(TEXT("MaxTravelDistanceMeters"));
		DumpFloat(TEXT("EnemyDetectRadius"));

		if (FObjectProperty* Prop = FindFProperty<FObjectProperty>(Class, TEXT("CollisionComponent")))
		{
			if (USphereComponent* Sphere = Cast<USphereComponent>(
				Prop->GetObjectPropertyValue_InContainer(CDO)))
			{
				UE_LOG(LogTemp, Display,
					TEXT("[Dump]   Collision：Enabled=%d Radius=%.1f WorldStatic=%d Pawn=%d"),
					(int32)Sphere->GetCollisionEnabled(),
					Sphere->GetUnscaledSphereRadius(),
					(int32)Sphere->GetCollisionResponseToChannel(ECC_WorldStatic),
					(int32)Sphere->GetCollisionResponseToChannel(ECC_Pawn));
			}
		}

		if (FObjectProperty* Prop = FindFProperty<FObjectProperty>(Class, TEXT("ProjectileMovement")))
		{
			if (UProjectileMovementComponent* Move = Cast<UProjectileMovementComponent>(
				Prop->GetObjectPropertyValue_InContainer(CDO)))
			{
				UE_LOG(LogTemp, Display,
					TEXT("[Dump]   Movement：Sweep=%d Bounce=%d Bounciness=%.2f"),
					Move->bSweepCollision ? 1 : 0,
					Move->bShouldBounce ? 1 : 0,
					Move->Bounciness);
			}
		}
	}

	return 0;
}
