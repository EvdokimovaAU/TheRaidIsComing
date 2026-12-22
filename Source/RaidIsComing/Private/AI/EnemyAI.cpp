
#include "AI/EnemyAI.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/RICOverheadHealthBar.h"
#include "AI/EnemyBarrier.h"

#include "AI/GameBalanceManager.h"
#include "AI/EnemySwordsmanAI.h"
#include "AI/EnemyMageAI.h"
#include "AI/EnemyTorchbearerAI.h"

#include "Kismet/GameplayStatics.h"
#include "Animation/AnimSequence.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"

#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

#include "Construction/RICMoneyComponent.h"
#include "Construction/RICPassage.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogRICEnemyMovement, Log, All);

// CONSTRUCTOR

AEnemyAI::AEnemyAI()
{
    PrimaryActorTick.bCanEverTick = false;

    AIControllerClass = AAIController::StaticClass();

    AutoPossessAI =
        EAutoPossessAI::PlacedInWorldOrSpawned;

    GetCharacterMovement()->MaxWalkSpeed = 300.0f;
}

// BEGIN PLAY

void AEnemyAI::BeginPlay()
{
    Super::BeginPlay();

    bKillRewardGranted = false;

    // Initialize health from the level-specific maximum.
    ApplyEnemyBalance();
    CurrentHP = MaxHP;
    FVector Anchor = GetActorLocation();
    const USkeletalMeshComponent* EnemyMesh = GetMesh();
    Anchor.Z = EnemyMesh && EnemyMesh->GetSkeletalMeshAsset() && EnemyMesh->Bounds.BoxExtent.Z > 0.f
        ? EnemyMesh->Bounds.GetBox().Max.Z + 4.f
        : Anchor.Z + GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.f;
    URICOverheadHealthBar::Attach(this, Anchor, FIntPoint(80, 11),
        TAttribute<FVector2D>::CreateWeakLambda(this, [this]()
        {
            return FVector2D(CurrentHP, MaxHP);
        }), false);

    if (auto* Mage = Cast<AEnemyMageAI>(this))
    {
        URICOverheadHealthBar::Attach(this, Anchor, FIntPoint(80, 11),
            TAttribute<FVector2D>::CreateWeakLambda(Mage, [Mage]()
            {
                if (Mage->HasActiveBarrier())
                {
                    return FVector2D(Mage->ActiveBarrier->CurrentBarrierHP, Mage->BarrierHP);
                }
                return FVector2D::ZeroVector;
            }), false, true);
    }

    GetCharacterMovement()->MaxWalkSpeed = MovementSpeed;

    if (IsValid(Capitol))
    {
        SetCapitol(Capitol.Get());
    }

    if (bAutoStartMovement)
    {
        GetWorldTimerManager().SetTimer(
            MovementStartTimer,
            this,
            &AEnemyAI::TryStartMovement,
            0.2f,
            true
        );

        TryStartMovement();
    }
}

// APPLY GAME BALANCE

void AEnemyAI::ApplyEnemyBalance()
{
    AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this);

    if (!IsValid(Balance))
    {
        UE_LOG(LogTemp, Verbose,
            TEXT("[EnemyAI] %s: BalanceManager not found. Using BP settings."),
            *GetName());

        return;
    }

    const FEnemyBalanceSettings* Settings = nullptr;

    // Check specific enemy classes.
    if (IsA(AEnemySwordsmanAI::StaticClass()))
    {
        Settings = &Balance->Swordsman;
    }
    else if (IsA(AEnemyMageAI::StaticClass()))
    {
        Settings = &Balance->Mage;
    }
    else if (IsA(AEnemyTorchbearerAI::StaticClass()))
    {
        Settings = &Balance->Torchbearer;
    }

    if (!Settings)
    {
        UE_LOG(LogTemp, Verbose,
            TEXT("[EnemyAI] %s: No balance profile for this enemy type."),
            *GetName());

        return;
    }

    ApplyCombatBalance(
        Settings->MaxHealth,
        Settings->AttackDamage,
        Settings->AttackRange,
        Settings->AttackCooldown
    );

    MovementSpeed =
        FMath::Max(0.0f, Settings->MovementSpeed);

    KillReward =
        FMath::Max(0, Settings->KillReward);

    if (UCharacterMovementComponent* Movement =
        GetCharacterMovement())
    {
        Movement->MaxWalkSpeed = MovementSpeed;
    }

    UE_LOG(LogTemp, Log,
        TEXT("[EnemyAI] %s balance: HP=%.1f Damage=%.1f Speed=%.1f Reward=%d"),
        *GetName(),
        MaxHP,
        Damage,
        MovementSpeed,
        KillReward);
}

