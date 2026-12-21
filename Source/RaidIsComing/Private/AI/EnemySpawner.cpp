
#include "AI/EnemySpawner.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "AI/WaveManager.h"
#include "AI/EnemyAI.h"
#include "AI/EnemyMageAI.h"
#include "AI/EnemySwordsmanAI.h"
#include "AI/EnemyBarrier.h"
#include "EnemyCombatNavigation.h"
#include "Construction/RICBuilding.h"
#include "NavigationPath.h"
#include "AI/GameBalanceManager.h"

#include "Engine/World.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "Components/CapsuleComponent.h"

// CONSTRUCTOR

AEnemySpawner::AEnemySpawner()
{
    PrimaryActorTick.bCanEverTick = false;
}

// BALANCE

void AEnemySpawner::ApplySpawnBalance()
{
    AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this);

    if (!IsValid(Balance))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[EnemySpawner] BalanceManager not found. Using BP settings."));
        return;
    }

    const FSpawnBalanceSettings& Settings =
        Balance->Spawning;

    // Compact spawning. Balance settings cannot
    // force enemies to appear far apart.
    MinimumSpawnDistance = FMath::Clamp(
        Settings.MinimumSpawnDistance, 0.f, 15.f);

    SpawnSearchRadius = FMath::Clamp(
        Settings.SpawnSearchRadius, 100.f, 300.f);

    MaxSpawnAttempts = FMath::Max(
        64, Settings.MaxSpawnAttempts);

    RetryInterval = FMath::Max(
        0.01f, Settings.RetryInterval);

    UE_LOG(LogTemp, Log,
        TEXT("[EnemySpawner] Balance | Gap=%.1f Radius=%.1f Attempts=%d"),
        MinimumSpawnDistance,
        SpawnSearchRadius,
        MaxSpawnAttempts);
}

// BEGIN PLAY

void AEnemySpawner::BeginPlay()
{
    Super::BeginPlay();

    ApplySpawnBalance();

    if (!IsValid(WaveManager))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemySpawner] WaveManager not assigned"));
        return;
    }

    if (!WaveManager->ConnectSpawner(this))
    {
        return;
    }

    WaveManager->OnWaveStarted.AddUniqueDynamic(
        this,
        &AEnemySpawner::HandleWaveStarted
    );

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemySpawner] Connected to WaveManager"));
}

// WAVE STARTED

