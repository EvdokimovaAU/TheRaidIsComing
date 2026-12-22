
#include "AI/EnemySwordsmanAI.h"
#include "RICSoundEffects.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AI/EnemyMageAI.h"
#include "EnemyCombatNavigation.h"
#include "AI/EnemySwordsmanAnimInstance.h"
#include "AI/GameBalanceManager.h"
#include "Construction/RICBuilding.h"
#include "Construction/RICBuildTypes.h"

#include "AIController.h"
#include "Animation/AnimSequence.h"
#include "UObject/ConstructorHelpers.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Navigation/PathFollowingComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/DamageType.h"
#include "TimerManager.h"


void AEnemySwordsmanAI::OnCombatNavigationChanged(ANavigationData* NavData)
{
    RejectedWalls.Empty();
    RejectedFromPosition = GetActorLocation();
    NextCapitolRouteCheck = 0.f;
}

// CONSTRUCTOR

AEnemySwordsmanAI::AEnemySwordsmanAI()
{
    static ConstructorHelpers::FObjectFinder<UAnimSequence> DeathClip(
        TEXT("/Game/Blueprints/AI/Assets_AI/Skeleton_Minion__2_Rig_Medium_001_Rig_Medium_001_Dead_.Skeleton_Minion__2_Rig_Medium_001_Rig_Medium_001_Dead_"));
    DeathAnimation = DeathClip.Object;

    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;

    AttackRange = 100.f;
    WallAttackDistance = 105.f;
}

// BEGIN PLAY

void AEnemySwordsmanAI::BeginPlay()
{
    Super::BeginPlay();
    RejectedFromPosition = GetActorLocation();
    if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
        Nav->OnNavigationGenerationFinishedDelegate.AddDynamic(this, &AEnemySwordsmanAI::OnCombatNavigationChanged);

    SetActorTickEnabled(false);

    GetWorldTimerManager().SetTimer(
        CapitolCheckTimer,
        this,
        &AEnemySwordsmanAI::CheckCapitolDistance,
        0.2f,
        true
    );

    GetWorldTimerManager().SetTimer(
        WallCheckTimer,
        this,
        &AEnemySwordsmanAI::CheckWallAhead,
        FMath::Max(WallCheckInterval, 0.05f),
        true
    );

    bInitialMovementAllowed = false;
    StopMovement();

    GetWorldTimerManager().SetTimer(
        InitialMovementTimer,
        this,
        &AEnemySwordsmanAI::AllowInitialMovement,
        FMath::Max(0.1f, InitialMovementDelay),
        false
    );
}

// BALANCE

void AEnemySwordsmanAI::ApplyEnemyBalance()
{
    Super::ApplyEnemyBalance();

    AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this);

    if (!IsValid(Balance))
    {
        return;
    }

    const FSwordsmanBalanceSettings& Settings =
        Balance->Swordsman;

    WallDamage =
        FMath::Max(0.f, Settings.WallDamage);

    WallAttackCooldown =
        FMath::Max(0.01f, Settings.WallAttackCooldown);

    WallAttackDistance =
        FMath::Max(0.f, Settings.WallAttackDistance);

    // Tuned combat distances (cm).
    AttackRange = 100.f;
    WallAttackDistance = 105.f;

    WallDetectionDistance =
        FMath::Max(0.f, Settings.WallDetectionDistance);

    WallApproachSpeed =
        FMath::Max(0.f, Settings.WallApproachSpeed);
}

// TICK

void AEnemySwordsmanAI::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
}

// MAGE ESCORT

bool AEnemySwordsmanAI::TryAssignEscortMage(AActor* Mage)
{
    if (!IsAlive() ||
        !IsValid(Mage) ||
        bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol)
    {
        return false;
    }

    if (EscortMage.IsValid() &&
        EscortMage.Get() != Mage)
    {
        return false;
    }

    ResetMarchSpacing();
    EscortMage = Mage;
    if (!GetWorldTimerManager().IsTimerActive(MageWaitingTimer))
    {
        GetWorldTimerManager().SetTimer(
            MageWaitingTimer,
            this,
            &AEnemySwordsmanAI::CheckMageWaitingState,
            0.25f,
            true
        );
    }

    UE_LOG(LogTemp, Log,
        TEXT("[Swordsman] Assigned to mage: %s"),
        *GetNameSafe(Mage));

    return true;
}