// WAIT FOR AI INITIALIZATION

void AEnemyAI::TryStartMovement()
{
    if (!IsAlive())
    {
        GetWorldTimerManager().ClearTimer(
            MovementStartTimer
        );

        return;
    }

    if (!IsValid(CurrentTarget))
    {
        return;
    }

    AAIController* EnemyController =
        Cast<AAIController>(GetController());

    if (!EnemyController)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(
        MovementStartTimer
    );

    MoveToTarget();
}

// ASSIGN CAPITOL

void AEnemyAI::SetCapitol(AActor* NewCapitol)
{
    if (!IsValid(NewCapitol) || NewCapitol == this)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[EnemyAI] Invalid Capitol"));

        return;
    }

    Capitol = NewCapitol;
    CurrentTarget = NewCapitol;

    UE_LOG(LogTemp, Log,
        TEXT("[EnemyAI] %s: Capitol assigned: %s"),
        *GetName(),
        *NewCapitol->GetName());

    if (bAutoStartMovement && HasActorBegunPlay())
    {
        TryStartMovement();
    }
}

// GET CURRENT TARGET

AActor* AEnemyAI::GetCurrentTarget() const
{
    return CurrentTarget.Get();
}

// NAVIGATION RETRY

void AEnemyAI::ScheduleNavigationRetry()
{
    if (!IsAlive() ||
        !IsValid(CurrentTarget) ||
        !GetWorld())
    {
        return;
    }

    if (!GetWorldTimerManager().IsTimerActive(
        NavigationRetryTimer))
    {
        GetWorldTimerManager().SetTimer(
            NavigationRetryTimer,
            this,
            &AEnemyAI::MoveToTarget,
            0.5f,
            true
        );
    }
}

// MOVE TO TARGET