void AEnemySpawner::HandleWaveStarted(int32 WaveNumber)
{
    if (!IsValid(WaveManager) || bIsSpawning)
    {
        return;
    }

    const int32 WaveIndex = WaveNumber - 1;

    if (!WaveManager->Waves.IsValidIndex(WaveIndex))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemySpawner] Invalid wave index: %d"),
            WaveIndex);
        FailSpawning();
        return;
    }

    const FWaveData& WaveData =
        WaveManager->Waves[WaveIndex];

    if (!IsValid(Capitol))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemySpawner] Capitol invalid"));
        FailSpawning();
        return;
    }

    for (const FWaveSpawnGroup& Group :
        WaveData.SpawnGroups)
    {
        const int32 Swordsmen =
            FMath::Max(0, Group.SwordsmanCount);

        const int32 Mages =
            FMath::Max(0, Group.MageCount);

        const int32 Torchbearers =
            FMath::Max(0, Group.TorchbearerCount);

        if (Swordsmen + Mages + Torchbearers == 0)
        {
            continue;
        }

        if (!IsValid(Group.SpawnPoint))
        {
            UE_LOG(LogTemp, Error,
                TEXT("[EnemySpawner] Missing spawn point"));
            FailSpawning();
            return;
        }

        if (Swordsmen > 0 && !SwordsmanClass)
        {
            UE_LOG(LogTemp, Error,
                TEXT("[EnemySpawner] SwordsmanClass missing"));
            FailSpawning();
            return;
        }

        if (Mages > 0 && !MageClass)
        {
            UE_LOG(LogTemp, Error,
                TEXT("[EnemySpawner] MageClass missing"));
            FailSpawning();
            return;
        }

        if (Torchbearers > 0 && !TorchbearerClass)
        {
            UE_LOG(LogTemp, Error,
                TEXT("[EnemySpawner] TorchbearerClass missing"));
            FailSpawning();
            return;
        }
        if (Swordsmen > 0 && Mages > 0 &&
            (!SwordsmanClass->IsChildOf(AEnemySwordsmanAI::StaticClass()) ||
             !MageClass->IsChildOf(AEnemyMageAI::StaticClass())))
        {
            UE_LOG(LogTemp, Error, TEXT("[EnemySpawner] Escort pair uses incompatible enemy classes"));
            FailSpawning();
            return;
        }
    }

    GetWorldTimerManager().ClearTimer(SpawnTimer);

    ActiveGroups.Empty();
    NextGroupIndex = 0;

    CurrentSpawnInterval =
        FMath::Max(0.1f, WaveData.SpawnInterval);

    for (const FWaveSpawnGroup& Group :
        WaveData.SpawnGroups)
    {
        FActiveSpawnGroup ActiveGroup;

        ActiveGroup.SpawnPoint = Group.SpawnPoint;

        ActiveGroup.RemainingSwordsmen =
            FMath::Max(0, Group.SwordsmanCount);

        ActiveGroup.RemainingMages =
            FMath::Max(0, Group.MageCount);

        ActiveGroup.RemainingTorchbearers =
            FMath::Max(0, Group.TorchbearerCount);

        if (ActiveGroup.HasPendingEnemies())
        {
            ActiveGroups.Add(ActiveGroup);
        }
    }

    bIsSpawning = true;
    LastSpawnProgressTime = GetWorld()->GetTimeSeconds();

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemySpawner] Wave %d | Active groups: %d"),
        WaveNumber,
        ActiveGroups.Num());

    SpawnNextEnemy();
}

// PENDING ENEMIES

bool AEnemySpawner::HasPendingEnemies() const
{
    for (const FActiveSpawnGroup& Group : ActiveGroups)
    {
        if (Group.HasPendingEnemies())
        {
            return true;
        }
    }

    return false;
}

namespace
{
    struct FEnemySpawnCapsule
    {
        FVector Location;
        float Radius;
        float HalfHeight;
    };
}

// FIND COMPACT SPAWN LOCATION

