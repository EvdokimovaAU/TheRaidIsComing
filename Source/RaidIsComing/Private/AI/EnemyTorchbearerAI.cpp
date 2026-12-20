
#include "AI/EnemyTorchbearerAI.h"
#include "EnemyCombatNavigation.h"
#include "AI/BurningComponent.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"

#include "Construction/RICBuilding.h"
#include "Construction/RICBuildTypes.h"

#include "Animation/AnimInstance.h"
#include "Components/PointLightComponent.h"
#include "NiagaraComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

// CONSTRUCTOR

AEnemyTorchbearerAI::AEnemyTorchbearerAI()
{
    PrimaryActorTick.bCanEverTick = false;

    bAutoStartMovement = true;
    MovementSpeed = 300.f;
    AcceptanceRadius = 120.f;
}


void AEnemyTorchbearerAI::ApplyEnemyBalance()
{
    Super::ApplyEnemyBalance();

    AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this);

    if (!IsValid(Balance))
    {
        return;
    }

    const FTorchbearerBalanceSettings& Settings =
        Balance->Torchbearer;

    FireRange =
        FMath::Max(0.0f, Settings.FireRange);

    IgniteDelay =
        FMath::Max(0.01f, Settings.IgniteDelay);

    ReigniteDelay =
        FMath::Max(0.0f, Settings.ReigniteDelay);

    WallDetectionDistance =
        FMath::Max(0.0f, Settings.WallDetectionDistance);

    UE_LOG(LogTemp, Log,
        TEXT("[Torchbearer] Balance applied | FireRange=%.1f IgniteDelay=%.2f ReigniteDelay=%.2f"),
        FireRange,
        IgniteDelay,
        ReigniteDelay);
}


// BEGIN PLAY

void AEnemyTorchbearerAI::BeginPlay()
{
    Super::BeginPlay();

    if (auto* Flame = FindComponentByClass<UNiagaraComponent>(); Flame && Flame->GetAsset() &&
        GetNetMode() != NM_DedicatedServer)
    {
        auto* Glow = NewObject<UPointLightComponent>(this);
        Glow->SetupAttachment(Flame);
        Glow->SetCastShadows(false);
        Glow->SetLightColor(FLinearColor(1.f, 0.32f, 0.07f));
        Glow->SetIntensityUnits(ELightUnits::Lumens);
        Glow->SetIntensity(85.f);
        Glow->SetAttenuationRadius(190.f);
        Glow->RegisterComponent();
    }

    GetWorldTimerManager().SetTimer(
        BehaviorTimer,
        this,
        &AEnemyTorchbearerAI::UpdateBehavior,
        FMath::Max(CheckInterval, 0.05f),
        true
    );

    UE_LOG(LogTemp, Warning,
        TEXT("[Torchbearer] Initialized: %s"),
        *GetName());
}

// BURNING COMPONENT

UBurningComponent*
AEnemyTorchbearerAI::GetBurningComponent(
    AActor* Actor) const
{
    return IsValid(Actor)
        ? Actor->FindComponentByClass<UBurningComponent>()
        : nullptr;
}

bool AEnemyTorchbearerAI::ApproachFireTarget(ARICBuilding* Building)
{
    if (EnemyCombatNavigation::CanAttack(this, Building, FireRange))
    {
        FireApproachTarget.Reset();
        return true;
    }

    auto* AI = Cast<AAIController>(GetController());
    const float Now = GetWorld()->GetTimeSeconds();
    if (!AI) return false;
    const bool bExistingApproach = FireApproachTarget.Get() == Building;
    const FVector Position = GetActorLocation();
    if (bExistingApproach)
    {
        if (FVector::DistSquared2D(Position, LastFireApproachPosition) >= FMath::Square(5.f))
        {
            LastFireApproachPosition = Position;
            LastFireApproachProgressTime = Now;
        }
        if (AI->GetMoveStatus() == EPathFollowingStatus::Moving && Now - LastFireApproachProgressTime < 6.f)
            return false;
    }
    if (Now < NextFireApproachTime) return false;
    NextFireApproachTime = Now + 1.f;

    TArray<FVector> RejectedGoals;
    if (bExistingApproach) RejectedGoals.Add(FireApproachGoal);
    FVector Destination;
    if ((!bExistingApproach || !bRetriedFireApproach) &&
        EnemyCombatNavigation::FindApproach(this, Building, FireRange, Destination, RejectedGoals, 40.f) &&
        AI->MoveToLocation(Destination, EnemyCombatNavigation::AcceptanceRadius,
            false, true, false, false, nullptr, false) == EPathFollowingRequestResult::RequestSuccessful)
    {
        FireApproachTarget = Building;
        FireApproachGoal = Destination;
        LastFireApproachPosition = Position;
        LastFireApproachProgressTime = Now;
        bRetriedFireApproach = bExistingApproach;
        return false;
    }
    if (Building->BuildingType == ERICBuildingType::Barrier) RejectedFireWalls.Add(Building, Now + 4.f);
    FireApproachTarget.Reset();
    FireTarget.Reset();
    StopMovement();
    ResumeMovement();
    return false;
}