bool AEnemyAI::FindCapitolLane(const FVector& Goal, FVector& Waypoint, TArray<FVector>* Route,
    const UNavigationPath* DirectPath)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_FindCapitolLane);

    const FString Level = UGameplayStatics::GetCurrentLevelName(this);
    if (bPassedLane || (Level != TEXT("Level_1") && Level != TEXT("Level_2") && Level != TEXT("Level_3")))
        return false;

    const FVector Start = GetActorLocation();
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav || !IsValid(Capitol)) return false;
    const UNavigationPath* Direct = DirectPath ? DirectPath :
        Nav->FindPathToLocationSynchronously(GetWorld(), Start, Goal, this);
    if (!IsValid(Direct) || !Direct->IsValid() || Direct->IsPartial()) return false;

    if (!LaneOrigin.IsSet()) LaneOrigin = Start;
    const FVector Origin = LaneOrigin.GetValue();
    const FVector Center = Capitol->GetActorLocation();
    const FVector Forward = (Center - Origin).GetSafeNormal2D();
    if (Forward.IsNearlyZero()) return false;
    const FVector Right(-Forward.Y, Forward.X, 0);
    double Bend = 0;
    FVector Corner = Start;
    for (int32 Index = 1; Index + 1 < Direct->PathPoints.Num(); ++Index)
    {
        const FVector Point = Direct->PathPoints[Index];
        if (FVector::Dist2D(Point, Goal) < 250.0) continue;
        const double Offset = FVector::DotProduct(Point - Origin, Right);
        if (FMath::Abs(Offset) > FMath::Abs(Bend))
        {
            Corner = Point;
            Bend = Offset;
        }
    }
    if (ChosenLane == INDEX_NONE) ChosenLane = FMath::RandRange(0, 1);
    const double Side = ChosenLane == 1 ? 1.0 : -1.0;
    const double Distance = FVector::Dist2D(Start, Center);
    if (Bend * Side >= 150.0 || Distance < 350.0) return false;

    TArray<FVector, TInlineAllocator<12>> Candidates;
    for (TActorIterator<ARICPassage> It(GetWorld()); It; ++It)
    {
        const FVector Location = It->GetActorLocation();
        if (It->IsOpen() && FVector::Dist2D(Location, Center) < Distance - 20.0 &&
            FVector::DotProduct(Location - Origin, Right) * Side >= 120.0)
            Candidates.Add(Location);
    }
    Candidates.StableSort([&Start, &Goal](const FVector& A, const FVector& B)
    {
        return FVector::Dist2D(Start, A) + FVector::Dist2D(A, Goal) <
            FVector::Dist2D(Start, B) + FVector::Dist2D(B, Goal);
    });
    if (FMath::Abs(Bend) >= 150.0) Candidates.Add(Corner - Right * (2.0 * Bend));
    const FVector Midpoint = (Start + Center) * 0.5;
    Candidates.Add(Midpoint + Right * (Side * FMath::Clamp(Distance * 0.28, 160.0, 520.0)));
    Candidates.Add(Midpoint + Right * (Side * FMath::Clamp(Distance * 0.48, 220.0, 780.0)));

    const double MaxLength = 1.7 * Direct->GetPathLength() + 2.0 * FVector::Dist2D(Goal, Center);
    for (const FVector& Candidate : Candidates)
    {
        FNavLocation Projected;
        if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(110, 110, 250)) ||
            FVector::DotProduct(Projected.Location - Origin, Right) * Side < 90.0)
            continue;
        const auto* First = Nav->FindPathToLocationSynchronously(GetWorld(), Start, Projected.Location, this);
        if (!IsValid(First) || !First->IsValid() || First->IsPartial() || First->PathPoints.Num() < 2 ||
            First->GetPathLength() > MaxLength)
            continue;
        const auto* Last = Nav->FindPathToLocationSynchronously(GetWorld(), Projected.Location, Goal, this);
        if (!IsValid(Last) || !Last->IsValid() || Last->IsPartial() || Last->PathPoints.Num() < 2 ||
            First->GetPathLength() + Last->GetPathLength() > MaxLength)
            continue;
        Waypoint = Projected.Location;
        if (Route)
        {
            *Route = First->PathPoints;
            const auto& Tail = Last->PathPoints;
            Route->Append(Tail.GetData() + 1, Tail.Num() - 1);
        }
        UE_LOG(LogRICEnemyMovement, Log, TEXT("%s chose side %d via %s"), *GetName(), ChosenLane, *Waypoint.ToString());
        return true;
    }
    return false;
}

bool AEnemyAI::StartCapitolLaneMove(const FVector& Goal)
{
    FVector Waypoint;
    if (!FindCapitolLane(Goal, Waypoint)) return false;
    auto* AI = Cast<AAIController>(GetController());
    auto* Following = AI ? AI->GetPathFollowingComponent() : nullptr;
    if (!Following) return false;
    if (AI->MoveToLocation(Waypoint, 20.f, false, true, false, false, nullptr, false)
        != EPathFollowingRequestResult::RequestSuccessful) return false;

    const auto Request = Following->GetCurrentRequestId();
    LaneFinished = Following->OnRequestFinished.AddWeakLambda(this,
        [this, Following, Request](FAIRequestID Finished, const FPathFollowingResult& Result)
        {
            if (Finished != Request) return;
            if (Result.IsSuccess() && IsAlive())
            {
                bPassedLane = true;
                GetWorldTimerManager().SetTimerForNextTick(this, &AEnemyAI::MoveToTarget);
            }
            // Removing this delegate can destroy the lambda and its captures.
            Following->OnRequestFinished.Remove(LaneFinished);
        });
    return true;
}