bool AEnemySpawner::FindFreeSpawnLocation(
    ATargetPoint* Point,
    TSubclassOf<AEnemyAI> EnemyClass,
    FVector& OutLocation,
    AEnemyAI* Companion,
    TConstArrayView<FVector> RejectedLocations
) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_FindFreeSpawnLocation);

    if (!GetWorld() || !IsValid(Point) || !EnemyClass)
    {
        return false;
    }

    UNavigationSystemV1* NavSys =
        FNavigationSystem::GetCurrent<UNavigationSystemV1>(
            GetWorld());

    if (!NavSys)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[EnemySpawner] NavigationSystem missing"));
        return false;
    }

    const AEnemyAI* EnemyDefault =
        EnemyClass->GetDefaultObject<AEnemyAI>();

    if (!IsValid(EnemyDefault))
    {
        return false;
    }

    const UCapsuleComponent* Capsule =
        EnemyDefault->GetCapsuleComponent();

    if (!Capsule)
    {
        return false;
    }

    const float CapsuleRadius =
        Capsule->GetScaledCapsuleRadius();

    const float CapsuleHalfHeight =
        Capsule->GetScaledCapsuleHalfHeight();

    const FVector Center =
        Point->GetActorLocation();

    const int32 Attempts =
        FMath::Max(1, MaxSpawnAttempts);

    const float Gap =
        FMath::Max(5.f, MinimumSpawnDistance);

    // Conservative step for a compact grid.
    const float RingStep =
        CapsuleRadius * 2.f + Gap;

    const FCollisionShape SpawnShape =
        FCollisionShape::MakeCapsule(
            CapsuleRadius,
            CapsuleHalfHeight
        );

    FVector CompanionForward = FVector::ZeroVector;
    if (IsValid(Companion))
    {
        FVector Approach;
        if (EnemyCombatNavigation::FindApproach(Companion, Cast<ARICBuilding>(Capitol.Get()),
            Companion->AttackRange, Approach))
        {
            auto* Route = NavSys->FindPathToLocationSynchronously(GetWorld(),
                Companion->GetActorLocation(), Approach, Companion);
            if (IsValid(Route) && Route->PathPoints.Num() > 1)
                CompanionForward = (Route->PathPoints[1] - Route->PathPoints[0]).GetSafeNormal2D();
        }
    }

    const auto* MageDefault = Cast<AEnemyMageAI>(EnemyDefault);
    const auto* DomeDefault = MageDefault && MageDefault->BarrierClass
        ? MageDefault->BarrierClass->GetDefaultObject<AEnemyBarrier>() : nullptr;
    const float CoverRadius = DomeDefault ? DomeDefault->BarrierRadius : 180.f;

    TArray<FEnemySpawnCapsule, TInlineAllocator<32>> EnemyCapsules;
    for (TActorIterator<AEnemyAI> It(GetWorld()); It; ++It)
    {
        const AEnemyAI* Enemy = *It;
        if (!IsValid(Enemy) || !Enemy->IsAlive()) continue;
        if (const UCapsuleComponent* EnemyCapsule = Enemy->GetCapsuleComponent())
        {
            EnemyCapsules.Add({Enemy->GetActorLocation(), EnemyCapsule->GetScaledCapsuleRadius(),
                EnemyCapsule->GetScaledCapsuleHalfHeight()});
        }
    }

    for (int32 Attempt = 0;
        Attempt < Attempts;
        ++Attempt)
    {
        FVector Candidate = Center;

        if (Attempt > 0)
        {
            // First ring: 8 positions.
            // Next rings: 16, 24, 32, etc.
            int32 RemainingSlot = Attempt - 1;
            int32 Ring = 1;
            int32 SlotsInRing = 8;

            while (RemainingSlot >= SlotsInRing)
            {
                RemainingSlot -= SlotsInRing;
                ++Ring;
                SlotsInRing = Ring * 8;
            }

            const float Radius =
                Ring * RingStep;

            if (Radius > SpawnSearchRadius)
            {
                continue;
            }

            const float Angle =
                (2.f * PI * RemainingSlot /
                    SlotsInRing) +
                Ring * 0.15f;

            Candidate.X +=
                FMath::Cos(Angle) * Radius;

            Candidate.Y +=
                FMath::Sin(Angle) * Radius;
        }

        FNavLocation NavLocation;

        if (!NavSys->ProjectPointToNavigation(
            Candidate,
            NavLocation,
            FVector(60.f, 60.f, 250.f)))
        {
            continue;
        }

        // Navigation gives the ground position.
        // ACharacter needs the capsule center.
        const FVector SpawnLocation =
            NavLocation.Location +
            FVector(
                0.f,
                0.f,
                CapsuleHalfHeight + 2.f
            );

        if (FVector::Dist2D(
            SpawnLocation, Center) >
            SpawnSearchRadius + 1.f)
        {
            continue;
        }
        if (RejectedLocations.ContainsByPredicate([&](const FVector& Location)
        {
            return SpawnLocation.Equals(Location, 5.0);
        })) continue;

        const bool bTooCloseToEnemy = EnemyCapsules.ContainsByPredicate([&](const FEnemySpawnCapsule& Enemy)
        {
            const float VerticalDistance = FMath::Abs(SpawnLocation.Z - Enemy.Location.Z);
            if (VerticalDistance >= CapsuleHalfHeight + Enemy.HalfHeight) return false;

            const float RequiredDistance = CapsuleRadius + Enemy.Radius + MinimumSpawnDistance;
            return RequiredDistance > 0.f && FVector::DistSquared2D(SpawnLocation, Enemy.Location)
                < FMath::Square(static_cast<double>(RequiredDistance));
        });
        if (bTooCloseToEnemy) continue;

        FCollisionQueryParams QueryParams;
        QueryParams.AddIgnoredActor(this);

        const bool bBlocked =
            GetWorld()->OverlapBlockingTestByChannel(
                SpawnLocation,
                FQuat::Identity,
                ECC_Pawn,
                SpawnShape,
                QueryParams
            );

        if (bBlocked)
        {
            continue;
        }

        if (IsValid(Companion))
        {
            // Place the mage behind or beside the swordsman on its actual
            // route. A mage in front cannot be overtaken in a narrow lane.
            if (FVector::DotProduct(NavLocation.Location - Companion->GetActorLocation(),
                CompanionForward) > CapsuleRadius * 0.25f) continue;
            auto* Path = NavSys->FindPathToLocationSynchronously(GetWorld(),
                Companion->GetActorLocation(), NavLocation.Location, Companion);
            if (!IsValid(Path) || !Path->IsValid() || Path->IsPartial() ||
                Path->GetPathLength() > CoverRadius - CapsuleRadius) continue;
        }
        OutLocation = SpawnLocation;
        return true;
    }

    return false;
}