// FIND WALL AHEAD

ARICBuilding*
AEnemyTorchbearerAI::FindWallAhead() const
{
    if (!GetWorld() || !IsValid(Capitol))
        return nullptr;

    const FVector Start = GetActorLocation();

    FVector Direction = GetVelocity();
    Direction.Z = 0.f;

    if (!Direction.Normalize())
    {
        Direction =
            Capitol->GetActorLocation() - Start;

        Direction.Z = 0.f;

        if (!Direction.Normalize())
            return nullptr;
    }

    ARICBuilding* BestWall = nullptr;

    float BestDistance =
        TNumericLimits<float>::Max();

    for (TActorIterator<ARICBuilding> It(
        GetWorld()); It; ++It)
    {
        ARICBuilding* Building = *It;

        if (!IsValid(Building) ||
            !Building->IsAlive() ||
            !Building->IsDestructible() ||
            Building->BuildingType !=
            ERICBuildingType::Barrier)
        {
            continue;
        }

        if (RejectedFireWalls.Contains(Building) || !GetBurningComponent(Building))
            continue;

        const FBox Bounds =
            Building->GetComponentsBoundingBox();

        const FVector Closest(
            FMath::Clamp(
                Start.X,
                Bounds.Min.X,
                Bounds.Max.X
            ),
            FMath::Clamp(
                Start.Y,
                Bounds.Min.Y,
                Bounds.Max.Y
            ),
            Start.Z
        );

        FVector Offset = Closest - Start;
        Offset.Z = 0.f;

        const float Distance = Offset.Size();

        if (Distance > WallDetectionDistance ||
            Distance >= BestDistance)
        {
            continue;
        }

        if (!Offset.IsNearlyZero() &&
            FVector::DotProduct(
                Direction,
                Offset.GetSafeNormal()
            ) < 0.25f)
        {
            continue;
        }

        BestDistance = Distance;
        BestWall = Building;
    }

    return BestWall;
}

// UPDATE BEHAVIOR

void AEnemyTorchbearerAI::UpdateBehavior()
{
    if (!IsAlive() || bPreparingIgnition)
        return;

    const float Now = GetWorld()->GetTimeSeconds();
    for (auto It = RejectedFireWalls.CreateIterator(); It; ++It)
        if (!It.Key().IsValid() || Now >= It.Value()) It.RemoveCurrent();

    // If the current target exists, handle it.
    if (ARICBuilding* Building = FireTarget.Get())
    {
        if (!Building->IsAlive())
        {
            UE_LOG(LogTemp, Warning,
                TEXT("[Torchbearer] Target destroyed: %s"),
                *GetNameSafe(Building));

            FireTarget.Reset();
            bHasIgnitedTarget = false;

            ResumeMovement();
            return;
        }

        UBurningComponent* Burning =
            GetBurningComponent(Building);

        if (!Burning)
        {
            FireTarget.Reset();
            bHasIgnitedTarget = false;

            ResumeMovement();
            return;
        }

        if (!ApproachFireTarget(Building)) return;
        StopMovement();

        // Wait until the current fire ends.
        if (Burning->IsBurning())
        {
            return;
        }

        // Pause after the previous ignition.
        if (GetWorld()->GetTimeSeconds() <
            NextIgnitionAllowedTime)
        {
            return;
        }

        // Start another ignition.
        StartIgnition(Building);
        return;
    }

    // CAPITOL

    ARICBuilding* CapitolBuilding =
        Cast<ARICBuilding>(Capitol.Get());

    if (IsValid(CapitolBuilding) &&
        CapitolBuilding->IsAlive())
    {
        const float Distance =
            EnemyCombatNavigation::SurfaceDistance(GetActorLocation(), CapitolBuilding);

        if (Distance <= FireRange)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("[Torchbearer] Capitol reached. "
                    "Distance: %.1f"),
                Distance);

            StartIgnition(CapitolBuilding);
            return;
        }
    }

    // WALL

    if (ARICBuilding* Wall = FindWallAhead())
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[Torchbearer] Wall detected: %s"),
            *GetNameSafe(Wall));

        StartIgnition(Wall);
        return;
    }

    // A navmesh rebuild can abort an otherwise successful move after it was issued.
    if (const auto* AI = Cast<AAIController>(GetController());
        AI && AI->GetMoveStatus() == EPathFollowingStatus::Idle && IsValid(CurrentTarget))
    {
        if (IsValid(CapitolBuilding) && CapitolBuilding->IsAlive() && GetBurningComponent(CapitolBuilding))
            StartIgnition(CapitolBuilding);
        else
            MoveToTarget();
    }
}