void AEnemyAI::MoveToTarget()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_MoveToTarget);

    if (!IsAlive() || !IsValid(CurrentTarget))
    {
        return;
    }

    AAIController* EnemyController =
        Cast<AAIController>(GetController());

    if (!EnemyController)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemyAI] AIController not found"));

        ScheduleNavigationRetry();
        return;
    }

    UNavigationSystemV1* NavSys =
        FNavigationSystem::GetCurrent<UNavigationSystemV1>(
            GetWorld()
        );

    if (!NavSys)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemyAI] NavigationSystem not found"));

        ScheduleNavigationRetry();
        return;
    }

    const FVector EnemyLocation =
        GetActorLocation();

    const FVector TargetLocation =
        CurrentTarget->GetActorLocation();

    // PROJECT ENEMY ON NAVMESH

    FNavLocation EnemyNavLocation;

    const bool bEnemyOnNavMesh =
        NavSys->ProjectPointToNavigation(
            EnemyLocation,
            EnemyNavLocation,
            FVector(150.f, 150.f, 250.f)
        );

    if (!bEnemyOnNavMesh)
    {
        UE_LOG(LogRICEnemyMovement, Verbose,
            TEXT("[EnemyAI] Enemy is outside NavMesh"));

        ScheduleNavigationRetry();
        return;
    }

    // FIND NAVIGATION POINT NEAR TARGET

    FNavLocation TargetNavLocation;

    const bool bTargetOnNavMesh =
        NavSys->ProjectPointToNavigation(
            TargetLocation,
            TargetNavLocation,
            FVector(
                NavigationSearchRadius,
                NavigationSearchRadius,
                300.f
            )
        );

    if (!bTargetOnNavMesh)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemyAI] No NavMesh near target: %s"),
            *CurrentTarget->GetName());

        ScheduleNavigationRetry();
        return;
    }

    // CHECK PATH

    UNavigationPath* Path =
        NavSys->FindPathToLocationSynchronously(
            GetWorld(),
            EnemyNavLocation.Location,
            TargetNavLocation.Location,
            this
        );

    const bool bCanApproachCapitol = CurrentTarget == Capitol && IsA<AEnemySwordsmanAI>();
    if (!IsValid(Path) ||
        !Path->IsValid() ||
        (Path->IsPartial() && !bCanApproachCapitol && !IsA<AEnemyTorchbearerAI>()))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[EnemyAI] Complete path not found"));

        ScheduleNavigationRetry();
        return;
    }

    GetWorldTimerManager().ClearTimer(
        NavigationRetryTimer
    );

    UE_LOG(LogRICEnemyMovement, Verbose,
        TEXT("%s moving toward %s at %s (speed %.2f)"),
        *GetName(), *CurrentTarget->GetName(), *TargetNavLocation.Location.ToString(),
        GetCharacterMovement()->MaxWalkSpeed);

    // START MOVEMENT

    FVector Destination = TargetNavLocation.Location;
    float MoveAcceptanceRadius = AcceptanceRadius;
    if (Path->IsPartial() && bCanApproachCapitol)
    {
        // Projection at the Capitol's centre can land on its roof. Follow
        // the reachable part of the route and keep looking for a melee slot.
        MoveAcceptanceRadius = 8.0f;
        if (Path->PathPoints.Num() < 2 ||
            FVector::Dist2D(EnemyLocation, Path->PathPoints.Last()) <= MoveAcceptanceRadius)
        {
            ScheduleNavigationRetry();
            return;
        }
        Destination = Path->PathPoints.Last();
    }
    else if (CurrentTarget == Capitol && StartCapitolLaneMove(Destination)) return;

    const EPathFollowingRequestResult::Type Result =
        EnemyController->MoveToLocation(
            Destination,
            MoveAcceptanceRadius,
            !Path->IsPartial(),
            true,
            false,
            true,
            nullptr,
            true
        );

    switch (Result)
    {
    case EPathFollowingRequestResult::RequestSuccessful:
        UE_LOG(LogRICEnemyMovement, Verbose,
            TEXT("[EnemyAI] Movement started"));
        break;

    case EPathFollowingRequestResult::AlreadyAtGoal:
        UE_LOG(LogRICEnemyMovement, Verbose,
            TEXT("[EnemyAI] Already at target"));
        break;

    case EPathFollowingRequestResult::Failed:
        UE_LOG(LogTemp, Error,
            TEXT("[EnemyAI] Movement FAILED"));

        ScheduleNavigationRetry();
        break;
    }
}