AEnemyAI* AEnemySpawner::SpawnEnemy(
    ATargetPoint* Point, TSubclassOf<AEnemyAI> EnemyClass, AEnemyAI* Companion,
    TConstArrayView<FVector> RejectedLocations)
{
    if (!IsValid(Point) || !EnemyClass || !IsValid(WaveManager) || !IsValid(Capitol))
        return nullptr;

    FVector SpawnLocation;
    if (!FindFreeSpawnLocation(Point, EnemyClass, SpawnLocation, Companion, RejectedLocations))
        return nullptr;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    AEnemyAI* Enemy = GetWorld()->SpawnActor<AEnemyAI>(
        EnemyClass, SpawnLocation, (Capitol->GetActorLocation() - SpawnLocation).GetSafeNormal2D().Rotation(), Params);
    if (!IsValid(Enemy) || !Enemy->IsAlive())
    {
        if (IsValid(Enemy)) Enemy->Destroy();
        return nullptr;
    }
    Enemy->ChosenLane = NextLaneByEntrance.FindRef(Point);
    Enemy->SetCapitol(Capitol.Get());
    EnemyCombatNavigation::FaceTarget(Enemy, Capitol.Get());
    return Enemy;
}

void AEnemySpawner::RegisterSpawnedEnemy(AEnemyAI* Enemy, int32& RemainingCount)
{
    --RemainingCount;
    RegisteredEnemies.Add(TWeakObjectPtr<AEnemyAI>(Enemy));
    Enemy->OnEnemyDied.AddUniqueDynamic(this, &ThisClass::HandleEnemyDied);
    Enemy->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleEnemyEndPlay);
    WaveManager->RegisterEnemy();
}