void AEnemySwordsmanAI::ReleaseEscortMage(AActor* Mage)
{
    if (EscortMage.Get() != Mage)
    {
        return;
    }

    StopMovement();
    StopWallAttack();
    ClearEscortSpeedLimit(Mage);
    WaitingForMage.Reset();
    EscortMage.Reset();
    if (SpeedLimitOwner.IsExplicitlyNull())
    {
        GetWorldTimerManager().ClearTimer(MageWaitingTimer);
    }
    if (IsAlive()) MoveToTarget();

    UE_LOG(LogTemp, Log,
        TEXT("[Swordsman] Released from mage"));
}

bool AEnemySwordsmanAI::IsAssignedToMage(
    const AActor* Mage) const
{
    return EscortMage.IsValid() &&
        EscortMage.Get() == Mage;
}

bool AEnemySwordsmanAI::HasEscortMage() const
{
    return EscortMage.IsValid();
}

void AEnemySwordsmanAI::WaitForMage(AActor* Mage)
{
    if (!IsAlive() || !IsValid(Mage))
    {
        return;
    }

    if (!IsAssignedToMage(Mage))
    {
        return;
    }

    if (bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol)
    {
        return;
    }

    if (IsWaitingForMage())
    {
        return;
    }

    WaitingForMage = Mage;

    StopMovement();

    if (UCharacterMovementComponent* Movement =
        GetCharacterMovement())
    {
        Movement->StopMovementImmediately();
    }

    UE_LOG(LogTemp, Log,
        TEXT("[Swordsman] Waiting for barrier cast | Mage: %s"),
        *GetNameSafe(Mage));
}

void AEnemySwordsmanAI::ResumeAfterMage(AActor* Mage)
{
    if (WaitingForMage.Get() != Mage)
    {
        return;
    }

    WaitingForMage.Reset();

    if (!IsAlive())
    {
        return;
    }

    UE_LOG(LogTemp, Log,
        TEXT("[Swordsman] Barrier cast finished. Resuming movement."));

    MoveToTarget();
}

void AEnemySwordsmanAI::CheckMageWaitingState()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_SwordsmanCheckMageWaitingState);

    if (!IsAlive())
    {
        return;
    }

    if (!EscortMage.IsValid())
    {
        EscortMage.Reset();

        if (SpeedLimitOwner.IsStale())
        {
            if (UCharacterMovementComponent* Movement =
                GetCharacterMovement())
            {
                Movement->MaxWalkSpeed =
                    OriginalWalkSpeed > 0.f
                    ? OriginalWalkSpeed
                    : MovementSpeed;
            }

            SpeedLimitOwner.Reset();
            OriginalWalkSpeed = 0.f;
        }

        if (WaitingForMage.IsStale())
        {
            WaitingForMage.Reset();
            MoveToTarget();
        }

        if (EscortMage.IsExplicitlyNull() && WaitingForMage.IsExplicitlyNull()
            && SpeedLimitOwner.IsExplicitlyNull())
        {
            GetWorldTimerManager().ClearTimer(MageWaitingTimer);
        }
        return;
    }

    if (WaitingForMage.IsStale())
    {
        WaitingForMage.Reset();
        MoveToTarget();
    }
}

bool AEnemySwordsmanAI::IsWaitingForMage() const
{
    return WaitingForMage.IsValid();
}

bool AEnemySwordsmanAI::IsAttackingWall() const
{
    return bAttackingWall ||
        bApproachingWall;
}

bool AEnemySwordsmanAI::IsAttackingCapitol() const
{
    return bAttackingCapitol;
}

// ESCORT SPEED CONTROL

void AEnemySwordsmanAI::SetEscortSpeedLimit(
    AActor* RequestingMage,
    float TargetSpeed,
    float DeltaTime)
{
    if (!IsValid(RequestingMage) ||
        !IsAlive() ||
        IsWaitingForMage())
    {
        return;
    }

    UCharacterMovementComponent* Movement =
        GetCharacterMovement();

    if (!Movement)
    {
        return;
    }

    if (!IsAssignedToMage(RequestingMage))
    {
        return;
    }

    if (bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol)
    {
        return;
    }

    if (SpeedLimitOwner.Get() != RequestingMage)
    {
        OriginalWalkSpeed = Movement->MaxWalkSpeed;
        SpeedLimitOwner = RequestingMage;
    }

    const float MaxAllowedSpeed =
        FMath::Max(0.f, OriginalWalkSpeed);

    const float DesiredSpeed = FMath::Clamp(
        TargetSpeed,
        0.f,
        MaxAllowedSpeed
    );

    Movement->MaxWalkSpeed = FMath::FInterpConstantTo(
        Movement->MaxWalkSpeed,
        DesiredSpeed,
        FMath::Max(0.f, DeltaTime),
        150.f
    );
}