// START IGNITION

void AEnemyTorchbearerAI::StartIgnition(
    ARICBuilding* Building)
{
    if (!IsAlive() ||
        !IsValid(Building) ||
        !Building->IsAlive() ||
        bPreparingIgnition)
    {
        return;
    }

    UBurningComponent* Burning =
        GetBurningComponent(Building);

    if (!Burning)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[Torchbearer] Missing BurningComponent: %s"),
            *GetNameSafe(Building));

        return;
    }

    FireTarget = Building;
    if (!ApproachFireTarget(Building)) return;

    StopMovement();

    if (UCharacterMovementComponent* Movement =
        GetCharacterMovement())
    {
        Movement->StopMovementImmediately();
    }

    if (Burning->IsBurning())
    {
        return;
    }

    bPreparingIgnition = true;

    EnemyCombatNavigation::FaceTarget(this, Building);

    // Play ignition montage.
    if (IgniteMontage && GetMesh())
    {
        if (UAnimInstance* Anim =
            GetMesh()->GetAnimInstance())
        {
            Anim->Montage_Play(IgniteMontage);
        }
    }

    UE_LOG(LogTemp, Warning,
        TEXT("[Torchbearer] Preparing ignition: %s"),
        *GetNameSafe(Building));

    GetWorldTimerManager().SetTimer(
        IgniteTimer,
        this,
        &AEnemyTorchbearerAI::CompleteIgnition,
        FMath::Max(0.01f, IgniteDelay),
        false
    );
}

// COMPLETE IGNITION

void AEnemyTorchbearerAI::CompleteIgnition()
{
    bPreparingIgnition = false;

    if (!IsAlive())
        return;

    ARICBuilding* Building = FireTarget.Get();

    if (!IsValid(Building) || !Building->IsAlive())
    {
        FireTarget.Reset();
        bHasIgnitedTarget = false;

        ResumeMovement();
        return;
    }

    if (!ApproachFireTarget(Building)) return;

    const float Distance = EnemyCombatNavigation::SurfaceDistance(GetActorLocation(), Building);
    UBurningComponent* Burning =
        GetBurningComponent(Building);

    if (!Burning)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[Torchbearer] BurningComponent missing: %s"),
            *GetNameSafe(Building));

        FireTarget.Reset();
        bHasIgnitedTarget = false;

        ResumeMovement();
        return;
    }

    const bool bIgnited = Burning->Ignite(this);

    UE_LOG(LogTemp, Warning,
        TEXT("[Torchbearer] Ignite %s | "
            "Target: %s | Distance: %.1f"),
        bIgnited ? TEXT("SUCCESS") : TEXT("FAILED"),
        *GetNameSafe(Building),
        Distance);

    if (bIgnited)
    {
        bHasIgnitedTarget = true;

        NextIgnitionAllowedTime =
            GetWorld()->GetTimeSeconds() +
            FMath::Max(0.f, Burning->BurnDuration) +
            FMath::Max(0.f, ReigniteDelay);
    }
    else if (!Burning->IsBurning())
    {
        // Avoid retrying every behavior update.
        NextIgnitionAllowedTime =
            GetWorld()->GetTimeSeconds() +
            FMath::Max(0.1f, ReigniteDelay);
    }
}

// RESUME MOVEMENT

void AEnemyTorchbearerAI::ResumeMovement()
{
    if (!IsAlive())
        return;

    if (bPreparingIgnition ||
        FireTarget.IsValid())
    {
        return;
    }

    MoveToTarget();
}

// CANCEL IGNITION

void AEnemyTorchbearerAI::CancelIgnition()
{
    GetWorldTimerManager().ClearTimer(
        IgniteTimer
    );

    bPreparingIgnition = false;
    bHasIgnitedTarget = false;

    FireTarget.Reset();
    FireApproachTarget.Reset();

    if (IgniteMontage && GetMesh())
    {
        if (UAnimInstance* Anim =
            GetMesh()->GetAnimInstance())
        {
            Anim->Montage_Stop(
                0.1f,
                IgniteMontage
            );
        }
    }
}

// MOVE TO TARGET

void AEnemyTorchbearerAI::MoveToTarget()
{
    if (!IsAlive() ||
        bPreparingIgnition ||
        FireTarget.IsValid())
    {
        return;
    }

    Super::MoveToTarget();
}

// DIE

void AEnemyTorchbearerAI::Die()
{
    if (bIsDead)
        return;

    GetWorldTimerManager().ClearTimer(
        BehaviorTimer
    );

    CancelIgnition();

    // Existing fire continues after death.
    Super::Die();
}

// END PLAY

void AEnemyTorchbearerAI::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(
        BehaviorTimer
    );

    CancelIgnition();

    Super::EndPlay(EndPlayReason);
}