bool AEnemySpawner::TrySpawnFromGroup(
    FActiveSpawnGroup& Group, ATargetPoint* AlternatePoint, int32 PairPlacementAttempts)
{
    ATargetPoint* Point = IsValid(AlternatePoint) ? AlternatePoint : Group.SpawnPoint.Get();
    const auto RegisterGroup = [this, Point](AEnemyAI* Enemy, int32& RemainingCount)
    {
        RegisterSpawnedEnemy(Enemy, RemainingCount);
        int32& NextLane = NextLaneByEntrance.FindOrAdd(Point);
        NextLane = 1 - NextLane;
    };
    if (Group.RemainingSwordsmen > 0 && Group.RemainingMages > 0)
    {
        // Do not commit either actor to the wave until both have a place and a shared escort.
        TArray<FVector, TInlineAllocator<4>> RejectedLocations;
        for (int32 Attempt = 0; Attempt < PairPlacementAttempts; ++Attempt)
        {
            AEnemyAI* SwordActor = SpawnEnemy(Point, SwordsmanClass, nullptr, RejectedLocations);
            if (!SwordActor) break;
            auto* Sword = Cast<AEnemySwordsmanAI>(SwordActor);
            if (!Sword)
            {
                SwordActor->Destroy();
                break;
            }
            AEnemyAI* MageActor = SpawnEnemy(Point, MageClass, Sword);
            if (auto* Mage = Cast<AEnemyMageAI>(MageActor); Mage && Mage->BindSpawnCompanion(Sword))
            {
                RegisterGroup(Sword, Group.RemainingSwordsmen);
                RegisterSpawnedEnemy(Mage, Group.RemainingMages);
                return true;
            }
            if (IsValid(MageActor)) MageActor->Destroy();
            RejectedLocations.Add(Sword->GetActorLocation());
            Sword->Destroy();
        }
    }
    else
    {
        if (Group.RemainingSwordsmen > 0)
            if (auto* Sword = SpawnEnemy(Point, SwordsmanClass))
            {
                RegisterGroup(Sword, Group.RemainingSwordsmen);
                return true;
            }
        if (Group.RemainingMages > 0)
            if (auto* Mage = SpawnEnemy(Point, MageClass))
            {
                RegisterGroup(Mage, Group.RemainingMages);
                return true;
            }
    }

    if (Group.RemainingTorchbearers > 0)
        if (auto* Torchbearer = SpawnEnemy(Point, TorchbearerClass))
        {
            RegisterGroup(Torchbearer, Group.RemainingTorchbearers);
            return true;
        }

    return false;
}

// SPAWN NEXT ENEMY

void AEnemySpawner::SpawnNextEnemy()
{
    if (!bIsSpawning || !IsValid(WaveManager))
    {
        return;
    }
    if (!IsValid(Capitol))
    {
        FailSpawning();
        return;
    }

    if (!HasPendingEnemies())
    {
        CompleteSpawning();
        return;
    }

    bool bSpawnSuccessful = false;

    const int32 GroupCount =
        ActiveGroups.Num();
    const double Now = GetWorld()->GetTimeSeconds();
    const double BlockedFor = Now - LastSpawnProgressTime - CurrentSpawnInterval;

    for (int32 Attempt = 0;
        Attempt < GroupCount;
        ++Attempt)
    {
        const int32 GroupIndex =
            (NextGroupIndex + Attempt) % GroupCount;

        FActiveSpawnGroup& Group =
            ActiveGroups[GroupIndex];

        if (!Group.HasPendingEnemies())
        {
            continue;
        }

        bool bPlaced = TrySpawnFromGroup(Group);
        if (!bPlaced && BlockedFor >= 3.0)
        {
            // Recover around the assigned entrance before borrowing another entrance.
            TGuardValue<float> WiderSearch(SpawnSearchRadius, FMath::Max(SpawnSearchRadius, 450.f));
            TGuardValue<int32> MoreAttempts(MaxSpawnAttempts, FMath::Max(MaxSpawnAttempts, 192));
            bPlaced = TrySpawnFromGroup(Group, nullptr, 4);
            for (const FActiveSpawnGroup& Reserve : ActiveGroups)
            {
                if (bPlaced) break;
                if (Reserve.SpawnPoint.IsValid() && Reserve.SpawnPoint != Group.SpawnPoint)
                    bPlaced = TrySpawnFromGroup(Group, Reserve.SpawnPoint.Get(), 4);
            }
        }
        if (bPlaced)
        {
            NextGroupIndex =
                (GroupIndex + 1) % GroupCount;

            bSpawnSuccessful = true;
            break;
        }
    }

    if (!HasPendingEnemies())
    {
        CompleteSpawning();
        return;
    }

    if (bSpawnSuccessful)
    {
        LastSpawnProgressTime = Now;
    }
    else if (BlockedFor >= 30.0)
    {
        UE_LOG(LogTemp, Error, TEXT("[EnemySpawner] Wave %d blocked: no enemies spawned within the retry window"),
            WaveManager->GetCurrentWaveNumber());
        FailSpawning();
        return;
    }

    const float NextDelay =
        bSpawnSuccessful
        ? CurrentSpawnInterval
        : FMath::Max(BlockedFor >= 3.0 ? 1.f : 0.1f, RetryInterval);

    if (!bSpawnSuccessful)
    {
        UE_LOG(LogTemp, Verbose,
            TEXT("[EnemySpawner] Spawn blocked. Retrying"));
    }

    GetWorldTimerManager().SetTimer(
        SpawnTimer,
        this,
        &AEnemySpawner::SpawnNextEnemy,
        NextDelay,
        false
    );
}