void AEnemySwordsmanAI::ClearEscortSpeedLimit(
    AActor* RequestingMage)
{
    if (SpeedLimitOwner.Get() != RequestingMage)
    {
        return;
    }

    if (UCharacterMovementComponent* Movement =
        GetCharacterMovement())
    {
        Movement->MaxWalkSpeed =
            OriginalWalkSpeed > 0.f
            ? OriginalWalkSpeed
            : MovementSpeed;
    }

    SpeedLimitOwner.Reset();
    OriginalWalkSpeed = 0.f;
}

// MOVEMENT

void AEnemySwordsmanAI::ResetMarchSpacing()
{
    if (!bMarchSpeedLimited) return;
    GetCharacterMovement()->MaxWalkSpeed = MovementSpeed;
    bMarchSpeedLimited = false;
}

void AEnemySwordsmanAI::UpdateMarchSpacing()
{
    const auto* EnemyController = Cast<AAIController>(GetController());
    if (!IsAlive() || HasEscortMage() || !SpeedLimitOwner.IsExplicitlyNull() || IsWaitingForMage() ||
        bApproachingWall || bAttackingWall || bAttackingCapitol || !EnemyController ||
        EnemyController->GetMoveStatus() != EPathFollowingStatus::Moving)
    {
        ResetMarchSpacing();
        return;
    }

    const FVector Forward = EnemyController->GetPathFollowingComponent()->GetCurrentDirection().GetSafeNormal2D();
    const float Radius = GetCapsuleComponent()->GetScaledCapsuleRadius();
    const FVector Position = GetActorLocation();
    constexpr float ReactionTime = 0.55f;
    TArray<FOverlapResult> Nearby;
    GetWorld()->OverlapMultiByObjectType(Nearby, Position, FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn),
        FCollisionShape::MakeSphere(3.f * Radius + MovementSpeed * ReactionTime),
        FCollisionQueryParams(SCENE_QUERY_STAT(SwordsmanMarchSpacing), false, this));

    float Speed = MovementSpeed;
    for (const FOverlapResult& Hit : Nearby)
    {
        const auto* Other = Cast<AEnemySwordsmanAI>(Hit.GetActor());
        if (!IsValid(Other) || !Other->IsAlive()) continue;

        const FVector Offset = Other->GetActorLocation() - Position;
        const float Ahead = FVector::DotProduct(Offset, Forward);
        const float CombinedRadius = Radius + Other->GetCapsuleComponent()->GetScaledCapsuleRadius();
        const float OtherSpeed = FVector::DotProduct(Other->GetVelocity(), Forward);
        if (Ahead <= 0.f || OtherSpeed < -KINDA_SMALL_NUMBER ||
            FVector::DistSquared2D(Offset, Ahead * Forward) >= FMath::Square(CombinedRadius) ||
            FMath::Abs(Offset.Z) >= GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) continue;

        const float Spacing = CombinedRadius + 20.f;
        const float FollowSpeed = OtherSpeed + (Ahead - Spacing) / ReactionTime;
        Speed = FMath::Min(Speed, FMath::Max(0.2f * MovementSpeed, FollowSpeed));
    }

    if (Speed < MovementSpeed)
    {
        GetCharacterMovement()->MaxWalkSpeed = Speed;
        bMarchSpeedLimited = true;
    }
    else ResetMarchSpacing();
}

