#include "AI/Task/CS_BTTask_OrbitAroundTarget.h"

#include "AIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/Optional.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"

namespace
{
	bool ProjectOrbitPoint(const APawn* Pawn, FVector& InOutPoint)
	{
		UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(Pawn->GetWorld());
		if (!NavSys)
		{
			return false;
		}

		FNavLocation Projected;
		if (!NavSys->ProjectPointToNavigation(InOutPoint, Projected, FVector(250.f, 250.f, 400.f), &Pawn->GetNavAgentPropertiesRef()))
		{
			return false;
		}

		InOutPoint = Projected.Location;
		return true;
	}

	FVector ComputeLeadPointOnRing(const FVector& SelfLocation, const FVector& TargetLocation, float OrbitDir,
		float OrbitRadius, float LeadDistance, const FVector& FallbackForward)
	{
		FVector Away = (SelfLocation - TargetLocation).GetSafeNormal2D();
		if (Away.IsNearlyZero())
		{
			Away = (-FallbackForward).GetSafeNormal2D();
			if (Away.IsNearlyZero())
			{
				Away = FVector::ForwardVector;
			}
		}

		// OrbitDir 从 +1 插到 -1 时经过 0：超前收束再反向拉开，形成弯道掉头。
		const float Angle = FMath::Atan2(Away.Y, Away.X);
		const float LeadAngle = OrbitDir * (LeadDistance / FMath::Max(OrbitRadius, 1.f));
		const float GoalAngle = Angle + LeadAngle;
		FVector Goal = TargetLocation + FVector(FMath::Cos(GoalAngle), FMath::Sin(GoalAngle), 0.f) * OrbitRadius;
		Goal.Z = SelfLocation.Z;
		return Goal;
	}

	float GetPawnHorizontalSpeed(const APawn* Pawn)
	{
		if (const ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			if (const UCharacterMovementComponent* Move = Character->GetCharacterMovement())
			{
				return Move->Velocity.Size2D();
			}
		}
		return Pawn->GetVelocity().Size2D();
	}
}

UCS_BTTask_OrbitAroundTarget::UCS_BTTask_OrbitAroundTarget()
{
	NodeName = TEXT("围圈绕行");
	bNotifyTick = true;
	bNotifyTaskFinished = true;
	INIT_TASK_NODE_NOTIFY_FLAGS();

	TargetKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UCS_BTTask_OrbitAroundTarget, TargetKey), AActor::StaticClass());
	TargetKey.SelectedKeyName = TEXT("Target");
}

void UCS_BTTask_OrbitAroundTarget::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* BBAsset = GetBlackboardAsset())
	{
		TargetKey.ResolveSelectedKey(*BBAsset);
	}
	else
	{
		TargetKey.InvalidateResolvedKey();
	}
}

void UCS_BTTask_OrbitAroundTarget::RequestReverse(FCS_OrbitAroundTargetMemory& Memory) const
{
	if (Memory.SideChangeCooldown > 0.f)
	{
		return;
	}

	const float From = FMath::IsNearlyZero(Memory.TargetDir) ? Memory.OrbitDir : Memory.TargetDir;
	Memory.TargetDir = (From >= 0.f) ? -1.f : 1.f;
	Memory.SideChangeCooldown = MinTimeBetweenReverses;
	Memory.StuckTimer = 0.f;
}

