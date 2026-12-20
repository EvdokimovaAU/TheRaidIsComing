
#include "AI/MageProjectile.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "AI/AIBase.h"
#include "AI/EnemyAI.h"
#include "AI/EnemyBarrier.h"
#include "EnemyBarrierRegistry.h"
#include "AI/GameBalanceManager.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
    float GetBarrierDamageMultiplier(
        const UObject* WorldContext)
    {
        const AGameBalanceManager* Balance =
            AGameBalanceManager::GetBalanceManager(WorldContext);

        if (!IsValid(Balance))
        {
            return 0.5f;
        }

        return FMath::Clamp(
            Balance->General.BarrierDamageMultiplier,
            0.0f,
            1.0f
        );
    }
}

// CONSTRUCTOR

AMageProjectile::AMageProjectile()
{
    PrimaryActorTick.bCanEverTick = true;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(
        TEXT("SceneRoot")
    );

    RootComponent = SceneRoot;

    SetActorEnableCollision(false);

    InitialLifeSpan = 10.0f;
}

// BEGIN PLAY

void AMageProjectile::BeginPlay()
{
    Super::BeginPlay();
}

// INITIALIZATION

void AMageProjectile::InitializeProjectile(
    AAIBase* NewTarget,
    float NewDamage,
    float NewSplashRadius)
{
    if (!IsValid(NewTarget) || !NewTarget->IsAlive())
    {
        Destroy();
        return;
    }

    TargetActor = NewTarget;
    LastTargetLocation = NewTarget->GetActorLocation();

    ProjectileDamage = FMath::Max(
        0.0f,
        NewDamage
    );

    ProjectileSplashRadius = FMath::Max(
        0.0f,
        NewSplashRadius
    );

    bHasExploded = false;
    bInitialized = true;
}

// MOVEMENT

void AMageProjectile::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (!bInitialized || bHasExploded)
    {
        return;
    }

    if (TargetActor.IsValid() && TargetActor->IsAlive())
        LastTargetLocation = TargetActor->GetActorLocation();

    const FVector CurrentLocation = GetActorLocation();
    const FVector TargetLocation = LastTargetLocation;

    const FVector ToTarget =
        TargetLocation - CurrentLocation;

    const float Distance = ToTarget.Size();

    if (Distance <= HitRadius)
    {
        HitTarget();
        return;
    }

    const FVector Direction =
        ToTarget.GetSafeNormal();

    const float Step =
        FMath::Max(FlightSpeed, 1.0f) * DeltaTime;

    if (Step >= Distance)
    {
        SetActorLocation(TargetLocation);
        HitTarget();
        return;
    }

    const FVector NewLocation =
        CurrentLocation + Direction * Step;

    SetActorLocation(NewLocation);

    if (!Direction.IsNearlyZero())
    {
        SetActorRotation(Direction.Rotation());
    }
}

// HIT

void AMageProjectile::HitTarget()
{
    if (!bInitialized || bHasExploded)
    {
        return;
    }

    bHasExploded = true;
    bInitialized = false;

    const FVector ImpactLocation =
        GetActorLocation();

    ApplySplashDamage(ImpactLocation);

    UE_LOG(
        LogTemp,
        Warning,
        TEXT("[MageProjectile] Explosion | Damage: %.1f | Radius: %.1f"),
        ProjectileDamage,
        ProjectileSplashRadius
    );

    Destroy();
}

// SPLASH DAMAGE

void AMageProjectile::ApplySplashDamage(
    const FVector& ImpactLocation)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_MageSplashDamage);

    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    // Snapshot of enemies and their protection
    // before any damage is applied.
    struct FEnemyAtImpact
    {
        TWeakObjectPtr<AEnemyAI> Enemy;
        bool bProtected;
    };
    TArray<FEnemyAtImpact, TInlineAllocator<16>> EnemiesInRange;

    TSet<TWeakObjectPtr<AEnemyBarrier>> HitBarriers;

    TArray<AEnemyBarrier*> ActiveBarriers;
    UEnemyBarrierRegistry::GetActiveBarriers(*World, ActiveBarriers);

    const auto RecordEnemy = [&](AEnemyAI* Enemy)
    {
        if (!IsValid(Enemy) || !Enemy->IsAlive()) return;
        AEnemyBarrier* Barrier = UEnemyBarrierRegistry::FindProtectingBarrier(*World, Enemy->GetActorLocation(), ActiveBarriers);
        const bool bProtected = IsValid(Barrier);
        EnemiesInRange.Add({Enemy, bProtected});
        if (bProtected)
        {
            HitBarriers.Add(Barrier);
        }
    };

    AEnemyAI* DirectTarget = Cast<AEnemyAI>(TargetActor.Get());
    RecordEnemy(DirectTarget);
    const double RadiusSq = FMath::Square(static_cast<double>(ProjectileSplashRadius));
    for (TActorIterator<AEnemyAI> It(World); It; ++It)
    {
        AEnemyAI* Enemy = *It;
        if (Enemy != DirectTarget && IsValid(Enemy) &&
            FVector::DistSquared(ImpactLocation, Enemy->GetActorLocation()) <= RadiusSq)
        {
            RecordEnemy(Enemy);
        }
    }

    const float Multiplier =
        GetBarrierDamageMultiplier(this);

    const float BarrierDamage =
        ProjectileDamage * Multiplier;

    // Each affected barrier takes damage only once.
    for (const TWeakObjectPtr<AEnemyBarrier>& BarrierPtr
        : HitBarriers)
    {
        AEnemyBarrier* Barrier = BarrierPtr.Get();

        if (!IsValid(Barrier) ||
            !Barrier->IsBarrierActive())
        {
            continue;
        }

        const float HPBefore =
            Barrier->CurrentBarrierHP;

        Barrier->AbsorbDamage(BarrierDamage);

        UE_LOG(
            LogTemp,
            Log,
            TEXT("[MageProjectile] Barrier hit | Damage: %.1f | HP: %.1f -> %.1f"),
            BarrierDamage,
            HPBefore,
            Barrier->CurrentBarrierHP
        );
    }

    int32 HitEnemiesCount = 0;
    int32 BlockedEnemiesCount = 0;

    for (const FEnemyAtImpact& Entry : EnemiesInRange)
    {
        AEnemyAI* Enemy = Entry.Enemy.Get();

        if (!IsValid(Enemy) || !Enemy->IsAlive())
        {
            continue;
        }

        // An enemy protected at the beginning of
        // this explosion cannot take its damage.
        // This remains true if the barrier breaks.
        if (Entry.bProtected)
        {
            ++BlockedEnemiesCount;
            continue;
        }

        Enemy->ReceiveDamage(ProjectileDamage);

        ++HitEnemiesCount;

        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[MageProjectile] Splash hit: %s | Damage: %.1f"),
            *Enemy->GetName(),
            ProjectileDamage
        );
    }

    UE_LOG(
        LogTemp,
        Warning,
        TEXT("[MageProjectile] Explosion result | Enemies hit: %d | Protected: %d | Barriers hit: %d"),
        HitEnemiesCount,
        BlockedEnemiesCount,
        HitBarriers.Num()
    );
}