void AEnemySwordsmanAI::MoveToTarget()
{
    if (IsEscortMovementControlled()) return;
    if (!bInitialMovementAllowed)
    {
        return;
    }

    if (IsWaitingForMage())
    {
        return;
    }

    if (bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol)
    {
        return;
    }

    auto* AI = Cast<AAIController>(GetController());
    auto* Building = Cast<ARICBuilding>(Capitol.Get());
    if (!AI || !IsValid(Building) || !Building->IsAlive() ||
        AI->GetMoveStatus() == EPathFollowingStatus::Moving ||
        EnemyCombatNavigation::CanAttack(this, Building, AttackRange)) return;
    FVector Destination;
    if (auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get()))
    {
        if (!Mage->FindEscortMarchDestination(this, Destination)) return;
    }
    else
    {
        if (!HasFreePathToCapitol())
        {
            // A reachable melee position can be temporarily unavailable even
            // when the road toward the Capitol is open.
            AEnemyAI::MoveToTarget();
            return;
        }
        Destination = CachedCapitolDestination;
    }
    if (!HasEscortMage() && StartCapitolLaneMove(Destination)) return;
    const auto Result = AI->MoveToLocation(Destination, EnemyCombatNavigation::AcceptanceRadius,
        false, true, false, false, nullptr, false);
    if (Result == EPathFollowingRequestResult::RequestSuccessful)
        UE_LOG(LogTemp, Log, TEXT("[Swordsman] Complete Capitol surface route: %s"), *Destination.ToString());
}

void AEnemySwordsmanAI::AllowInitialMovement()
{
    bInitialMovementAllowed = true;

    if (!IsWaitingForMage() &&
        !bAttackingWall &&
        !bAttackingCapitol)
    {
        MoveToTarget();
    }
}

// WALL VALIDATION

bool AEnemySwordsmanAI::IsValidWall(AActor* Actor) const
{
    const ARICBuilding* Wall =
        Cast<ARICBuilding>(Actor);

    return IsValid(Wall) &&
        Wall->BuildingType == ERICBuildingType::Barrier &&
        Wall->IsAlive();
}

FVector AEnemySwordsmanAI::GetClosestWallPoint(const AActor* Wall) const
{
    const auto* Building = Cast<ARICBuilding>(Wall);
    FVector Point = GetActorLocation();
    EnemyCombatNavigation::GetSurfacePoint(GetActorLocation(), Building, Point);
    return Point;
}

float AEnemySwordsmanAI::GetDistanceToWall(const AActor* Wall) const
{
    return EnemyCombatNavigation::SurfaceDistance(GetActorLocation(), Cast<ARICBuilding>(Wall));
}

// WALL DETECTION