bool UCS_BTTask_OrbitAroundTarget::UpdateOrbitMove(UBehaviorTreeComponent& OwnerComp,
	FCS_OrbitAroundTargetMemory& Memory, float DeltaSeconds, bool bForceRepath) const
{
	AAIController* Controller = OwnerComp.GetAIOwner();
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	UBlackboardComponent* BlackboardComp = OwnerComp.GetBlackboardComponent();
	if (!Controller || !Pawn || !BlackboardComp || !TargetKey.IsSet())
	{
		return false;
	}

	AActor* Target = Cast<AActor>(BlackboardComp->GetValueAsObject(TargetKey.SelectedKeyName));
	if (!IsValid(Target))
	{
		return false;
	}

	if (FMath::IsNearlyZero(Memory.TargetDir))
	{
		Memory.TargetDir = FMath::RandBool() ? 1.f : -1.f;
		Memory.OrbitDir = Memory.TargetDir;
	}

	Memory.SideChangeCooldown = FMath::Max(0.f, Memory.SideChangeCooldown - DeltaSeconds);
	Memory.OrbitDir = FMath::FInterpTo(Memory.OrbitDir, Memory.TargetDir, DeltaSeconds, ReverseInterpSpeed);

	const float Speed2D = GetPawnHorizontalSpeed(Pawn);
	const bool bLooksStuck = Speed2D < StuckSpeedThreshold
		&& Memory.bHasLastGoal
		&& FVector::Dist2D(Pawn->GetActorLocation(), Memory.LastGoal) > AcceptanceRadius * 2.5f;

	if (bLooksStuck)
	{
		Memory.StuckTimer += DeltaSeconds;
		if (Memory.StuckTimer >= StuckTimeBeforeReverse)
		{
			RequestReverse(Memory);
		}
	}
	else
	{
		Memory.StuckTimer = 0.f;
	}

	Memory.TimeSinceRepath += DeltaSeconds;
	const bool bReversing = FMath::Abs(Memory.OrbitDir - Memory.TargetDir) > 0.05f;
	// 换向时略加密重寻路，但仍有间隔，避免每帧 RequestMove。
	const float Interval = bReversing ? FMath::Min(RepathInterval, 0.1f) : RepathInterval;
	const bool bTimeForRepath = bForceRepath || Memory.TimeSinceRepath >= Interval;

	auto BuildGoal = [&](float DirScale, float LeadScale) -> TOptional<FVector>
	{
		FVector Goal = ComputeLeadPointOnRing(
			Pawn->GetActorLocation(),
			Target->GetActorLocation(),
			DirScale,
			OrbitRadius,
			OrbitLeadDistance * LeadScale,
			Pawn->GetActorForwardVector());
		if (!ProjectOrbitPoint(Pawn, Goal))
		{
			return {};
		}
		return Goal;
	};

	TOptional<FVector> GoalOpt = BuildGoal(Memory.OrbitDir, 1.f);
	if (!GoalOpt.IsSet())
	{
		GoalOpt = BuildGoal(Memory.OrbitDir, 0.35f);
		if (!GoalOpt.IsSet())
		{
			RequestReverse(Memory);
			GoalOpt = BuildGoal(Memory.TargetDir, 0.5f);
			if (!GoalOpt.IsSet())
			{
				return false;
			}
		}
	}

	const FVector Goal = GoalOpt.GetValue();
	const bool bGoalMovedEnough = !Memory.bHasLastGoal
		|| FVector::Dist2D(Goal, Memory.LastGoal) >= RepathMinDelta;

	if (!bTimeForRepath || !bGoalMovedEnough)
	{
		return true;
	}

	FAIMoveRequest MoveRequest;
	MoveRequest.SetGoalLocation(Goal);
	MoveRequest.SetAcceptanceRadius(AcceptanceRadius);
	MoveRequest.SetUsePathfinding(true);
	MoveRequest.SetProjectGoalLocation(false);
	MoveRequest.SetCanStrafe(true);
	MoveRequest.SetReachTestIncludesAgentRadius(true);
	MoveRequest.SetReachTestIncludesGoalRadius(false);
	MoveRequest.SetNavigationFilter(Controller->GetDefaultNavigationFilterClass());

	const FPathFollowingRequestResult Result = Controller->MoveTo(MoveRequest);
	if (Result.Code == EPathFollowingRequestResult::Failed)
	{
		RequestReverse(Memory);
		Memory.TimeSinceRepath = 0.f;
		return true;
	}

	Memory.LastGoal = Goal;
	Memory.bHasLastGoal = true;
	Memory.TimeSinceRepath = 0.f;
	return true;
}

EBTNodeResult::Type UCS_BTTask_OrbitAroundTarget::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	FCS_OrbitAroundTargetMemory* Memory = CastInstanceNodeMemory<FCS_OrbitAroundTargetMemory>(NodeMemory);
	*Memory = FCS_OrbitAroundTargetMemory();

	if (!UpdateOrbitMove(OwnerComp, *Memory, 0.f, true))
	{
		return EBTNodeResult::Failed;
	}

	return EBTNodeResult::InProgress;
}

void UCS_BTTask_OrbitAroundTarget::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	FCS_OrbitAroundTargetMemory* Memory = CastInstanceNodeMemory<FCS_OrbitAroundTargetMemory>(NodeMemory);
	if (!UpdateOrbitMove(OwnerComp, *Memory, DeltaSeconds, false))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
	}
}

EBTNodeResult::Type UCS_BTTask_OrbitAroundTarget::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	if (AAIController* Controller = OwnerComp.GetAIOwner())
	{
		Controller->StopMovement();
	}
	return EBTNodeResult::Aborted;
}