// ENEMY DIED

void AEnemySpawner::HandleEnemyDied(
    AEnemyAI* DeadEnemy
)
{
    if (!DeadEnemy)
    {
        return;
    }

    if (RegisteredEnemies.Remove(
        TWeakObjectPtr<AEnemyAI>(DeadEnemy)) == 0)
    {
        return;
    }

    DeadEnemy->OnEnemyDied.RemoveDynamic(
        this,
        &AEnemySpawner::HandleEnemyDied
    );

    DeadEnemy->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleEnemyEndPlay);

    UE_LOG(LogTemp, Verbose,
        TEXT("[EnemySpawner] Enemy died: %s"),
        *DeadEnemy->GetName());

    if (IsValid(WaveManager))
    {
        WaveManager->NotifyEnemyDied();
    }
}

void AEnemySpawner::HandleEnemyEndPlay(AActor* Actor, EEndPlayReason::Type Reason)
{
    if (Reason == EEndPlayReason::Destroyed || Reason == EEndPlayReason::RemovedFromWorld)
    {
        HandleEnemyDied(Cast<AEnemyAI>(Actor));
    }
}

void AEnemySpawner::FailSpawning()
{
    GetWorldTimerManager().ClearTimer(SpawnTimer);
    bIsSpawning = false;
    ActiveGroups.Reset();
    if (IsValid(WaveManager))
    {
        WaveManager->FailSpawning();
    }
}

// COMPLETE SPAWNING

void AEnemySpawner::CompleteSpawning()
{
    if (!bIsSpawning)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(
        SpawnTimer);

    bIsSpawning = false;

    UE_LOG(LogTemp, Warning,
        TEXT("[EnemySpawner] All enemies spawned"));

    if (IsValid(WaveManager))
    {
        WaveManager->FinishSpawning();
    }
}

// END PLAY

void AEnemySpawner::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    GetWorldTimerManager().ClearTimer(
        SpawnTimer);

    for (const TWeakObjectPtr<AEnemyAI>& EnemyPtr :
        RegisteredEnemies)
    {
        AEnemyAI* Enemy = EnemyPtr.Get();

        if (IsValid(Enemy))
        {
            Enemy->OnEnemyDied.RemoveDynamic(
                this,
                &AEnemySpawner::HandleEnemyDied
            );
            Enemy->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleEnemyEndPlay);
        }
    }

    RegisteredEnemies.Empty();

    if (IsValid(WaveManager))
    {
        WaveManager->OnWaveStarted.RemoveDynamic(
            this,
            &AEnemySpawner::HandleWaveStarted
        );
        WaveManager->DisconnectSpawner(this, EndPlayReason == EEndPlayReason::Destroyed ||
            EndPlayReason == EEndPlayReason::RemovedFromWorld);
    }

    Super::EndPlay(EndPlayReason);
}