void AEnemySwordsmanAI::CheckWallAhead()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_SwordsmanCheckWallAhead);

    UpdateMarchSpacing();
    if (FVector::Dist2D(GetActorLocation(), RejectedFromPosition) > 100.f)
        OnCombatNavigationChanged(nullptr);
    const float Now = GetWorld()->GetTimeSeconds();
    for (auto It = RejectedWalls.CreateIterator(); It; ++It)
        if (!It.Key().IsValid() || Now - It.Value() >= FMath::Max(1.f, WallApproachTimeout))
            It.RemoveCurrent();
    if (bApproachingWall && !IsEscortMovementControlled())
    {
        UpdateWallApproach();
        return;
    }
    if (IsEscortCombatBlocked()) return;
    if (const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get()))
        if (!Mage->CanSelectEscortObstacle(this)) return;
    if (!IsAlive() ||
        IsWaitingForMage() ||
        bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol ||
        !IsValid(Capitol))
    {
        return;
    }

    FVector Direction = GetVelocity();
    Direction.Z = 0.f;

    if (!Direction.Normalize())
    {
        Direction =
            Capitol->GetActorLocation() -
            GetActorLocation();

        Direction.Z = 0.f;

        if (!Direction.Normalize())
        {
            return;
        }
    }

    FCollisionObjectQueryParams ObjectParams;

    ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
    ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    FCollisionQueryParams QueryParams;
    QueryParams.AddIgnoredActor(this);

    TArray<FOverlapResult> Results;

    GetWorld()->OverlapMultiByObjectType(
        Results,
        GetActorLocation(),
        FQuat::Identity,
        ObjectParams,
        FCollisionShape::MakeSphere(
            FMath::Max(WallDetectionDistance, 100.f)),
        QueryParams
    );

    AActor* ClosestWall = nullptr;
    float ClosestDistance = TNumericLimits<float>::Max();

    for (const FOverlapResult& Result : Results)
    {
        AActor* Actor = Result.GetActor();

        if (!IsValidWall(Actor))
        {
            continue;
        }

        auto* Wall = CastChecked<ARICBuilding>(Actor);
        const bool* Decision = WallAttackDecisions.Find(Wall);
        if (RejectedWalls.Contains(Wall) || (Decision && !*Decision)) continue;
        const float Distance = GetDistanceToWall(Actor);

        if (Distance > WallDetectionDistance)
        {
            continue;
        }

        FVector ToWall =
            GetClosestWallPoint(Actor) -
            GetActorLocation();

        ToWall.Z = 0.f;

        if (ToWall.Normalize() &&
            FVector::DotProduct(Direction, ToWall) < -0.25f)
        {
            continue;
        }

        if (Distance < ClosestDistance)
        {
            ClosestDistance = Distance;
            ClosestWall = Actor;
        }
    }

    // When the entire route is blocked, a wall may be outside the
    // normal overlap radius. Search all surviving player barriers.
    if (!HasFreePathToCapitol())
    {
        AActor* NearestBlockingWall = nullptr;
        float BestDistance = TNumericLimits<float>::Max();
        for (TActorIterator<ARICBuilding> It(GetWorld()); It; ++It)
        {
            ARICBuilding* Wall = *It;
            if (!IsValidWall(Wall)) continue;
            if (RejectedWalls.Contains(Wall)) continue;
            const float Distance = GetDistanceToWall(Wall);
            if (Distance < BestDistance)
            {
                FVector Approach;
                if (!EnemyCombatNavigation::FindApproach(this, Wall, WallAttackDistance, Approach))
                {
                    RejectedWalls.Add(Wall, GetWorld()->GetTimeSeconds());
                    continue;
                }
                BestDistance = Distance;
                NearestBlockingWall = Wall;
            }
        }
        if (IsValid(NearestBlockingWall))
        {
            StartWallAttack(NearestBlockingWall);
            return;
        }
    }

    if (IsValid(ClosestWall))
    {
        OnObstacleDetected(ClosestWall);
    }
    else MoveToTarget();
}

// NAVIGATION

bool AEnemySwordsmanAI::HasFreePathToCapitol() const
{
    if (!GetWorld() || !IsValid(Capitol)) return false;
    const float Now = GetWorld()->GetTimeSeconds();
    if (Now < NextCapitolRouteCheck) return bCachedCapitolRoute;
    NextCapitolRouteCheck = Now + 1.f;
    bCachedCapitolRoute = EnemyCombatNavigation::FindApproach(const_cast<AEnemySwordsmanAI*>(this),
        Cast<ARICBuilding>(Capitol.Get()), AttackRange, CachedCapitolDestination);
    return bCachedCapitolRoute;
}

// WALL DECISION

void AEnemySwordsmanAI::OnObstacleDetected(
    AActor* Obstacle)
{
    if (IsEscortCombatBlocked()) return;
    if (const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get()))
        if (!Mage->CanSelectEscortObstacle(this)) return;
    if (!IsAlive() ||
        IsWaitingForMage() ||
        !IsValidWall(Obstacle) ||
        bAttackingWall ||
        bApproachingWall ||
        bAttackingCapitol)
    {
        return;
    }

    if (HasFreePathToCapitol())
    {
        auto* Wall = CastChecked<ARICBuilding>(Obstacle);
        bool* Decision = WallAttackDecisions.Find(Wall);
        if (!Decision)
        {
            constexpr float AttackProbability = 0.50f;
            Decision = &WallAttackDecisions.Add(Wall, FMath::FRand() < AttackProbability);
            UE_LOG(LogTemp, Log, TEXT("[Swordsman] %s chose to %s %s"), *GetName(),
                *Decision ? TEXT("attack") : TEXT("bypass"), *GetNameSafe(Wall));
        }
        if (!*Decision)
        {
            MoveToTarget();
            return;
        }
    }
    StartWallAttack(Obstacle);
}

// WALL ATTACK

float AEnemySwordsmanAI::GetEscortWallDistance(const AActor* Wall) const
{
    return IsValid(Wall) ? GetDistanceToWall(Wall) : TNumericLimits<float>::Max();
}

bool AEnemySwordsmanAI::IsEscortWallAttackAuthorized() const
{
    return bEscortWallAttackAuthorized;
}