// STOP MOVEMENT

void AEnemyAI::StopMovement()
{
    AAIController* EnemyController =
        Cast<AAIController>(GetController());

    if (EnemyController)
    {
        EnemyController->StopMovement();
    }
}

// OBSTACLE DETECTION

void AEnemyAI::OnObstacleDetected(AActor* Obstacle)
{
    // Implemented by derived enemy classes.
}

// GRANT KILL REWARD

void AEnemyAI::GrantKillReward()
{
    if (bKillRewardGranted)
    {
        return;
    }

    bKillRewardGranted = true;

    if (KillReward <= 0)
    {
        return;
    }

    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    APlayerController* PlayerController =
        World->GetFirstPlayerController();

    if (!IsValid(PlayerController))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[EnemyAI] Kill reward failed: PlayerController not found"));

        return;
    }

    URICMoneyComponent* MoneyComponent =
        PlayerController->FindComponentByClass<URICMoneyComponent>();

    if (!IsValid(MoneyComponent))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[EnemyAI] Kill reward failed: MoneyComponent not found"));

        return;
    }

    const int32 AddedMoney =
        MoneyComponent->AddMoney(KillReward);

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemyAI] Enemy killed: %s | Reward: %d | Added: %d | Balance: %d"),
        *GetName(),
        KillReward,
        AddedMoney,
        MoneyComponent->CurrentMoney);
}

// DEATH

void AEnemyAI::Die()
{
    GetWorldTimerManager().ClearTimer(
        NavigationRetryTimer
    );

    if (bIsDead)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(
        MovementStartTimer
    );

    StopMovement();

    Super::Die();
    GetCharacterMovement()->DisableMovement();

    TInlineComponentArray<URICOverheadHealthBar*, 2> HealthBars(this);
    for (URICOverheadHealthBar* HealthBar : HealthBars)
    {
        HealthBar->SetVisibility(false);
    }

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemyAI] Enemy died: %s"),
        *GetName());

    GrantKillReward();

    if (UCapsuleComponent* Capsule =
        GetCapsuleComponent())
    {
        Capsule->SetCollisionEnabled(
            ECollisionEnabled::NoCollision
        );
    }

    float ActualDestroyDelay = FMath::Max(DeathDestroyDelay, 0.01f);
    if (USkeletalMeshComponent* EnemyMesh =
        GetMesh())
    {
        EnemyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (EnemyMesh->GetSkeletalMeshAsset() && DeathAnimation)
        {
            EnemyMesh->PlayAnimation(DeathAnimation, false);
            ActualDestroyDelay = FMath::Max(ActualDestroyDelay, DeathAnimation->GetPlayLength() + 0.25f);
        }
        else if (EnemyMesh->GetPhysicsAsset())
        {
            // Physics only: projectiles, targeting queries and live pawns ignore the corpse.
            EnemyMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
            EnemyMesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
            EnemyMesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
            EnemyMesh->SetSimulatePhysics(true);
            ActualDestroyDelay = FMath::Max(ActualDestroyDelay, 2.0f);
        }
    }

    SetLifeSpan(ActualDestroyDelay);
    OnEnemyDied.Broadcast(this);

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemyAI] %s scheduled for removal in %.2f seconds"),
        *GetName(),
        ActualDestroyDelay);
}

// END PLAY

void AEnemyAI::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(
        NavigationRetryTimer
    );

    GetWorldTimerManager().ClearTimer(
        MovementStartTimer
    );

    Super::EndPlay(EndPlayReason);
}