void AEnemySwordsmanAI::AuthorizeEscortWallAttack(AActor* Mage, AActor* Wall)
{
    if (!IsAlive() || !IsAssignedToMage(Mage) || !IsValidWall(Wall) ||
        TargetWall.Get() != Wall || !bAttackingWall) return;
    bEscortWallAttackAuthorized = true;
    if (EnemyCombatNavigation::CanAttack(this, TargetWall, WallAttackDistance))
        BeginWallDamage();
}

bool AEnemySwordsmanAI::IsEscortCombatBlocked() const
{
    const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get());
    return IsValid(Mage) && Mage->OwnsEscortMovement() && !Mage->IsEscortMarching();
}

bool AEnemySwordsmanAI::IsEscortMovementControlled() const
{
    const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get());
    return IsValid(Mage) && Mage->OwnsEscortMovement();
}

void AEnemySwordsmanAI::StartWallAttack(AActor* Wall)
{
    if (IsEscortCombatBlocked()) return;
    if (const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get()))
        if (!Mage->CanSelectEscortObstacle(this)) return;
    if (!IsAlive() ||
        IsWaitingForMage() ||
        !IsValidWall(Wall))
    {
        return;
    }

    StopWallAttack();
    StopCapitolAttack();

    TargetWall = Cast<ARICBuilding>(Wall);
    bAttackingWall = true;
    bEscortWallAttackAuthorized = !HasEscortMage();

    StopMovement();

    // In an escort this is only a proposal. The mage commands every approach.
    if (HasEscortMage()) return;

    ResetMarchSpacing();
    bApproachingWall = true;
    UpdateWallApproach();
}

void AEnemySwordsmanAI::UpdateWallApproach()
{
    if (IsWaitingForMage() || HasEscortMage()) return;
    ARICBuilding* Wall = TargetWall.Get();
    if (!IsAlive() || !IsValidWall(Wall)) { OnWallDestroyed(); return; }
    if (EnemyCombatNavigation::CanAttack(this, Wall, WallAttackDistance))
    {
        BeginWallDamage();
        return;
    }
    auto* AI = Cast<AAIController>(GetController());
    if (!AI) return;
    const float Now = GetWorld()->GetTimeSeconds();
    if (FVector::DistSquared2D(GetActorLocation(), LastWallApproachPosition) >= FMath::Square(5.f))
    {
        LastWallApproachPosition = GetActorLocation();
        ApproachStartTime = Now;
    }
    if (bWallApproachMoveIssued && AI->GetMoveStatus() == EPathFollowingStatus::Moving &&
        Now - ApproachStartTime < FMath::Max(1.f, WallApproachTimeout)) return;
    if (bRetriedWallApproach)
    {
        RejectedWalls.Add(Wall, Now);
        OnWallDestroyed();
        return;
    }
    TArray<FVector> Reserved;
    float Separation = GetCapsuleComponent()->GetScaledCapsuleRadius() * 2.f +
        EnemyCombatNavigation::AcceptanceRadius * 2.f;
    for (TActorIterator<AEnemySwordsmanAI> It(GetWorld()); It; ++It)
    {
        const auto* Other = *It;
        if (Other == this || !Other->IsAlive() || Other->TargetWall.Get() != Wall) continue;
        Reserved.Add(Other->bWallApproachMoveIssued ? Other->WallApproachDestination : Other->GetActorLocation());
        Separation = FMath::Max(Separation, GetCapsuleComponent()->GetScaledCapsuleRadius() +
            Other->GetCapsuleComponent()->GetScaledCapsuleRadius() + EnemyCombatNavigation::AcceptanceRadius * 2.f);
    }
    if (bWallApproachMoveIssued) Reserved.Add(WallApproachDestination);
    if (EnemyCombatNavigation::FindApproach(this, Wall, WallAttackDistance, WallApproachDestination,
        Reserved, Separation) &&
        AI->MoveToLocation(WallApproachDestination, EnemyCombatNavigation::AcceptanceRadius,
            false, true, false, false, nullptr, false) == EPathFollowingRequestResult::RequestSuccessful)
    {
        bRetriedWallApproach = bWallApproachMoveIssued;
        bWallApproachMoveIssued = true;
        ApproachStartTime = Now;
        LastWallApproachPosition = GetActorLocation();
        return;
    }
    RejectedWalls.Add(Wall, Now);
    OnWallDestroyed();
}

void AEnemySwordsmanAI::BeginWallDamage()
{
    if (!bAttackingWall ||
        !IsValidWall(TargetWall.Get()))
    {
        OnWallDestroyed();
        return;
    }

    if (HasEscortMage() && !bEscortWallAttackAuthorized) return;
    if (!EnemyCombatNavigation::CanAttack(this, TargetWall, WallAttackDistance)) return;

    StopWallApproach();
    StopMovement();

    AttackWall();

    if (bAttackingWall)
    {
        GetWorldTimerManager().SetTimer(
            WallAttackTimer,
            this,
            &AEnemySwordsmanAI::AttackWall,
            FMath::Max(WallAttackCooldown, 0.1f),
            true
        );
    }
}

void AEnemySwordsmanAI::StopWallApproach()
{
    bApproachingWall = false;
    bWallApproachMoveIssued = false;
    bRetriedWallApproach = false;
    SetActorTickEnabled(false);

    if (SavedWalkSpeed > 0.f &&
        GetCharacterMovement())
    {
        GetCharacterMovement()->MaxWalkSpeed =
            SavedWalkSpeed;

        SavedWalkSpeed = 0.f;
    }
}

void AEnemySwordsmanAI::AttackWall()
{
    if (HasEscortMage() && !bEscortWallAttackAuthorized)
        return;
    if (!IsAlive())
    {
        StopWallAttack();
        return;
    }

    ARICBuilding* Wall = TargetWall.Get();

    if (!IsValidWall(Wall))
    {
        OnWallDestroyed();
        return;
    }

    if (!EnemyCombatNavigation::CanAttack(this, Wall, WallAttackDistance))
    {
        if (HasEscortMage()) return;
        GetWorldTimerManager().ClearTimer(WallAttackTimer);
        bApproachingWall = true;
        UpdateWallApproach();
        return;
    }

    StopMovement();
    EnemyCombatNavigation::FaceTarget(this, Wall);
    PlayAttackAnimation();

    FDamageEvent DamageEvent(
        UDamageType::StaticClass()
    );

    RICSoundEffects::PlayAt(*Wall, RICSoundEffects::EEffect::BlowAgainstTree);
    Wall->TakeDamage(
        WallDamage,
        DamageEvent,
        GetController(),
        this
    );

    if (!IsValid(Wall) || !Wall->IsAlive())
    {
        OnWallDestroyed();
    }
}

void AEnemySwordsmanAI::StopWallAttack()
{
    GetWorldTimerManager().ClearTimer(WallAttackTimer);

    StopWallApproach();

    bAttackingWall = false;
    bEscortWallAttackAuthorized = false;
    TargetWall = nullptr;

    StopAttackAnimation();
}

void AEnemySwordsmanAI::OnWallDestroyed()
{
    StopWallAttack();
    // The mage owns the post-wall cast and releases the group on cast completion.
    StopMovement();
    if (HasEscortMage()) return;
    if (IsAlive() && !IsWaitingForMage()) MoveToTarget();
}

// CAPITOL



void AEnemySwordsmanAI::CheckCapitolDistance()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_SwordsmanCheckCapitolDistance);

    if (IsEscortCombatBlocked() || IsWaitingForMage()) return;
    if (!IsAlive() || bAttackingCapitol ||
        bAttackingWall)
    {
        return;
    }

    ARICBuilding* Building =
        Cast<ARICBuilding>(Capitol.Get());

    if (!IsValid(Building) ||
        !Building->IsAlive())
    {
        return;
    }

    if (EnemyCombatNavigation::CanAttack(this, Building, AttackRange))
    {
        // Capitol combat always overrides escort waiting.
        if (IsWaitingForMage())
        {
            ResumeAfterMage(EscortMage.Get());
        }
        StartCapitolAttack();
    }
}

void AEnemySwordsmanAI::StartCapitolAttack()
{
    if (IsEscortCombatBlocked() || IsWaitingForMage()) return;
    ARICBuilding* Building =
        Cast<ARICBuilding>(Capitol.Get());

    if (IsWaitingForMage())
    {
        ResumeAfterMage(EscortMage.Get());
    }

    if (bAttackingCapitol ||
        bAttackingWall ||
        !IsAlive() ||
        !IsValid(Building) ||
        !Building->IsAlive())
    {
        return;
    }


    ResetMarchSpacing();
    bAttackingCapitol = true;
    UE_LOG(LogTemp, Log, TEXT("[Swordsman] %s started Capitol attack"), *GetName());
    StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    EnemyCombatNavigation::FaceTarget(this, Building);

    GetWorldTimerManager().SetTimer(
        CapitolAttackTimer,
        this,
        &AEnemySwordsmanAI::AttackCapitol,
        FMath::Max(AttackCooldown, 0.1f),
        true
    );
}

void AEnemySwordsmanAI::AttackCapitol()
{
    if (IsEscortCombatBlocked()) return;
    ARICBuilding* Building =
        Cast<ARICBuilding>(Capitol.Get());

    if (!IsAlive() ||
        !IsValid(Building) ||
        !Building->IsAlive())
    {
        StopCapitolAttack();
        return;
    }

    if (!EnemyCombatNavigation::CanAttack(this, Building, AttackRange))
    {
        StopCapitolAttack();
        MoveToTarget();
        return;
    }

    if (const auto* Mage = Cast<AEnemyMageAI>(EscortMage.Get());
        IsValid(Mage) && Mage->IsAlive() && !Mage->IsAttackingBuilding(Building))
        return;

    EnemyCombatNavigation::FaceTarget(this, Building);
    PlayAttackAnimation();

    FDamageEvent DamageEvent(
        UDamageType::StaticClass()
    );

    Building->TakeDamage(
        Damage,
        DamageEvent,
        GetController(),
        this
    );

    if (!IsValid(Building) || !Building->IsAlive())
    {
        StopCapitolAttack();
    }
}

void AEnemySwordsmanAI::StopCapitolAttack()
{
    GetWorldTimerManager().ClearTimer(CapitolAttackTimer);

    bAttackingCapitol = false;

    StopAttackAnimation();
}

// ANIMATIONS

void AEnemySwordsmanAI::PlayAttackAnimation()
{
    if (!IsAlive() || !GetMesh())
    {
        return;
    }

    UEnemySwordsmanAnimInstance* Anim =
        Cast<UEnemySwordsmanAnimInstance>(
            GetMesh()->GetAnimInstance());

    if (Anim)
    {
        Anim->PlayAttackAnimation();
    }
}

void AEnemySwordsmanAI::StopAttackAnimation()
{
    if (!GetMesh())
    {
        return;
    }

    UEnemySwordsmanAnimInstance* Anim =
        Cast<UEnemySwordsmanAnimInstance>(
            GetMesh()->GetAnimInstance());

    if (Anim)
    {
        Anim->StopAttackAnimation();
    }
}

// DEATH

void AEnemySwordsmanAI::Die()
{
    if (bIsDead)
    {
        return;
    }

    WaitingForMage.Reset();
    EscortMage.Reset();
    SpeedLimitOwner.Reset();
    OriginalWalkSpeed = 0.f;

    GetWorldTimerManager().ClearTimer(WallCheckTimer);
    GetWorldTimerManager().ClearTimer(CapitolCheckTimer);
    GetWorldTimerManager().ClearTimer(MageWaitingTimer);
    GetWorldTimerManager().ClearTimer(InitialMovementTimer);

    StopCapitolAttack();
    StopWallAttack();
    StopMovement();

    if (GetMesh())
    {
        UEnemySwordsmanAnimInstance* Anim =
            Cast<UEnemySwordsmanAnimInstance>(
                GetMesh()->GetAnimInstance());

        if (Anim)
        {
            Anim->StopAttackAnimation();
            Anim->bIsDead = true;
        }
    }

    Super::Die();
}

void AEnemySwordsmanAI::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    WaitingForMage.Reset();
    EscortMage.Reset();
    SpeedLimitOwner.Reset();

    GetWorldTimerManager().ClearTimer(WallCheckTimer);
    GetWorldTimerManager().ClearTimer(WallAttackTimer);
    GetWorldTimerManager().ClearTimer(CapitolCheckTimer);
    GetWorldTimerManager().ClearTimer(CapitolAttackTimer);
    GetWorldTimerManager().ClearTimer(MageWaitingTimer);
    GetWorldTimerManager().ClearTimer(InitialMovementTimer);

    Super::EndPlay(EndPlayReason);
}
